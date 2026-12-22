#include "Sex.h"
#include "SexInternal.h"

#include "ActorAlias.h"
#include "Animator.h"
#include "Bathing.h"
#include "Captivity.h"
#include "Clothes.h"
#include "Forms.h"
#include "Personality.h"
#include "Registry.h"
#include "Settings.h"
#include "Shim.h"
#include "legacy/SceneGuard.h"

// Diary of Mine 8.5.6f DOM_Sexlab (2179 lines) and the scene entry points of DOM_Actor / DOM_Keys / DOM_Core / DOM_API.
// The number in a comment is the DOM_Sexlab.psc line ("A" DOM_Actor, "K" DOM_Keys, "C" DOM_Core, "I" DOM_Interactor).
// DoM's own bugs are fixed and marked "DoM bug, fixed"; other differences are marked "Deviation:". Main thread only.
//
// How a scene runs here:
//  * DoM starts it (dialogue, hotkeys, punishments): StartScene() is StartSexlabWithArrays (1445). SexLab P+ gets
//    SexLabFramework.StartScene, the classic API GetAnimationsByTags + StartSex, OStim OThread.QuickStart (SexOStim.cpp),
//    and without any framework the timed scene of StartNotSexlab (1015) runs on the main ticker.
//  * Any SexLab thread (DoM's or another mod's): SexLab sends Form.SendModEvent("AnimationStart" / "OrgasmStart" /
//    "AnimationEnd", tid) from the thread quest. One native sink takes them; the thread's actors are read from the
//    quest's aliases. Each captive with a mind in it gets what DoM's per-actor tracking gave it (DOM_Mind.handleSexEvent
//    10079 -> handleOnSexStart / handleSexStart, handleSexOrgasmEvent 10732, handleSexEndEvent 10937).
namespace CoD::Sex
{
	using namespace detail;

	namespace
	{
		// --- frameworks (Initialize 70) ----------------------------------------------------------------------------
		struct Env
		{
			bool               sexlab{ false }, ostim{ false };
			std::atomic_int    sexlabVersion{ -1 };  // SexLabUtil.GetVersion, -1 = not asked yet
			RE::TESQuest*      framework{ nullptr };          // SexLab.esm 000D62 SexLabQuestFramework
			RE::TESFaction*    animating{ nullptr };          // SexLab.esm 00E50F SexLabAnimatingFaction
			RE::TESFaction*    forbidden{ nullptr };          // SexLab.esm 049068 SexLabForbiddenActors
			RE::TESFaction*    arousal{ nullptr };            // sla_Arousal 03FC36
			RE::TESFaction*    arousalLocked{ nullptr };      // sla_Arousal_Locked 07649C
			RE::BGSKeyword*    active{ nullptr };             // SexLabActive
		};
		Env g_env;

		bool Opt(std::string_view a_member) { return MindT::core_bool(a_member); }
		float Num(std::string_view a_member) { return MindT::core_num(a_member); }

		void Trace(const std::string& a_msg)  // DOM_Sexlab.LogTrace
		{
			if (Opt("verboseMode")) {
				logger::info("sex: {}", a_msg);
			}
		}

		// --- a SexLab thread we know about ---------------------------------------------------------------------------
		struct Thread
		{
			RE::FormID              quest{ 0 };
			std::vector<RE::FormID> actors;
			std::vector<std::string> tags;
			bool                    ours{ false };
			bool                    aggressive{ false };
			bool                    hasPlayer{ false };
			RE::FormID              victim{ 0 };
			std::unordered_set<RE::FormID> started;   // minds that got handleSexStart
			std::unordered_set<RE::FormID> orgasmed;  // minds that got handleSexOrgasm
		};
		std::unordered_map<int, Thread> g_threads;

		// a scene DoM asked SexLab for, until its thread starts (matched by its actors)
		struct Request
		{
			std::vector<RE::FormID>               actors;
			std::vector<std::string>              tags;
			bool                                  aggressive{ false };
			RE::FormID                            victim{ 0 };
			// the captive this start began a "rape" punishment on (StartSexlabWithArrays 1512) and by whom: taken back
			// when no scene starts (StartFailed)
			RE::FormID                            punished{ 0 }, punisher{ 0 };
			std::chrono::steady_clock::time_point since;
		};
		std::vector<Request> g_requests;

		// the actors DOM_Core keeps to join a scene (C 10300-10380): captives, by actor
		std::array<RE::FormID, 3> g_join{};

		// the captives the scene-busy bit was held for (HoldBus), until it is released
		std::unordered_set<RE::FormID> g_busFor;
		std::mutex                     g_busLock;

		RE::Actor* ActorById(RE::FormID a_id) { return a_id ? RE::TESForm::LookupByID<RE::Actor>(a_id) : nullptr; }

		std::vector<RE::Actor*> ThreadActors(RE::TESQuest* a_quest)  // the thread quest's actor aliases
		{
			std::vector<RE::Actor*> out;
			if (!a_quest) {
				return out;
			}
			for (auto* base : a_quest->aliases) {
				if (!base || base->GetVMTypeID() != RE::BGSRefAlias::VMTYPEID) {
					continue;
				}
				if (auto* actor = static_cast<RE::BGSRefAlias*>(base)->GetActorReference()) {
					if (std::ranges::find(out, actor) == out.end()) {
						out.push_back(actor);
					}
				}
			}
			return out;
		}

		std::string Join(const std::vector<std::string>& a_tags)
		{
			std::string out;
			for (const auto& t : a_tags) {
				out += (out.empty() ? "" : ",") + t;
			}
			return out;
		}

		void SetGlobal(std::string_view a_editorID, float a_value)
		{
			if (auto* global = Forms::Get<RE::TESGlobal>(a_editorID)) {
				global->value = a_value;
			}
		}

		// DOM_Core.GetActorRace (C, 10 human .. 60 gods): DOM_Generator.GetRaceIndex mapped as DoM does
		int GetActorRace(RE::Actor* a_actor)
		{
			auto* race = a_actor ? a_actor->GetRace() : nullptr;
			if (!race || !race->HasKeywordString("ActorTypeNPC")) {
				return 0;
			}
			switch (Personality::RaceIndexOf(a_actor)) {
			case 10: return 11;  // Nord
			case 1: return 14;   // Akavir
			case 12: return 15;  // Redguard
			case 8: return 16;   // Imperial
			case 3: return 19;   // Breton
			case 16: return 20;  // Wood Elf
			case 14: return 23;  // Snow Elf
			case 7: return 26;   // High Elf
			case 6: return 27;   // Dark Elf
			case 11: return 32;  // Orc
			case 9: return 40;   // Khajiit
			case 2: return 50;   // Argonian
			case 15:
			case 13: return 60;  // Succubus, Seducer
			case 5:
			case 4: return 61;   // Daedra
			case 0: return 62;   // Aedra
			default: return 10;
			}
		}

		bool IsInterracial(int r1, int r2)  // 290
		{
			if (r1 < 10 || r2 < 10 || r1 == r2) {
				return false;
			}
			if (r1 == 14 || r2 == 14 || r1 == 15 || r2 == 15) {  // Akavir, Redguards
				return true;
			}
			return r1 / 10 != r2 / 10;
		}

		bool RaceKeyword(RE::Actor* a_actor, std::string_view a_keyword)
		{
			auto* race = a_actor ? a_actor->GetRace() : nullptr;
			return race && race->HasKeywordString(a_keyword);
		}

		// --- SetSexFlags (855) / SetSexFlagsNPC (877) / SetSpecialFlags (910) ----------------------------------------
		void SetSexFlagsNPC(RE::Actor* a_target, bool a_hasPlayer, bool a_notConsensual, bool a_threesome)
		{
			if (!a_target) {
				return;
			}
			if (a_hasPlayer && !a_target->IsPlayerRef()) {
				Registry::SetRank(a_target, "DOMAnimatingWithPlayer", 1);
			}
			if (a_notConsensual) {
				Registry::SetRank(a_target, "DOMAnimatingAggressive", 1);
			}
			if (a_threesome) {
				Registry::SetRank(a_target, "DOMAnimatingThreesome", 1);
			}
		}

		void SetSexFlags(RE::Actor* a_target, bool a_hasPlayer, bool a_aggressive, bool a_dominant, bool a_threesome, const std::string& a_tags)
		{
			auto* m = MindOf(a_target);
			if (!m) {
				SetSexFlagsNPC(a_target, a_hasPlayer, a_aggressive, a_threesome);
				return;
			}
			m->sex_is_dominant = a_dominant;
			m->sex_with_player = a_hasPlayer;
			m->sex_is_threesome = a_threesome;
			m->sex_with_animal = m->sex_with_undead = m->sex_with_creature = m->sex_with_animunculi = false;
			m->sex_is_interracial = false;
			m->sex_with_taboo = m->sex_with_inlaw = m->sex_with_relative = false;
			m->SetSexTags(SplitTags(a_tags));
		}

		void SetSpecialFlags(RE::Actor* a_actor1, RE::Actor* a_actor2)
		{
			auto* m = MindOf(a_actor1);
			if (!m || !a_actor2) {
				return;
			}
			m->sex_with_animal = m->sex_with_animal || RaceKeyword(a_actor2, "ActorTypeAnimal");
			m->sex_with_undead = m->sex_with_undead || RaceKeyword(a_actor2, "ActorTypeUndead");
			m->sex_with_creature = m->sex_with_creature || RaceKeyword(a_actor2, "ActorTypeCreature");
			m->sex_with_animunculi = m->sex_with_animunculi || RaceKeyword(a_actor2, "ActorTypeDwarven");
			if (IsInterracial(GetActorRace(a_actor1), GetActorRace(a_actor2))) {
				m->sex_is_interracial = true;
			}
			// Deviation: DOM_Core.GetFriendshipType (taboo / in-law / relative, 934-944) reads DoM's family factions,
			// which are not ported - those three flags stay false
			Trace(std::format("SetSpecialFlags: {} interracial={} undead={} animal={} creature={} animunculi={}", m->name, m->sex_is_interracial, m->sex_with_undead,
				m->sex_with_animal, m->sex_with_creature, m->sex_with_animunculi));
		}

		// --- tags (980-1013) ---------------------------------------------------------------------------------------
		std::string GetSuppressedTags(RE::Actor* a_actor, bool a_allGirls, bool a_femdom, bool a_hasPlayer)
		{
			std::string tags = IsTiedActor(a_actor) ? "SubSub" : "";
			if (!a_allGirls) {
				tags = AddTag(tags, "Lesbian,FF");
			}
			if (a_hasPlayer && !a_femdom) {
				tags = AddTag(tags, "femdom");
			}
			return tags;
		}

		std::string GetAdditionalTags(std::string a_tags, RE::Actor* a_actor, bool a_allGirls, bool a_aggressive, bool a_femdom, bool a_hasPlayer)
		{
			if (IsTiedActor(a_actor)) {
				a_tags = AddTag(a_tags, "Wrists");
			}
			if (a_aggressive && Opt("useAggressiveTag")) {
				a_tags = AddTag(a_tags, "Aggressive");
			}
			if (a_allGirls) {
				a_tags = AddTag(a_tags, "Lesbian");
			}
			if (a_hasPlayer && a_femdom) {
				a_tags = AddTag(a_tags, "femdom");
			}
			if (a_femdom && Contains(a_tags, "Oral")) {  // the female is licked
				a_tags = AddTag(a_tags, "Cunnilingus");
			}
			return a_tags;
		}

		// GetSceneVictim (1372): the player is never a slave here, so its branches reduce to "the player is not the victim"
		RE::Actor* GetSceneVictim(const std::vector<RE::Actor*>& a_actors)
		{
			RE::Actor* victim = nullptr;
			int        index = -1;
			for (int i = 0; i < static_cast<int>(a_actors.size()); ++i) {
				RE::Actor* target = a_actors[static_cast<std::size_t>(i)];
				if (!target || target->IsPlayerRef()) {
					continue;
				}
				MindT* m = MindOf(target);
				if (index < 0) {
					index = i;
					victim = target;
				} else if (!m) {  // an NPC, and a victim already found
					// DOM_Core.isASlaver (C 3664) by DoM's two slaver factions (the PAH / ZaZ slaver checks are not read)
					const auto slaver = [](RE::Actor* a) { return Registry::In(a, "DOMNotPlayerSlaverFaction") || Registry::In(a, "DOMPlayerSlaverFaction"); };
					if (slaver(victim) && !slaver(target)) {
						index = i;
						victim = target;
					}
				} else {
					MindT* vm = MindOf(victim);
					if (!vm) {
						if (!m->is_slaver()) {
							index = i;
							victim = target;
						}
					} else if (m->is_slave() && (!vm->is_slave() || vm->aa_is_trainer())) {
						index = i;
						victim = target;
					}
				}
			}
			Trace(victim ? "GetSceneVictim: found victim " + NameOf(victim) : std::string("GetSceneVictim: WARNING! Could not find a victim"));
			return victim;
		}

		void ActorsCheckOrgasm(const std::vector<RE::Actor*>& a_actors, bool a_hasPlayer)  // 1319
		{
			for (auto* a : a_actors) {
				if (auto* m = MindOf(a)) {
					m->handleSexOrgasm(a_hasPlayer);
				}
			}
		}

		void ActorsEndScene(const std::vector<RE::Actor*>& a_actors, const std::vector<std::string>& a_tagList, bool a_hasPlayer)  // 1329
		{
			for (auto* a : a_actors) {
				if (auto* m = MindOf(a)) {
					m->handleSexEnd(a_tagList, a_hasPlayer);
					m->aa_SexlabEndScene();
				} else if (a && !a->IsPlayerRef()) {
					TrainNPC(a);
				} else if (a) {
					Registry::Remove(a, "DOMAnimatingFaction");  // the player's mark (DoM: her alias SexlabEndScene, 16.12)
				}
			}
		}

		bool AllLoaded(const std::vector<RE::Actor*>& a_actors)
		{
			return std::ranges::all_of(a_actors, [](RE::Actor* a) { return a && a->Is3DLoaded(); });
		}

		// --- StartNotSexlab (1015): the scene without an animation framework, three timed steps ----------------------
		void StartNotSexlab(std::vector<RE::Actor*> a_actors, std::string a_tags, bool a_punishment, std::string a_reason, bool a_prepared)
		{
			if (a_actors.empty()) {
				return;
			}
			if (!a_prepared) {
				for (auto* a : a_actors) {
					GetReadyForScene(a);
				}
				if (a_actors.size() == 1) {
					if (auto* m = MindOf(a_actors[0])) {
						m->act_has_sex_alone = true;
					}
				}
			}
			const bool hasPlayer = IsActorPlayer(a_actors);
			const bool aggressive = IsAggressiveScene(a_actors.size(), a_actors[0], a_punishment);
			std::vector<int> sex;
			for (auto* a : a_actors) {
				sex.push_back(GetActorSex(a));
			}
			if (!Contains(a_tags, "Oral") && !Contains(a_tags, "Vaginal") && !Contains(a_tags, "Anal")) {
				a_tags = AddTag(a_tags, "Oral,Vaginal,Anal");
			}
			if (aggressive) {
				a_tags = AddTag(a_tags, "Aggressive");
			}
			const auto tagList = SplitTags(a_tags);
			// DoM bug, fixed: called from StartSexlabWithArrays (1553 / 1568 / 1579 / 1614 / 1677), StartNotSexlab ran the
			// scene flags, the "rape" punishment start and the NPC flags a second time; a prepared scene skips them
			if (!a_prepared) {
				ActorsFlagsForScene(a_actors, hasPlayer, aggressive, a_tags);
			}
			for (auto* a : a_actors) {
				if (auto* m = MindOf(a)) {
					m->aa_OnSexStart(nullptr, hasPlayer, aggressive);  // 1049: OnSexStart(None, has_player, aggro)
				}
				SetAnimatingFaction(a);
			}
			if (!a_prepared && aggressive && a_actors.size() > 1 && MindOf(a_actors[0])) {
				StartPunishingByActor(a_actors[0], a_actors[1], a_reason, "rape");
			}
			bool v = StringHasTag(a_tags, "Vaginal"), an = StringHasTag(a_tags, "Anal"), o = StringHasTag(a_tags, "Oral");
			bool same = true;
			if (!(StringHasTag(a_tags, "Lesbian") || StringHasTag(a_tags, "Gay"))) {
				for (std::size_t i = 1; i < sex.size(); ++i) {
					if (sex[i] % 2 != sex[0] % 2) {
						same = false;
					}
				}
			}
			if (!v && !an && !o) {
				v = an = o = true;
			}
			ActorsStartScene(a_actors, tagList, v, an, o, same);
			if (hasPlayer) {
				HoldBus(true, "DoM sex scene (no animation framework)", a_actors);
			}
			logger::info("sex: timed scene without an animation framework for {} actor(s) ({}{})", a_actors.size(), a_tags, aggressive ? ", aggressive" : "");
			std::vector<RE::FormID> ids;
			for (auto* a : a_actors) {
				ids.push_back(IdOf(a));
			}
			const auto resolve = [ids] {
				std::vector<RE::Actor*> out;
				for (auto id : ids) {
					if (auto* a = ActorById(id)) {
						out.push_back(a);
					}
				}
				return out;
			};
			After(10s, [resolve, hasPlayer, tagList] {
				ActorsCheckOrgasm(resolve(), hasPlayer);
				After(10s, [resolve, hasPlayer, tagList] {
					ActorsEndScene(resolve(), tagList, hasPlayer);
					After(10s, [resolve, hasPlayer] {
						for (auto* a : resolve()) {
							ClearAnimatingFaction(a);
						}
						if (hasPlayer) {
							HoldBus(false, "DoM sex scene (no animation framework) ended");
						}
					});
				});
			});
		}

		// --- PostRape (1962): the victim of an aggressive DoM scene plays its trauma idles ---------------------------
		void PostRape(RE::FormID a_victim)
		{
			auto* victim = ActorById(a_victim);
			if (!victim || victim->IsPlayerRef()) {
				return;  // DoM bug, fixed: PostRape (1967) used controller.VictimRef without a check
			}
			MindT*      m = MindOf(victim);
			std::string in = m && !m->act_SexlabAnimIn.empty() ? m->act_SexlabAnimIn : Animator::PoseFromList("DOMIdlePostRapeIn", -1, "IdleWounded_02");
			std::string out = m && !m->act_SexlabAnimOut.empty() ? m->act_SexlabAnimOut : Animator::PoseFromList("DOMIdlePostRapeOut", -1, "DOMWounded02Exit");
			const float delay = std::max(0.0f, Num("postRapeDelay"));
			Vm::CallNative(victim, "AllowPCDialogue", {}, false);
			After(1s, [a_victim, in, out, delay] {
				auto* v = ActorById(a_victim);
				if (!v || Forms::IsDeadState(v)) {
					return;
				}
				if (Captivity::AnimationAllowed(v, in)) {
					v->NotifyAnimationGraph(in);
				}
				After(std::chrono::milliseconds(static_cast<int>(delay * 1000.0f)), [a_victim, out] {
					auto* v2 = ActorById(a_victim);
					if (!v2 || Forms::IsDeadState(v2)) {
						return;
					}
					if (Captivity::AnimationAllowed(v2, out)) {
						v2->NotifyAnimationGraph(out);
					}
					After(2500ms, [a_victim] {
						auto* v3 = ActorById(a_victim);
						if (!v3 || Forms::IsDeadState(v3)) {
							return;
						}
						Vm::CallNative(v3, "AllowPCDialogue", {}, true);
						const auto* person = Registry::Find(v3);
						if (Registry::In(v3, "DOMActionTied")) {
							if (person && !person->pose.empty() && Captivity::AnimationAllowed(v3, person->pose)) {
								v3->NotifyAnimationGraph(person->pose);
							}
						} else if (Captivity::AnimationAllowed(v3, "IdleWipeBrow")) {
							v3->NotifyAnimationGraph("IdleWipeBrow");
						}
						logger::info("sex: {} {:08X} post-rape idles done", NameOf(v3), v3->GetFormID());
					});
				});
			});
			// Deviation: DoM's SetDontMove(true / false) around these idles (1970 / 1993) is not done: a held captive's
			// movement belongs to Captivity, and SetDontMove(false) would let a tied captive walk away
		}

		// --- SexLab: start (1571-1678) -------------------------------------------------------------------------------
		void StartFailed(const std::vector<RE::FormID>& a_ids, const std::string& a_tags, bool a_punishment, const std::string& a_reason, const char* a_why)
		{
			std::vector<RE::Actor*> actors;
			std::vector<RE::Actor*> busy;
			for (auto id : a_ids) {
				if (auto* a = ActorById(id)) {
					actors.push_back(a);
					if (IsActorActive(a)) {  // 141: in a SexLab scene (its animating faction / SexLabActive) or an OStim one
						busy.push_back(a);
					}
				}
			}
			RE::FormID punished = 0, punisher = 0;
			if (const auto it = std::ranges::find_if(g_requests, [&](const Request& r) { return r.actors == a_ids; }); it != g_requests.end()) {
				punished = it->punished;
				punisher = it->punisher;
			}
			std::erase_if(g_requests, [&](const Request& r) { return r.actors == a_ids; });
			// An actor that is gone or already in another scene (SexLab P+ StartScene answers None for it): DoM's P+ path
			// (StartSexlabPP 1680-1712) then started nothing at all. Deviation kept for the other failures: the timed scene
			// runs instead. Never on an actor another scene holds - DoM's sex effects (training, moods, the punishment) on a
			// body that is busy elsewhere (audit 18.12 row 14). The flags this start set are taken back from the actors that
			// are free; those in the other scene are left to it.
			if (!busy.empty() || actors.size() != a_ids.size()) {
				// Deviation (DoM's P+ path left it running): the "rape" punishment this start began (1512
				// StartPunishingByActor) is taken back, whether she is free or held by the other scene - it is this
				// start's, the other scene does not end it (Mind::CancelPunishing: EndPunishing's resets, no training)
				// not when another DoM start holds her (a scene of DoM already running on her, or a start still pending):
				// that scene's end closes the punishment, and cancelling here would wipe its reason (review 19.12)
				const bool otherStart = std::ranges::any_of(g_requests, [&](const Request& r) { return std::ranges::find(r.actors, punished) != r.actors.end(); });
				if (auto* v = ActorById(punished)) {
					if (auto* m = MindOf(v); m && !m->sex_active && !otherStart) {
						m->CancelPunishing(ActorById(punisher));
					}
				}
				for (auto* a : actors) {
					if (std::ranges::find(busy, a) != busy.end()) {
						continue;
					}
					if (auto* m = MindOf(a)) {
						// the closing of handleSexEnd (M 11294-11319) without the scene's effects: the undress before sex
						// back (RedressAfterSex 16566 - StartSexlabWithArrays undressed the victim, UndressActorBeforeSex
						// 717), A 7902 OnSexEnd (canAnimateSexlab / canIdleSexlab back - OnSexStart 7921 took them -,
						// SexlabEndScene 23631, ResumeBehaviour) and the scene flags SetSexFlags (855) / OnSexStart set.
						// The port ran SexlabEndScene alone: the captive could not animate or idle until her next scene
						m->RedressAfterSex(ActorById(punisher));
						m->aa_OnSexEnd();
						m->sex_is_non_consensual = m->sex_is_dominant = m->sex_is_threesome = m->sex_is_interracial = m->sex_with_player = false;
						m->sex_with_animal = m->sex_with_undead = m->sex_with_creature = m->sex_with_animunculi = false;
						m->sex_with_taboo = m->sex_with_inlaw = m->sex_with_relative = false;
					} else {
						// SetSexFlagsNPC (877) and HandleSexStartNPC (892) of this start. The player too: SetSexFlagsNPC
						// marks her Aggressive (first actor) / Threesome like any NPC; she kept them after a failed start
						for (const char* f : { "DOMAnimatingWithPlayer", "DOMAnimatingAggressive", "DOMAnimatingThreesome", "DOMAnimatingVaginal",
								 "DOMAnimatingAnal", "DOMAnimatingOral", "DOMAnimatingSame" }) {
							Registry::Remove(a, f);
						}
						// GetReadyForScene (752 / 1073) marked every actor, the player too, with DOMAnimatingFaction 2; the
						// player and free NPCs would stay "busy in a scene" until the next load (as ActorsEndScene does)
						if (Registry::Rank(a, "DOMAnimatingFaction") == 2) {
							Registry::Remove(a, "DOMAnimatingFaction");
						}
					}
				}
				logger::warn("sex: SexLab did not start the scene ({}); {} - no scene (as DoM's P+ path)", a_why,
					busy.empty() ? std::string("an actor is gone") : NameOf(busy.front()) + " is in another scene");
				return;
			}
			logger::warn("sex: SexLab did not start the scene ({}) - the timed scene runs instead", a_why);
			StartNotSexlab(actors, a_tags, a_punishment, a_reason, true);
		}

		// DoM bug, fixed: StartSexlabPP (1680) asked P+ once, with every tag required, and fell back to the timed scene
		// without animations when nothing matched (a female player and a female slave: Aggressive + Lesbian + femdom
		// matched 0 of 1179 scenes). The tags are relaxed step by step, like the classic path does it: first without
		// the tags DoM adds itself (GetAdditionalTags), then without the kinky choices (only the act: Vaginal, Oral,
		// Anal), then without the act, then without any tag. A scene that was aggressive keeps "Aggressive" until the
		// last step, so a rape never turns into a gentle scene while an aggressive one exists for these actors.
		std::vector<std::string> PPlusTagSteps(const std::string& a_tags, const std::string& a_callerTags)
		{
			const bool  aggressive = StringHasTag(a_tags, "Aggressive");
			const auto  withAggressive = [&](std::string a_set) {
				if (aggressive && !StringHasTag(a_set, "Aggressive")) {
					a_set = AddTag(a_set, "Aggressive");
				}
				return a_set;
			};
			std::string act;
			for (const char* t : { "Vaginal", "Oral", "Anal" }) {
				if (StringHasTag(a_callerTags, t)) {
					act = AddTag(act, t);
				}
			}
			std::vector<std::string> steps;
			for (const auto& tags : { a_tags, withAggressive(a_callerTags), withAggressive(act), withAggressive(""), std::string() }) {
				if (std::ranges::find(steps, tags) == steps.end()) {
					steps.push_back(tags);
				}
			}
			return steps;
		}

		void StartSexLabPPlus(const std::vector<RE::Actor*>& a_actors, const std::string& a_tags, const std::string& a_callerTags, RE::Actor* a_victim,
			bool a_aggressive, RE::TESObjectREFR* a_center, bool a_allowBed, std::string a_hook, bool a_punishment, const std::string& a_reason)  // StartSexlabPP 1680
		{
			if (a_hook.empty()) {
				a_hook = a_aggressive ? "PostRape" : "PostFornicate";
			}
			std::vector<RE::FormID> ids;
			for (auto* a : a_actors) {
				ids.push_back(IdOf(a));
			}
			const RE::FormID victim = a_aggressive ? IdOf(a_victim) : 0;
			const RE::FormID center = a_center ? a_center->GetFormID() : 0;
			const auto       steps = std::make_shared<std::vector<std::string>>(PPlusTagSteps(a_tags, a_callerTags));
			auto             step = std::make_shared<std::function<void(std::size_t)>>();
			*step = [=](std::size_t a_index) {
				if (a_index >= steps->size()) {
					StartFailed(ids, a_tags, a_punishment, a_reason, "StartScene returned None");
					return;
				}
				std::vector<RE::Actor*> actors;
				for (auto id : ids) {
					if (auto* a = ActorById(id)) {
						actors.push_back(a);
					}
				}
				if (actors.size() != ids.size()) {
					StartFailed(ids, a_tags, a_punishment, a_reason, "an actor is gone");
					return;
				}
				const std::string& tags = (*steps)[a_index];
				RE::Actor*         submissive = ActorById(victim);
				RE::TESObjectREFR* c = center ? RE::TESForm::LookupByID<RE::TESObjectREFR>(center) : nullptr;
				const bool sent = Vm::CallMethod(g_env.framework, "SexLabFramework", "StartScene",
					OnMain([=](RE::BSScript::Variable a_thread) {
						if (!a_thread.IsObject() || !a_thread.GetObject()) {
							if (a_index + 1 < steps->size()) {
								logger::info("sex: P+ found no scene for [{}], trying [{}]", tags, (*steps)[a_index + 1]);
							}
							(*step)(a_index + 1);
							return;
						}
						if (a_index > 0) {
							logger::info("sex: P+ started the scene with the tags [{}]", tags);
						}
						if (victim) {  // DoM bug, fixed: 1709 disallowed the redress of the first actor, who need not be the victim
							if (auto* v = ActorById(victim); v && Vm::Get()) {
								auto         object = a_thread.GetObject();
								Vm::Callback none;
								Vm::Get()->DispatchMethodCall(object, "SetIsRedressAllowed", RE::MakeFunctionArguments(std::move(v), false), none);
							}
						}
					}),
					std::move(actors), std::string(tags), std::move(submissive), std::move(c), static_cast<std::int32_t>(a_allowBed ? 1 : 0), std::string(a_hook));
				if (!sent) {
					StartFailed(ids, a_tags, a_punishment, a_reason, "the call could not be sent");
				}
			};
			(*step)(0);
		}

		// the classic API (and P+ with "UseSexlapPPlusSSA" off): GetAnimationsByTags (639) then StartSex (1179)
		void StartSexLabClassic(const std::vector<RE::Actor*>& a_actors, const std::string& a_tags, const std::string& a_suppressed, bool a_requireAll, RE::Actor* a_victim,
			bool a_aggressive, RE::TESObjectREFR* a_center, bool a_allowBed, std::string a_hook, bool a_punishment, const std::string& a_reason)
		{
			if (a_hook.empty()) {
				a_hook = a_aggressive ? "PostRape" : "PostFornicate";
			}
			std::vector<RE::FormID> ids;
			for (auto* a : a_actors) {
				ids.push_back(IdOf(a));
			}
			// GetAnimationsByTagsNoExtra (579): with the tags, without RequireAll, without tags, without suppression
			struct Try
			{
				std::string tags, suppressed;
				bool        all;
			};
			auto tries = std::make_shared<std::vector<Try>>(std::vector<Try>{ { a_tags, a_suppressed, a_requireAll }, { a_tags, a_suppressed, false }, { "", a_suppressed, false },
				{ "", "", false } });
			const auto nac = static_cast<std::int32_t>(a_actors.size());
			const RE::FormID victim = a_aggressive ? IdOf(a_victim) : 0;
			const RE::FormID center = a_center ? a_center->GetFormID() : 0;
			auto step = std::make_shared<std::function<void(std::size_t)>>();
			*step = [=](std::size_t a_index) {
				if (a_index >= tries->size()) {
					StartFailed(ids, a_tags, a_punishment, a_reason, "no animation for the actors");
					return;
				}
				const auto& t = (*tries)[a_index];
				const bool sent = Vm::CallMethod(g_env.framework, "SexLabFramework", "GetAnimationsByTags",
					OnMain([=](RE::BSScript::Variable a_anims) {
						auto array = a_anims.IsArray() ? a_anims.GetArray() : nullptr;
						if (!array || array->size() == 0) {
							(*step)(a_index + 1);
							return;
						}
						std::vector<RE::Actor*> actors;
						for (auto id : ids) {
							actors.push_back(ActorById(id));
						}
						RE::Actor*         v = ActorById(victim);
						RE::TESObjectREFR* c = center ? RE::TESForm::LookupByID<RE::TESObjectREFR>(center) : nullptr;
						auto*              vm = Vm::Get();
						// the animations go back as SexLab gave them (sslBaseAnimation[]): the arguments are packed by hand
						std::vector<RE::BSScript::Variable> raw(6);
						raw[0].Pack(std::move(actors));
						raw[1] = a_anims;
						raw[2].Pack(v);
						raw[3].Pack(c);
						raw[4].Pack(a_allowBed);
						raw[5].Pack(std::string(a_hook));
						auto* args = new RawArgs(std::move(raw));
						Vm::Callback then = OnMain([=](RE::BSScript::Variable a_tid) {
							if (!a_tid.IsInt() || a_tid.GetSInt() < 0) {
								StartFailed(ids, a_tags, a_punishment, a_reason, "StartSex returned no thread");
							}
						});
						const bool started = vm && vm->DispatchMethodCall(Vm::HandleOf(g_env.framework), "SexLabFramework", "StartSex", args, then);
						if (!started) {
							StartFailed(ids, a_tags, a_punishment, a_reason, "StartSex could not be sent");
						}
					}),
					nac, std::string(t.tags), std::string(t.suppressed), bool(t.all));
				if (!sent) {
					StartFailed(ids, a_tags, a_punishment, a_reason, "GetAnimationsByTags could not be sent");
				}
			};
			(*step)(0);
		}
	}

	// =================================================================================================== detail
	namespace detail
	{
		std::vector<std::string> SplitTags(std::string_view a_tags)  // PapyrusUtil.StringSplit(tags, ",")
		{
			std::vector<std::string> out;
			std::size_t              start = 0;
			while (start <= a_tags.size()) {
				const auto end = a_tags.find(',', start);
				auto       part = a_tags.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start);
				while (!part.empty() && part.front() == ' ') {
					part.remove_prefix(1);
				}
				while (!part.empty() && part.back() == ' ') {
					part.remove_suffix(1);
				}
				if (!part.empty()) {
					out.emplace_back(part);
				}
				if (end == std::string_view::npos) {
					break;
				}
				start = end + 1;
			}
			return out;
		}

		std::string AddTag(const std::string& a_tags, const std::string& a_tag)  // DOM_Util.AddTag
		{
			if (a_tag.empty()) {
				return a_tags;
			}
			if (a_tags.empty()) {
				return a_tag;
			}
			return a_tags + "," + a_tag;
		}

		bool StringHasTag(std::string_view a_tags, std::string_view a_tag)
		{
			const auto want = Lower(a_tag);
			return std::ranges::any_of(SplitTags(a_tags), [&](const std::string& t) { return Lower(t) == want; });
		}

		bool Contains(std::string_view a_text, std::string_view a_part) { return Lower(a_text).find(Lower(a_part)) != std::string::npos; }

		MindT* MindOf(RE::Actor* a_actor)
		{
			if (!a_actor || a_actor->IsPlayerRef() || !Registry::IsCaptive(a_actor)) {
				return nullptr;
			}
			return Mind::Find(a_actor);
		}

		void SetAnimatingFaction(RE::Actor* a_actor)
		{
			if (a_actor && g_env.animating) {
				Forms::SetFaction(a_actor, g_env.animating, 0);
			}
		}

		void ClearAnimatingFaction(RE::Actor* a_actor)
		{
			if (a_actor && g_env.animating) {
				Forms::RemoveFaction(a_actor, g_env.animating);
			}
		}

		bool IsMarkedAnimating(RE::Actor* a_actor)  // DOM_Ostim 1113
		{
			if (!a_actor) {
				return true;
			}
			if (Registry::Rank(a_actor, "DOMAnimatingFaction") == 2) {  // 2 is sex animation
				return true;
			}
			return g_env.animating && Forms::InFaction(a_actor, g_env.animating);
		}

		void GetReadyForScene(RE::Actor* a_actor)  // 948: DoStandUpAndCalm / StandUpActorFast + CalmActorFast
		{
			if (!a_actor) {
				return;
			}
			a_actor->StopCombat();
			Registry::SetRank(a_actor, "DOMAnimatingFaction", 2);  // 2 is sex animation
		}

		bool IsActorPlayer(const std::vector<RE::Actor*>& a_actors)
		{
			return std::ranges::any_of(a_actors, [](RE::Actor* a) { return a && a->IsPlayerRef(); });
		}

		bool IsTiedActor(RE::Actor* a_actor)  // 750 (DOMPAH.isTied: Paradise Halls' own ties are not read)
		{
			return a_actor && Registry::In(a_actor, "DOMActionTied");
		}

		bool IsAggressiveScene(std::size_t a_nac, RE::Actor* a_first, bool a_punishment)  // 1344
		{
			if (a_nac < 2) {
				return false;
			}
			if (IsTiedActor(a_first)) {
				return true;
			}
			if (a_punishment) {
				return !Opt("alwaysGentleToggle");
			}
			return Opt("alwaysAggressiveToggle");
		}

		int GetActorSex(RE::Actor* a_actor)  // 768
		{
			if (auto* m = MindOf(a_actor)) {
				m->act_was_sexlab_ended = false;
				return m->actorSex % 2;
			}
			return GetGender(a_actor);
		}

		void ActorsFlagsForScene(const std::vector<RE::Actor*>& a_actors, bool a_hasPlayer, bool a_aggressive, const std::string& a_tags)  // 1269
		{
			const bool threesome = a_actors.size() > 2;
			for (std::size_t i = 0; i < a_actors.size(); ++i) {
				if (i == 0) {
					SetSexFlags(a_actors[i], a_hasPlayer, a_aggressive, false, threesome, a_tags);
				} else {
					SetSexFlags(a_actors[i], a_hasPlayer, false, true, threesome, a_tags);
				}
			}
			for (std::size_t i = 0; i < a_actors.size(); ++i) {
				for (std::size_t j = 0; j < a_actors.size(); ++j) {
					if (i != j) {
						SetSpecialFlags(a_actors[i], a_actors[j]);
					}
				}
			}
		}

		void HandleSexStartNPC(RE::Actor* a_actor, bool a_v, bool a_a, bool a_o, bool a_same)  // 892
		{
			if (!a_actor) {
				return;
			}
			if (a_v) {
				Registry::SetRank(a_actor, "DOMAnimatingVaginal", 1);
			}
			if (a_a) {
				Registry::SetRank(a_actor, "DOMAnimatingAnal", 1);
			}
			if (a_o) {
				Registry::SetRank(a_actor, "DOMAnimatingOral", 1);
			}
			if (a_same) {
				Registry::SetRank(a_actor, "DOMAnimatingSame", 1);
			}
		}

		void ActorsStartScene(const std::vector<RE::Actor*>& a_actors, const std::vector<std::string>& a_tagList, bool a_v, bool a_a, bool a_o, bool a_same)  // 1303
		{
			for (std::size_t i = 0; i < a_actors.size(); ++i) {
				if (auto* m = MindOf(a_actors[i])) {
					m->handleSexStart(i == 0, a_tagList);
				} else if (a_actors[i] && !a_actors[i]->IsPlayerRef()) {
					HandleSexStartNPC(a_actors[i], a_v, a_a, a_o, a_same);
				}
			}
		}

		void StartPunishingByActor(RE::Actor* a_slave, RE::Actor* a_abuser, const std::string& a_reason, const std::string& a_type)  // A 12935
		{
			if (auto* m = MindOf(a_slave)) {
				if (m->StartPunishing(a_abuser, a_reason, a_type) && !m->IsObedient()) {
					m->aa_ChooseAnswer("What");
				}
			}
		}

		void HoldBus(bool a_held, const char* a_why, const std::vector<RE::Actor*>& a_scene)
		{
			// first the bit: a released -> held change forgets the captives of an earlier hold (SceneGuard calls the forget
			// of SetKeepAlive on every change, whoever made it - Capture, the timeout, a load); then this scene's captives
			SceneGuard::Set(a_held, a_why);
			if (!a_held) {
				return;
			}
			std::scoped_lock lock(g_busLock);
			for (auto* a : a_scene) {
				if (MindOf(a)) {
					g_busFor.insert(a->GetFormID());
				}
			}
		}
	}

	// =================================================================================================== environment
	bool HasSexLab() { return g_env.sexlab; }
	bool HasSexLabPPlus() { return g_env.sexlab && g_env.sexlabVersion.load() >= 1000000; }
	bool HasOStim() { return g_env.ostim; }

	bool IsAnimating(RE::Actor* a_actor)  // 154
	{
		if (!a_actor) {
			return false;
		}
		if (g_env.animating && Forms::InFaction(a_actor, g_env.animating)) {
			return true;
		}
		return OStim::IsAnimating(a_actor);
	}

	bool IsActorActive(RE::Actor* a_actor)  // 141
	{
		return a_actor && (IsAnimating(a_actor) || (g_env.active && a_actor->HasKeyword(g_env.active)));
	}

	int GetGender(RE::Actor* a_actor)  // 323
	{
		if (!a_actor) {
			return -1;
		}
		// Deviation: SexLab.GetGender (its treat-as-male / female overrides and creature genders) needs a Papyrus call
		// that answers later; the base sex is used, which is what DoM itself uses without SexLab
		auto* base = a_actor->GetActorBase();
		return base ? static_cast<int>(base->GetSex()) : 0;
	}

	float HandleArousalAfterAssign(RE::Actor* a_actor, int a_actorSex)  // 441
	{
		if (!a_actor) {
			return 0.0f;
		}
		if (g_env.arousalLocked) {
			Forms::SetFaction(a_actor, g_env.arousalLocked, 1);
		}
		float value = 0.0f;
		if (g_env.arousal) {
			const auto rank = Forms::FactionRank(a_actor, g_env.arousal);
			value = rank ? static_cast<float>(*rank) : 0.0f;
		}
		if ((a_actorSex % 2) == 0) {  // actors with SOS
			if (static_cast<int>((value - 50.0f) / 5.0f) == 0) {
				a_actor->NotifyAnimationGraph("SOSFlaccid");
			} else {
				HandleArousal(a_actor, 0.0f, value, a_actorSex);
			}
		}
		return value;
	}

	void HandleArousalBeforeClear(RE::Actor* a_actor)  // 465
	{
		if (a_actor && g_env.arousalLocked) {
			Forms::RemoveFaction(a_actor, g_env.arousalLocked);
		}
	}

	void HandleArousal(RE::Actor* a_actor, float a_prev, float a_next, int a_actorSex)  // 474 (+ HandleErection 525)
	{
		if (!a_actor || a_prev == a_next) {
			return;
		}
		if (g_env.arousal) {
			Forms::SetFaction(a_actor, g_env.arousal, std::clamp(static_cast<int>(a_next), 0, 100));
		}
		if (IsAnimating(a_actor)) {
			return;  // handled by the scene (SexLab or OStim): no SOS event into it
		}
		if ((a_actorSex % 2) != 0 || !a_actor->Is3DLoaded()) {
			return;
		}
		const int prev = std::clamp(static_cast<int>((a_prev - 50.0f) / 5.0f), -10, 10);
		const int next = std::clamp(static_cast<int>((a_next - 50.0f) / 5.0f), -10, 10);
		if (prev == next) {
			return;
		}
		if (next < -9) {
			a_actor->NotifyAnimationGraph("SOSFlaccid");
		} else if (next > 9) {
			a_actor->NotifyAnimationGraph("SOSBend9");
		} else {
			a_actor->NotifyAnimationGraph("SOSBend" + std::to_string(next));
		}
	}

	void PlayOrgasm(RE::Actor* a_actor, bool a_isVictim)  // A 23708 / PickVoice 412
	{
		auto* player = Player();
		if (!a_actor || !g_env.sexlab || !g_env.framework || !player || a_actor->GetPosition().GetDistance(player->GetPosition()) > 1000.0f) {
			return;
		}
		// SexLab.PickVoice(akRef).Moan(akRef, 100, isVictim): two calls, the second on the voice the first returns
		// (Deviation: the orgasm sound effect of SexLab's config, a property chain, is not played)
		const auto id = a_actor->GetFormID();
		RE::Actor* actor = a_actor;
		Vm::CallMethod(g_env.framework, "SexLabFramework", "PickVoice",
			Vm::OnResult([id, a_isVictim](RE::BSScript::Variable a_voice) {
				if (!a_voice.IsObject() || !a_voice.GetObject()) {
					return;
				}
				if (auto* who = RE::TESForm::LookupByID<RE::Actor>(id); who && Vm::Get()) {
					auto         voice = a_voice.GetObject();
					Vm::Callback none;
					Vm::Get()->DispatchMethodCall(voice, "Moan", RE::MakeFunctionArguments(std::move(who), std::int32_t(100), bool(a_isVictim)), none);
				}
			}),
			std::move(actor));
	}

	void TrainNPC(RE::Actor* a_target)  // 812
	{
		if (!a_target || Registry::Rank(a_target, "DOMAnimatingFaction") != 2) {  // 2 is sex animation
			return;
		}
		Registry::Remove(a_target, "DOMAnimatingFaction");
		const auto trainVirginity = [&](const char* a_faction) {  // 788
			if (Registry::Rank(a_target, a_faction) > 1) {
				return;  // already processed
			}
			Registry::SetRank(a_target, a_faction, Registry::In(a_target, "DOMAnimatingWithPlayer") ? 2 : 3);
		};
		const auto trainSex = [&](const char* a_faction, const char* a_facet, float a_base) {  // 804
			// Deviation: DoM adds SexLab's stat of the act for an NPC not yet in the faction (GetStat); SexLab's stats are
			// not read here, and DOM_Interactor.TrainFactionWithFacetByName is the faction plus the amount scaled by the facet
			const float facet = Personality::GetFacetValueByName(a_target, a_facet);
			const int   rank = std::max(0, Registry::Rank(a_target, a_faction));
			Registry::SetRank(a_target, a_faction, std::min(100, rank + static_cast<int>(a_base * (0.5f + facet))));
		};
		const auto trainFaction = [&](const char* a_faction, int a_value) {  // 776
			int rank = Registry::Rank(a_target, a_faction);
			if (rank >= 127) {
				return;
			}
			Registry::SetRank(a_target, a_faction, std::max(rank, 0) + a_value);
		};
		if (Registry::In(a_target, "DOMAnimatingVaginal")) {
			trainVirginity("DOMVirginVaginal");
			trainSex("DOMTrainVaginal", "vaginal", 5.0f);
			Registry::Remove(a_target, "DOMAnimatingVaginal");
		}
		if (Registry::In(a_target, "DOMAnimatingAnal")) {
			trainVirginity("DOMVirginAnal");
			trainSex("DOMTrainAnal", "anal", 5.0f);
			Registry::Remove(a_target, "DOMAnimatingAnal");
		}
		if (Registry::In(a_target, "DOMAnimatingOral")) {
			trainVirginity("DOMVirginOral");
			trainSex("DOMTrainOral", "oral", 5.0f);
			Registry::Remove(a_target, "DOMAnimatingOral");
		}
		if (Registry::In(a_target, "DOMAnimatingThreesome")) {
			trainVirginity("DOMVirginGangbang");
			Registry::Remove(a_target, "DOMAnimatingThreesome");
		}
		if (Registry::In(a_target, "DOMAnimatingSame")) {
			trainVirginity("DOMVirginSame");
			Registry::Remove(a_target, "DOMAnimatingSame");
		}
		if (Registry::In(a_target, "DOMAnimatingWithPlayer")) {
			trainFaction("DOMNbSex", 1);
			if (Registry::In(a_target, "DOMAnimatingAggressive")) {
				trainFaction("DOMNbRape", 1);
				Registry::Remove(a_target, "DOMAnimatingAggressive");
			}
			Registry::Remove(a_target, "DOMAnimatingWithPlayer");
		} else if (Registry::In(a_target, "DOMAnimatingAggressive")) {
			Registry::Remove(a_target, "DOMAnimatingAggressive");
		}
		logger::info("sex: {} {:08X} (not a captive) learned from the scene", NameOf(a_target), a_target->GetFormID());
	}

	void OnSceneEndJoin(RE::Actor* a_actor)  // A 23643
	{
		if (!a_actor || g_join[0] != a_actor->GetFormID()) {
			return;
		}
		int rank = Registry::Rank(a_actor, "DOMSexlabLoadSlave");
		if (rank > 10) {
			rank -= 10;
			Registry::SetRank(a_actor, "DOMSexlabLoadSlave", rank);  // not in scene
			SetGlobal("DOM_SexlabLoadSlave", static_cast<float>(rank));
		}
	}

	bool InDomScene(RE::Actor* a_actor)
	{
		if (!a_actor) {
			return false;
		}
		const auto id = a_actor->GetFormID();
		return std::ranges::any_of(g_threads, [id](const auto& kv) { return std::ranges::find(kv.second.actors, id) != kv.second.actors.end(); });
	}

	// =================================================================================================== scenes
	namespace
	{
		// StartSexlabWithArrays (1445) / StartSexlabWithAnims (1717: the given animations are not passed through - the
		// tags choose, Deviation)
		void StartScene(std::vector<RE::Actor*> a_actors, std::string a_tags, bool a_punishment, std::string a_reason, RE::TESObjectREFR* a_center, bool a_allowBed,
			std::string a_hook, bool a_forceOStim)
		{
			std::erase(a_actors, nullptr);  // CheckValidActors 1231
			if (a_actors.empty()) {
				return;
			}
			for (auto* a : a_actors) {  // ActorsReadyForScene 1255
				GetReadyForScene(a);
			}
			if (a_actors.size() == 1) {
				if (auto* m = MindOf(a_actors[0])) {
					m->act_has_sex_alone = true;
				}
			}
			const std::size_t nac = a_actors.size();
			const bool        hasPlayer = IsActorPlayer(a_actors);
			RE::Actor*        victim = GetSceneVictim(a_actors);
			const bool        aggressive = IsAggressiveScene(nac, a_actors[0], a_punishment);
			std::vector<int>  sex;
			bool              allGirls = true, femdom = false, hasNPCs = false;
			for (auto* a : a_actors) {
				sex.push_back(GetActorSex(a));
				if (sex.back() % 2 == 0) {
					allGirls = false;
				}
				if (a->IsPlayerRef() && sex.back() % 2 == 1) {
					femdom = true;
				}
				if (!a->IsPlayerRef() && !MindOf(a)) {
					hasNPCs = true;
				}
			}
			// DoM bug, fixed: "actorsSex[i]" after the loop (1479 / 1755) read one past the actors (always 0 in DoM's
			// int[8], so never femdom); without the player the first actor - the one being had - decides
			if (!hasPlayer && nac > 1 && sex[0] % 2 == 1) {
				femdom = true;
			}
			const std::string suppressed = GetSuppressedTags(a_actors[0], allGirls, femdom, hasPlayer);
			const std::string callerTags = a_tags;  // before DoM's own additions: the P+ fallback steps drop those first
			a_tags = GetAdditionalTags(a_tags, a_actors[0], allGirls, aggressive, femdom, hasPlayer);
			Trace(std::format("StartSexlabWithArrays: {} actor(s) allgirls={} femdom={} aggressive={} player={} tags={} suppressed={}", nac, allGirls, femdom, aggressive,
				hasPlayer, a_tags, suppressed));

			// OStim (1500): when the settings say so - and (DoM bug, fixed) when SexLab is missing: DoM ran its timed scene
			// without animations although OStim was installed
			if (g_env.ostim && nac > 1) {
				const bool preferOStim = (!Opt("startSexlabPreferablyPlayer") && hasPlayer) || (!Opt("startSexlabPreferablyNPC") && !hasPlayer && hasNPCs) ||
				                         (!Opt("startSexlabPreferablyDOM") && !hasPlayer && !hasNPCs);
				if (a_forceOStim || preferOStim || !g_env.sexlab) {
					OStim::Start(a_actors, a_tags, aggressive, a_reason);
					return;
				}
			}

			ActorsFlagsForScene(a_actors, hasPlayer, aggressive, a_tags);
			RE::FormID punished = 0;
			if (aggressive && nac > 1 && MindOf(a_actors[0])) {  // 1511-1513
				if (!MindOf(a_actors[0])->sex_active) {  // M 21017: in a scene already, no punishment starts
					punished = a_actors[0]->GetFormID();
				}
				StartPunishingByActor(a_actors[0], a_actors[1], a_reason, "rape");
			}
			bool v = StringHasTag(a_tags, "Vaginal"), an = StringHasTag(a_tags, "Anal"), o = StringHasTag(a_tags, "Oral");
			bool same = true;
			if (!(StringHasTag(a_tags, "Lesbian") || StringHasTag(a_tags, "Gay"))) {
				for (std::size_t i = 1; i < nac; ++i) {
					if (sex[i] % 2 != sex[0] % 2) {
						same = false;
					}
				}
			}
			if (!v && !an && !o) {
				v = an = o = true;
			}
			for (auto* a : a_actors) {  // ActorsNPCStartScene 1293
				if (!MindOf(a) && !a->IsPlayerRef()) {
					HandleSexStartNPC(a, v, an, o, same);
				}
			}
			if (!g_env.sexlab || !g_env.framework || !AllLoaded(a_actors)) {
				StartNotSexlab(a_actors, a_tags, a_punishment, a_reason, true);
				return;
			}
			// the captive victim of an aggressive scene: the strip order before sex (UndressActorBeforeSex 717); DoM bug,
			// fixed: the P+ path (StartSexlabPP 1680) never sent it
			if (aggressive && victim) {
				if (auto* m = MindOf(victim)) {
					RE::Actor* abuser = victim == a_actors[0] && nac > 1 ? a_actors[1] : a_actors[0];
					m->UndressBeforeSex(abuser, true);
					m->act_SexlabAnimIn = Animator::PoseFromList("DOMIdlePostRapeIn", m->GetPersonalityIndex(), "IdleWounded_02");
					m->act_SexlabAnimOut = Animator::PoseFromList("DOMIdlePostRapeOut", m->GetPersonalityIndex(), "DOMWounded02Exit");
				}
			}
			Request request;
			for (auto* a : a_actors) {
				request.actors.push_back(a->GetFormID());
			}
			request.tags = SplitTags(a_tags);
			request.aggressive = aggressive;
			request.victim = aggressive ? IdOf(victim) : 0;
			request.punished = punished;
			request.punisher = punished ? a_actors[1]->GetFormID() : 0;
			request.since = std::chrono::steady_clock::now();
			g_requests.push_back(request);
			logger::info("sex: DoM scene for {} actor(s) to SexLab{} ({}{}, victim {})", nac, HasSexLabPPlus() ? " P+" : "", a_tags, aggressive ? ", aggressive" : "",
				NameOf(victim));
			if (HasSexLabPPlus() && Opt("useSexlapPPlusSSA")) {
				StartSexLabPPlus(a_actors, a_tags, callerTags, victim, aggressive, a_center, a_allowBed, a_hook, a_punishment, a_reason);
			} else {
				const bool requireAll = nac <= 2 ? Opt("requireSLTags") : nac == 3 ? Opt("requireSLTags3") : Opt("requireSLTags4");
				StartSexLabClassic(a_actors, a_tags, suppressed, requireAll, victim, aggressive, a_center, a_allowBed, a_hook, a_punishment, a_reason);
			}
		}

		// --- SexLab thread events ---------------------------------------------------------------------------------------
		void OnCaptiveStart(int a_tid, RE::Actor* a_actor, bool a_isVictim)  // DOM_Mind.handleSexEvent 10079
		{
			auto it = g_threads.find(a_tid);
			auto* m = MindOf(a_actor);
			if (it == g_threads.end() || !m || it->second.started.contains(a_actor->GetFormID())) {
				return;
			}
			auto& t = it->second;
			std::vector<RE::Actor*> positions;
			for (auto id : t.actors) {
				if (auto* a = ActorById(id)) {
					positions.push_back(a);
				}
			}
			if (!m->act_was_sexlab_started) {  // not started through DoM: handleOnSexStart 10150
				RE::Actor* other = nullptr;
				for (auto* a : positions) {
					if (a != a_actor) {
						other = a;
						break;
					}
				}
				m->sex_is_threesome = positions.size() > 2;
				m->handleOnSexStartImpl(other, a_isVictim, t.hasPlayer, positions.size() <= 1, positions);
				m->SetSexTags(t.tags);
			}
			m->handleSexStart(a_isVictim, t.tags);
			t.started.insert(a_actor->GetFormID());
			if (t.hasPlayer) {
				HoldBus(true, "sex scene with a captive", { a_actor });
			}
		}

		void OnAnimationStart(int a_tid, RE::TESQuest* a_quest)
		{
			auto actors = ThreadActors(a_quest);
			if (actors.empty()) {
				return;
			}
			Thread t;
			t.quest = a_quest->GetFormID();
			for (auto* a : actors) {
				t.actors.push_back(a->GetFormID());
			}
			t.hasPlayer = IsActorPlayer(actors);
			// ours: a request whose actors are all in this thread
			for (auto r = g_requests.begin(); r != g_requests.end(); ++r) {
				if (std::ranges::all_of(r->actors, [&](RE::FormID id) { return std::ranges::find(t.actors, id) != t.actors.end(); })) {
					t.ours = true;
					t.aggressive = r->aggressive;
					t.victim = r->victim;
					t.tags = r->tags;
					g_requests.erase(r);
					break;
				}
			}
			std::vector<RE::Actor*> captives;
			for (auto* a : actors) {
				if (MindOf(a)) {
					captives.push_back(a);
				}
			}
			g_threads[a_tid] = t;
			logger::info("sex: SexLab thread {} started with {} actor(s), {} captive(s){}{}", a_tid, actors.size(), captives.size(), t.ours ? ", started by DoM" : "",
				t.hasPlayer ? ", with the player" : "");
			if (captives.empty()) {
				return;
			}
			// the scene's tags (P+ sslThreadModel.GetTags), then each captive's victim role (IsVictim) - both answer later
			const auto ids = t.actors;
			const auto then = [a_tid, a_quest](RE::BSScript::Variable a_tags) {
				auto it = g_threads.find(a_tid);
				if (it == g_threads.end()) {
					return;
				}
				if (const auto tags = StringsOf(a_tags); !tags.empty()) {
					it->second.tags = tags;
				}
				for (auto id : it->second.actors) {
					auto* a = ActorById(id);
					auto* m = MindOf(a);
					if (!m) {
						continue;
					}
					if (it->second.ours) {
						OnCaptiveStart(a_tid, a, it->second.aggressive && it->second.victim == id);
						continue;
					}
					RE::Actor* arg = a;
					const bool sent = Vm::CallMethod(a_quest, "sslThreadModel", "IsVictim",
						OnMain([a_tid, id](RE::BSScript::Variable a_victim) {
							auto* who = ActorById(id);
							auto* mm = MindOf(who);
							OnCaptiveStart(a_tid, who, a_victim.IsBool() ? a_victim.GetBool() : (mm && mm->is_slave()));
						}),
						std::move(arg));
					if (!sent) {
						OnCaptiveStart(a_tid, a, m->is_slave());  // DOM_Mind 10094: IsVictim = is_slave without a controller
					}
				}
			};
			if (!Vm::CallMethod(a_quest, "sslThreadModel", "GetTags", OnMain(then))) {
				then(RE::BSScript::Variable{});
			}
		}

		void OnOrgasmStart(int a_tid)  // DOM_Mind.handleSexOrgasmEvent 10732: the first orgasm of the thread
		{
			auto it = g_threads.find(a_tid);
			if (it == g_threads.end()) {
				return;
			}
			auto& t = it->second;
			for (auto id : t.started) {
				if (t.orgasmed.contains(id)) {
					continue;
				}
				if (auto* m = MindOf(ActorById(id))) {
					t.orgasmed.insert(id);
					m->handleSexOrgasm(t.hasPlayer);
				}
			}
		}

		void OnAnimationEnd(int a_tid)  // DOM_Mind.handleSexEndEvent 10937 + PostRape 1962 / PostFornicate 2069
		{
			auto it = g_threads.find(a_tid);
			if (it == g_threads.end()) {
				return;
			}
			const Thread t = it->second;
			g_threads.erase(it);
			for (auto id : t.actors) {
				auto* a = ActorById(id);
				if (!a) {
					continue;
				}
				if (auto* m = MindOf(a)) {
					if (!t.started.contains(id)) {
						continue;  // never got its start (the scene ended before the answers came back)
					}
					if (!m->had_handle_orgasm) {
						m->handleSexOrgasm(t.hasPlayer);
					}
					m->handleSexEnd(t.tags, t.hasPlayer);
				} else if (!a->IsPlayerRef()) {
					TrainNPC(a);
				}
			}
			// GetReadyForScene marked every actor with rank 2; the player (no mind) and a slave whose start never came were
			// left marked, and SceneBusy stayed true for them (DoM: the player's alias SexlabEndScene, 16.12)
			for (auto id : t.actors) {
				if (auto* a = ActorById(id); a && Registry::Rank(a, "DOMAnimatingFaction") == 2) {
					Registry::Remove(a, "DOMAnimatingFaction");
				}
			}
			if (t.ours && t.aggressive && t.victim) {
				PostRape(t.victim);
			}
			if (t.hasPlayer && !t.started.empty()) {
				HoldBus(false, "sex scene with a captive ended");
			}
			logger::info("sex: SexLab thread {} ended ({} captive(s))", a_tid, t.started.size());
		}

		bool FromSexLab(RE::TESForm* a_sender)
		{
			auto* file = a_sender ? a_sender->GetFile(0) : nullptr;
			return file && _stricmp(file->GetFilename().data(), "SexLab.esm") == 0;
		}

		// --- one sink for every mod event (SexLab's SendModEvent, OStim's SKSE events) --------------------------------
		class ModEvents final : public RE::BSTEventSink<SKSE::ModCallbackEvent>
		{
		public:
			RE::BSEventNotifyControl ProcessEvent(const SKSE::ModCallbackEvent* a_event, RE::BSTEventSource<SKSE::ModCallbackEvent>*) override
			{
				if (!a_event) {
					return RE::BSEventNotifyControl::kContinue;
				}
				const std::string_view name = a_event->eventName.c_str();
				const bool sexlab = name == "AnimationStart"sv || name == "AnimationEnd"sv || name == "OrgasmStart"sv;
				const bool ostim = name.size() > 6 && _strnicmp(name.data(), "ostim_", 6) == 0;
				if (!sexlab && !ostim) {
					return RE::BSEventNotifyControl::kContinue;
				}
				std::string      n(name), s(a_event->strArg.c_str());
				const float      num = a_event->numArg;
				const RE::FormID sender = a_event->sender ? a_event->sender->GetFormID() : 0;
				SKSE::GetTaskInterface()->AddTask([n, s, num, sender, sexlab] {
					auto* form = sender ? RE::TESForm::LookupByID(sender) : nullptr;
					if (!sexlab) {
						OStim::OnModEvent(n, s, num, form);
						return;
					}
					if (!FromSexLab(form)) {
						return;
					}
					const int tid = static_cast<int>(num);
					if (n == "AnimationStart") {
						OnAnimationStart(tid, form->As<RE::TESQuest>());
					} else if (n == "OrgasmStart") {
						OnOrgasmStart(tid);
					} else {
						OnAnimationEnd(tid);
					}
				});
				return RE::BSEventNotifyControl::kContinue;
			}
		};

		// --- DOM_Actor scene entry points (A 7993-8328, 13114-13449) ----------------------------------------------------
		MindT* Self(Shim::Call& a_call) { return MindOf(a_call.SelfActor()); }

		// a DOM_Actor argument: the actor in the alias the script object sits on
		RE::Actor* ScriptActor(Shim::Call& a_call, std::size_t a_index)
		{
			auto& var = a_call.ArgVar(a_index);
			if (!var.IsObject()) {
				return nullptr;
			}
			auto  object = var.GetObject();
			auto* policy = a_call.vm.GetObjectHandlePolicy();
			if (!object || !policy) {
				return nullptr;
			}
			auto* alias = static_cast<RE::BGSRefAlias*>(policy->GetObjectForHandle(RE::BGSRefAlias::VMTYPEID, object->GetHandle()));
			return alias ? alias->GetActorReference() : nullptr;
		}

		// the DOM_Actor script object of a captive (functions that return a DOM_Actor)
		RE::BSTSmartPointer<RE::BSScript::Object> DomActorScript(RE::Actor* a_actor)
		{
			RE::BSTSmartPointer<RE::BSScript::Object> object;
			const auto*                               person = a_actor ? Registry::Find(a_actor) : nullptr;
			auto*                                     quest = person ? RE::TESForm::LookupByID<RE::TESQuest>(person->aliasQuest) : nullptr;
			auto*                                     vm = Vm::Get();
			if (!quest || !vm || !person->Is(Registry::kCaptive)) {
				return object;
			}
			for (auto* base : quest->aliases) {
				if (base && base->aliasID == static_cast<std::uint32_t>(person->aliasID) && base->GetVMTypeID() == RE::BGSRefAlias::VMTYPEID) {
					auto* policy = vm->GetObjectHandlePolicy();
					if (policy) {
						vm->FindBoundObject(policy->GetHandleForObject(RE::BGSRefAlias::VMTYPEID, base), "DOM_Actor", object);
					}
					break;
				}
			}
			return object;
		}

		// A 7993 Anim_OStim / A 8059 Anim_Sexlab: the two-actor scene, the slave first
		void AnimWith(RE::Actor* a_slave, RE::Actor* a_other, const std::string& a_tag, bool a_punishment, const std::string& a_reason, bool a_ostim)
		{
			auto* m = MindOf(a_slave);
			if (!m) {
				return;
			}
			if (!a_other) {
				a_other = Player();
			}
			if (auto* other = MindOf(a_other); other && other != m) {  // Anim_SexlabWithActor 8068
				const bool withPlayer = false;  // mind.is_player_actor: never
				m->act_has_sex_with_player = withPlayer;
				other->aa_OnSexStart(m, withPlayer, false);
				Mind::Find(a_slave);
				m->aa_OnSexStart(other, withPlayer, a_punishment);
			} else if (a_other->IsPlayerRef()) {  // Anim_SexlabWithNPC 8097 with the player (DOMPlayerAlias.actor_alias = None here)
				m->act_has_sex_with_player = true;
				m->aa_OnSexStart(nullptr, true, a_punishment);
			} else {
				m->act_has_sex_with_player = false;
				m->aa_OnSexStartNPC(a_other, false, a_punishment);
			}
			StartScene({ a_slave, a_other }, a_tag, a_punishment, a_reason, nullptr, true, "", a_ostim);
		}

		// A 8125 Anim_SexlabOnNPC: the slave takes the other actor
		void AnimOnNPC(RE::Actor* a_slave, RE::Actor* a_other, const std::string& a_tag, bool a_punishment, const std::string& a_reason)
		{
			auto* m = MindOf(a_slave);
			if (!m) {
				return;
			}
			if (!a_other) {
				a_other = Player();
			}
			const bool withPlayer = a_other->IsPlayerRef();
			m->act_has_sex_with_player = withPlayer;
			if (auto* other = MindOf(a_other); other && other != m) {
				// DoM: akOtherActor.OnSexStart(self, ...) only - this slave's own start comes from the scene event
				other->aa_OnSexStart(m, withPlayer, a_punishment);
				Mind::Find(a_slave);
			} else {
				m->aa_OnSexStartOnNPC(a_other, withPlayer, a_punishment);
			}
			StartScene({ a_other, a_slave }, a_tag, a_punishment, a_reason, nullptr, true, "", false);
		}

		// A 8150-8328: threesomes / foursomes. a_partners: other captives; a_npc: an NPC (or nullptr); a_player: with the player
		void AnimGroup(RE::Actor* a_slave, std::vector<RE::Actor*> a_partners, RE::Actor* a_npc, bool a_player, const std::string& a_tag, bool a_punishment,
			const std::string& a_reason)
		{
			auto* m = MindOf(a_slave);
			std::erase_if(a_partners, [&](RE::Actor* a) { return !MindOf(a) || a == a_slave; });
			if (!m || a_partners.empty()) {
				return;  // "need a partner for threesomes!"
			}
			std::vector<MindT*> minds;
			for (auto* a : a_partners) {
				minds.push_back(MindOf(a));
			}
			for (auto* other : minds) {
				other->aa_OnSexStart(m, a_player, false);
			}
			Mind::Find(a_slave);
			m->aa_OnSexStart(minds[0], a_player, a_punishment);
			for (std::size_t i = 0; i < minds.size(); ++i) {
				m->aa_SetSexPartner(minds[i]);
				for (std::size_t j = 0; j < minds.size(); ++j) {
					if (i != j) {
						minds[i]->aa_SetSexPartner(minds[j]);
					}
				}
				if (a_npc) {
					minds[i]->aa_SetActorPartner(a_npc);
				}
			}
			if (a_npc) {
				m->aa_SetActorPartner(a_npc);
			}
			std::vector<RE::Actor*> actors{ a_slave };
			actors.insert(actors.end(), a_partners.begin(), a_partners.end());
			if (a_npc) {
				actors.push_back(a_npc);
			}
			if (a_player) {
				actors.push_back(Player());
			}
			StartScene(actors, a_tag, a_punishment, a_reason, nullptr, true, "", false);
		}

		// A 13240 StartSexWith family: the answer first (WillObey(21 "no_sex", -15 naivety, 19 sex_training)) unless aggro
		bool Asks(MindT* a_mind, bool a_aggro)
		{
			if (a_aggro) {
				a_mind->aa_ChooseAnswer("What");
				return true;
			}
			if (!a_mind->WillObey(21, -15, 19)) {
				a_mind->aa_ChooseAnswer("No");
				return false;
			}
			a_mind->aa_ChooseAnswer("Yes");
			return true;
		}

		// the type numbers of Dialogue_StartSexWith (A 13014) and the rank DOM_Core keeps on the actors to join
		void SetActorToJoin(int a_slot, RE::Actor* a_actor, int a_type)  // C 10300 / 10309 / 10322
		{
			if (!a_actor || a_slot < 0 || a_slot > 2) {
				return;
			}
			for (int i = 0; i < a_slot; ++i) {
				if (g_join[static_cast<std::size_t>(i)] == a_actor->GetFormID()) {
					return;
				}
			}
			if (auto* old = ActorById(g_join[static_cast<std::size_t>(a_slot)]); old && old != a_actor) {
				Registry::Remove(old, "DOMSexlabLoadSlave");
			}
			g_join[static_cast<std::size_t>(a_slot)] = a_actor->GetFormID();
			Registry::SetRank(a_actor, "DOMSexlabLoadSlave", a_type);
			SetGlobal("DOM_SexlabLoadSlave", static_cast<float>(a_type));
			for (int i = 0; i < a_slot; ++i) {  // correct the earlier actors' rank
				if (auto* earlier = ActorById(g_join[static_cast<std::size_t>(i)])) {
					Registry::SetRank(earlier, "DOMSexlabLoadSlave", a_type);
				}
			}
		}

		void ResetActorToJoin(int a_slot, RE::Actor* a_actor)  // C ResetDOMActor1ToJoinSexlab ...
		{
			if (!a_actor || g_join[static_cast<std::size_t>(a_slot)] != a_actor->GetFormID()) {
				return;
			}
			Registry::Remove(a_actor, "DOMSexlabLoadSlave");
			g_join[static_cast<std::size_t>(a_slot)] = 0;
			if (a_slot == 0) {
				SetGlobal("DOM_SexlabLoadSlave", 0.0f);
			}
		}

		void DialogueStartSexJoin(RE::Actor* a_slave)  // A 13028: this slave joins the one DOM_Core keeps
		{
			auto* m = MindOf(a_slave);
			auto* first = ActorById(g_join[0]);
			if (!m || !first || !MindOf(first)) {
				Trace("Dialogue_StartSexJoin ERROR UNKNOWN ACTOR TO JOIN");
				return;
			}
			int rank = Registry::Rank(first, "DOMSexlabLoadSlave");
			if (rank > 10) {
				rank -= 10;
			}
			auto* second = ActorById(g_join[1]);
			auto* third = ActorById(g_join[2]);
			const auto inScene = [](std::initializer_list<RE::Actor*> a_actors, int a_rank) {
				for (auto* a : a_actors) {
					if (a) {
						Registry::SetRank(a, "DOMSexlabLoadSlave", a_rank);
					}
				}
				SetGlobal("DOM_SexlabLoadSlave", static_cast<float>(a_rank));
			};
			switch (rank) {
			case 8:  // 4some with 3 actors: StartSexWith4AAAA(first, second, third) - the third leads
				if (second && third && MindOf(second) && MindOf(third)) {
					inScene({ first, second, third }, 16);
					if (Asks(m, true)) {
						AnimGroup(a_slave, { first, second, third }, nullptr, false, "", true, "");
					}
				}
				break;
			case 5:  // threesome with 2 actors
				if (second && MindOf(second)) {
					inScene({ first, second }, 15);
					if (Asks(m, true)) {
						AnimGroup(a_slave, { first, second }, nullptr, false, "", true, "");
					}
				}
				break;
			case 4:  // foursome with the player and 2 actors
				if (second && MindOf(second)) {
					inScene({ first, second }, 14);
					if (Asks(m, true)) {
						AnimGroup(a_slave, { first, second }, nullptr, true, "", true, "");
					}
				}
				break;
			case 3:  // threesome with the player and 1 actor
				inScene({ first }, 13);
				if (Asks(m, true)) {
					AnimGroup(a_slave, { first }, nullptr, true, "", true, "");
				}
				break;
			case 2:  // aggressive: StartPunishing(the_actor, "", "rape") -> Anim_Sexlab(first, "", true)
				inScene({ first }, 12);
				if (auto* fm = MindOf(first)) {
					if (fm->StartPunishing(a_slave, "", "rape")) {
						AnimWith(first, a_slave, "", true, "", false);
					}
				}
				break;
			case 1:  // gentle: StartSexWithActor(first, "", false)
				inScene({ first }, 11);
				if (Asks(m, false)) {
					AnimWith(a_slave, first, "", false, "", false);
				}
				break;
			default:
				Trace(std::format("Dialogue_StartSexJoin: type {} is not implemented (DoM: 9 / 7 / 6 neither)", rank));
				break;
			}
		}

		// K 4340 DOMDoSex / K 4382 DOMDoSexOstim for an NPC that is not a captive
		void NpcSex(RE::Actor* a_target, const std::string& a_type, bool a_aggressive, bool a_ostim)
		{
			if (!a_target) {
				return;
			}
			// Deviation: DOM_Interactor.AnswerWhatToSex / WillObeyForSex / AnswerYesToSex (the NPC's answer by its facets and
			// its training factions) are not ported: an NPC that is not a captive always goes along; DoM's DOMDoNPCUnDress
			// before a gentle scene is left to the framework's own strip
			StartScene({ a_target, Player() }, a_type, a_aggressive, "", nullptr, true, "", a_ostim);
		}
	}

	void AnimSexlab(RE::Actor* a_slave, RE::Actor* a_other, const std::string& a_tag, bool a_punishment, const std::string& a_reason)
	{
		AnimWith(a_slave, a_other, a_tag, a_punishment, a_reason, false);
	}

	void AnimOStim(RE::Actor* a_slave, RE::Actor* a_other, const std::string& a_tag, bool a_punishment, const std::string& a_reason)
	{
		AnimWith(a_slave, a_other, a_tag, a_punishment, a_reason, g_env.ostim);
	}

	void ResetJoin(RE::Actor* a_actor)  // SM 424-432 / S 495-503
	{
		for (int slot = 0; a_actor && slot < 3; ++slot) {
			if (g_join[static_cast<std::size_t>(slot)] == a_actor->GetFormID()) {
				ResetActorToJoin(slot, a_actor);
				logger::info("sex: {} {:08X} left join slot {} (released)", NameOf(a_actor), a_actor->GetFormID(), slot + 1);
			}
		}
	}

	void StartSexWith(RE::Actor* a_slave, RE::Actor* a_abuser, const std::string& a_type, bool a_aggro, const std::string& a_reason, bool a_ostim)
	{
		auto* m = MindOf(a_slave);
		if (!m) {
			return;
		}
		ActorAlias::CatchRunaway(a_slave);  // I 3237 CheckRunningAway (missing in the port, 16.12)
		if (!Asks(m, a_aggro)) {
			return;
		}
		AnimWith(a_slave, a_abuser, a_type, a_aggro, a_reason, a_ostim && g_env.ostim);
	}

	// =================================================================================================== life cycle
	namespace
	{
		// DOM_UseOstim (dialogue conditions read it): DOM_Ostim 174-178 at start-up and DOM_MCM 4722-4726 when the toggle
		// "SexLab before OStim (player)" changes. DoM bug, fixed: it followed the SexLab preference even without OStim
		// installed, and stayed 0 with OStim as the only framework
		void ApplyUseOstim() { SetGlobal("DOM_UseOstim", g_env.ostim && (!g_env.sexlab || !Opt("startSexlabPreferablyPlayer")) ? 1.0f : 0.0f); }
	}

	void Install()
	{
		// DOM_MCM 4713-4726: the toggle sets DOM_UseOstim at once (the port set it only on a new game / load)
		Settings::OnChange("UseSexlabBeforeOstimPlayer", ApplyUseOstim);
		auto* data = RE::TESDataHandler::GetSingleton();
		g_env.sexlab = data && data->LookupModByName("SexLab.esm"sv);
		g_env.ostim = data && data->LookupModByName("OStim.esp"sv);
		if (g_env.sexlab) {
			g_env.framework = data->LookupForm<RE::TESQuest>(0x000D62, "SexLab.esm"sv);
			g_env.animating = data->LookupForm<RE::TESFaction>(0x00E50F, "SexLab.esm"sv);
			g_env.forbidden = data->LookupForm<RE::TESFaction>(0x049068, "SexLab.esm"sv);
		}
		// DoM bug, fixed: Initialize (80) read "Beds" from SexLab.esm 049068, the forbidden-actors faction, as a FormList
		// (always None); the bed list is not used by this port (SexLab finds beds itself)
		if (data && data->LookupModByName("SexLabAroused.esm"sv)) {
			g_env.arousal = data->LookupForm<RE::TESFaction>(0x03FC36, "SexLabAroused.esm"sv);
			g_env.arousalLocked = data->LookupForm<RE::TESFaction>(0x07649C, "SexLabAroused.esm"sv);
		} else if (data && data->LookupModByName("ArousedRedux.esm"sv)) {
			g_env.arousal = data->LookupForm<RE::TESFaction>(0x03FC36, "ArousedRedux.esm"sv);
			g_env.arousalLocked = data->LookupForm<RE::TESFaction>(0x07649C, "ArousedRedux.esm"sv);
		}
		g_env.active = RE::TESForm::LookupByEditorID<RE::BGSKeyword>("SexLabActive");
		OStim::Install();
		// a SexLab / OStim scene with a captive may run longer than the bus timeout (180 s): the bit stays while one of the
		// captives it was held for is still in the scene (16.12: released mid-scene, CoD went "not busy" around it)
		// A captive that left its scene is dropped (it cannot keep a later hold alive from an unrelated scene); the list is
		// forgotten whenever the bit changes state (released, or held again by anyone)
		SceneGuard::SetKeepAlive(
			SceneGuard::kDiaryOfMine,
			[] {
				std::scoped_lock lock(g_busLock);
				std::erase_if(g_busFor, [](RE::FormID a_id) { return !IsAnimating(ActorById(a_id)); });
				return !g_busFor.empty();
			},
			[] {
				std::scoped_lock lock(g_busLock);
				g_busFor.clear();
			});
		static ModEvents sink;
		if (auto* source = SKSE::GetModCallbackEventSource()) {
			source->AddEventSink(&sink);
		}
		logger::info("sex: SexLab {} (framework quest {}, animating faction {}), OStim {}, arousal factions {} - scene events from one mod event sink",
			g_env.sexlab ? "found" : "not loaded", g_env.framework != nullptr, g_env.animating != nullptr, g_env.ostim ? "found" : "not loaded", g_env.arousal != nullptr);
	}

	void OnGame()
	{
		g_threads.clear();
		g_requests.clear();
		{
			std::scoped_lock lock(g_busLock);
			g_busFor.clear();
		}
		g_join.fill(0);
		OStim::OnGame();
		// DoM's Initialize: the globals the dialogue conditions read (DOM_HasSexlab, DOM_HasOstim, DOM_UseOstim)
		SetGlobal("DOM_HasSexlab", g_env.sexlab ? 1.0f : 0.0f);
		SetGlobal("DOM_HasOstim", g_env.ostim ? 1.0f : 0.0f);
		ApplyUseOstim();  // DOM_Ostim 174
		if (g_env.sexlab && g_env.sexlabVersion.load() < 0) {
			Vm::CallStatic("SexLabUtil", "GetVersion", Vm::OnResult([](RE::BSScript::Variable a_v) {
				g_env.sexlabVersion = a_v.IsInt() ? a_v.GetSInt() : 0;
				logger::info("sex: SexLab version {} (P+ {})", g_env.sexlabVersion.load(), g_env.sexlabVersion.load() >= 1000000);
			}));
		}
	}

	void Tick()
	{
		const auto now = std::chrono::steady_clock::now();
		std::erase_if(g_requests, [&](const Request& r) { return now - r.since > 60s; });
	}
}

// ======================================================================================================= shim handlers
namespace CoD::Sex
{
	namespace
	{
		using C = Shim::Call;

		// DOM_Sexlab natives that hand SexLab script objects (threads, animations, voices) to their callers or change
		// SexLab's own data: none of DoM's content calls them any more (the core is native), so they answer None and
		// say so once
		void NoSexLabObjects(C& c)
		{
			static std::unordered_set<std::string> said;
			if (said.insert(c.fn.source).second) {
				logger::info("sex: {}.{} - SexLab objects and stats are not passed through here (no caller in DoM's content)", c.fn.script, c.fn.source);
			}
		}

		std::vector<RE::Actor*> ActorArg(C& c, std::size_t a_index)
		{
			auto list = c.Arg<std::vector<RE::Actor*>>(a_index);
			std::erase(list, nullptr);
			return list;
		}

		bool KeywordPart(RE::TESForm* a_form, std::string_view a_part)
		{
			auto* f = a_form ? a_form->As<RE::BGSKeywordForm>() : nullptr;
			if (!f) {
				return false;
			}
			for (std::uint32_t i = 0; i < f->numKeywords; ++i) {
				if (auto* k = f->keywords[i]; k && Contains(k->GetFormEditorID(), a_part)) {
					return true;
				}
			}
			return false;
		}

		void SetNoOrgasm(RE::Actor* a_slave)  // A 18063 SetShouldBeNoOrgasm
		{
			auto* m = MindOf(a_slave);
			if (!m) {
				return;
			}
			bool broken;
			if (m->WillObey(17, -36, 5, 1.0f, false)) {
				broken = true;
			} else {
				broken = Mind::RandomFloat() < m->MOD_Naivety() || Mind::RandomFloat() * 100.0f < m->submission();
			}
			if (!broken) {
				m->SetNextPunishmentReasonForceMessage(17, " doesn't care about " + m->GetOwnerPossessive() + " orders");  // "didnt listen"
				m->aa_ChooseAnswer("No");
				m->MakeAngryFor(10.0f);
				m->set_should_be_noorgasm(false);
				return;
			}
			if (m->should_be_noorgasm()) {
				return;
			}
			m->aa_ChooseAnswer("Yes");
			m->set_should_be_noorgasm(true);
			m->SendNotificationOrder(m->name + " is not allowed to orgasm");
		}

		void UnsetNoOrgasm(RE::Actor* a_slave)  // A 18090 UnsetShouldBeNoOrgasm
		{
			auto* m = MindOf(a_slave);
			if (!m) {
				return;
			}
			m->aa_ChooseAnswer(m->IsObedient() ? "Thanks" : "What");
			m->SendNotificationOrder(m->name + " may now orgasm at will ");
			m->set_should_be_noorgasm(false);
		}

		// StartSex* of threesomes / foursomes (A 13291-13449): the slave answers unless aggro, then AnimGroup
		void Group(C& c, std::vector<RE::Actor*> a_partners, RE::Actor* a_npc, bool a_player, std::size_t a_typeArg)
		{
			auto* m = Self(c);
			const bool aggro = c.Arg<bool>(a_typeArg + 1);
			if (m && Asks(m, aggro)) {
				AnimGroup(c.SelfActor(), std::move(a_partners), a_npc, a_player, c.Arg<std::string>(a_typeArg), aggro,
					c.ArgCount() > a_typeArg + 2 ? c.Arg<std::string>(a_typeArg + 2) : std::string());
			}
		}

		// StartSexOnActor* (A 13114-13200): this slave is asked, then the last named captive leads (it starts the scene
		// with the others and this slave as its partners)
		void OnActor(C& c, std::vector<RE::Actor*> a_others, bool a_player, std::size_t a_typeArg)
		{
			auto* m = Self(c);
			auto* self = c.SelfActor();
			std::erase(a_others, nullptr);
			if (!m || a_others.empty() || std::ranges::find(a_others, self) != a_others.end() || Registry::In(self, "DOMActionTied")) {
				return;
			}
			if (!m->WillObey(21, -15, 19)) {  // 21 "no_sex", -15 naivety, 19 sex_training
				m->aa_ChooseAnswer("No");
				return;
			}
			m->aa_ChooseAnswer("Yes");
			const auto type = c.Arg<std::string>(a_typeArg);
			const bool aggro = c.Arg<bool>(a_typeArg + 1);
			RE::Actor* leader = a_others.back();
			a_others.pop_back();
			a_others.push_back(self);
			if (a_others.size() == 1 && !a_player) {
				StartSexWith(leader, self, type, aggro, "", false);
			} else if (auto* lm = MindOf(leader); lm && Asks(lm, aggro)) {
				AnimGroup(leader, a_others, nullptr, a_player, type, aggro, "");
			}
		}
	}

	void Define()
	{
		// --- DOM_Sexlab ---------------------------------------------------------------------------------------------
		const auto S = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Sexlab", a_fn, std::move(a_handler)); };
		Shim::Quiet("DOM_Sexlab", "Initialize");     // Install / OnGame
		Shim::Quiet("DOM_Sexlab", "PostRape");       // the native mod event sink (the end of DoM's aggressive scenes)
		Shim::Quiet("DOM_Sexlab", "PostFornicate");
		for (const char* name : { "GetController", "GetbyRegistrar", "GetAnimationsByTag", "GetAnimationsByTags", "GetAnimationsByTagsBase", "GetAnimationsByTagsNoExtra",
				 "GetAnimationsByTagsNoRequireAll", "GetAggressiveFMAnims", "GetVoice", "GetHDTSpell", "PickVoice", "PlayVoice", "PlayMoan", "StripActor", "TrackActor",
				 "UnTrackActor", "TreatAsMale", "TreatAsFemale", "ResetSexuality", "CopyStat", "SetStat", "ClearStats" }) {
			Shim::On("DOM_Sexlab", name, NoSexLabObjects);
		}
		for (const char* name : { "LogAnim", "LogInfo", "LogTrace" }) {
			Shim::On("DOM_Sexlab", name, [](C& c) { Trace(c.Arg<std::string>(0)); });
		}
		S("IsActorActive", [](C& c) { c.Return(IsActorActive(c.Arg<RE::Actor*>(0))); });
		S("IsAnimating", [](C& c) { c.Return(IsAnimating(c.Arg<RE::Actor*>(0))); });
		S("ClearAnimatingFaction", [](C& c) { ClearAnimatingFaction(c.Arg<RE::Actor*>(0)); });
		S("SetAnimatingFaction", [](C& c) { SetAnimatingFaction(c.Arg<RE::Actor*>(0)); });
		S("SetForbidden", [](C& c) {  // 189
			auto* a = c.Arg<RE::Actor*>(0);
			if (a && g_env.forbidden) {
				if (c.Arg<bool>(1)) {
					Forms::SetFaction(a, g_env.forbidden, 0);
				} else {
					Forms::RemoveFaction(a, g_env.forbidden);
				}
			}
		});
		S("GetGender", [](C& c) { c.Return(static_cast<std::int32_t>(GetGender(c.Arg<RE::Actor*>(0)))); });
		S("GetActorSex", [](C& c) { c.Return(static_cast<std::int32_t>(GetActorSex(c.Arg<RE::Actor*>(0)))); });
		S("isTiedActor", [](C& c) { c.Return(IsTiedActor(c.Arg<RE::Actor*>(0))); });
		S("isFemdom", [](C& c) {  // 760
			auto* a = c.Arg<RE::Actor*>(0);
			c.Return(a && a->IsPlayerRef() && c.Arg<std::int32_t>(1) == 1);
		});
		S("isValidActor", [](C& c) { c.Return(c.Arg<RE::Actor*>(0) != nullptr || c.ArgVar(1).IsObject()); });
		S("IsInterracial", [](C& c) { c.Return(IsInterracial(c.Arg<std::int32_t>(0), c.Arg<std::int32_t>(1))); });
		S("isActorPlayer", [](C& c) {
			auto list = ActorArg(c, 1);
			list.resize(std::min<std::size_t>(list.size(), static_cast<std::size_t>(std::max(0, c.Arg<std::int32_t>(0)))));
			c.Return(IsActorPlayer(list));
		});
		S("isAggressiveScene", [](C& c) { c.Return(IsAggressiveScene(static_cast<std::size_t>(std::max(0, c.Arg<std::int32_t>(0))), c.Arg<RE::Actor*>(1), c.Arg<bool>(2))); });
		S("GetArousalValue", [](C& c) {  // 499
			auto*      a = c.Arg<RE::Actor*>(0);
			const auto rank = a && g_env.arousal ? Forms::FactionRank(a, g_env.arousal) : std::nullopt;
			c.Return(rank ? static_cast<float>(*rank) : 0.0f);
		});
		S("SetArousalValue", [](C& c) {  // 509
			if (auto* a = c.Arg<RE::Actor*>(0); a && g_env.arousal) {
				Forms::SetFaction(a, g_env.arousal, std::clamp(static_cast<int>(c.Arg<float>(1)), 0, 100));
			}
		});
		S("HandleArousal", [](C& c) { HandleArousal(c.Arg<RE::Actor*>(0), c.Arg<float>(1), c.Arg<float>(2), c.Arg<std::int32_t>(3)); });
		S("HandleArousalAfterAssign", [](C& c) { c.Return(HandleArousalAfterAssign(c.Arg<RE::Actor*>(0), c.Arg<std::int32_t>(1))); });
		S("HandleArousalBeforeClear", [](C& c) { HandleArousalBeforeClear(c.Arg<RE::Actor*>(0)); });
		S("HandleErection", [](C& c) { HandleArousal(c.Arg<RE::Actor*>(0), c.Arg<float>(1), c.Arg<float>(2), 0); });
		S("handleSexStartNPC", [](C& c) { HandleSexStartNPC(c.Arg<RE::Actor*>(0), c.Arg<bool>(1), c.Arg<bool>(2), c.Arg<bool>(3), c.Arg<bool>(4)); });
		S("SetSexFlags", [](C& c) { SetSexFlags(c.Arg<RE::Actor*>(0), c.Arg<bool>(2), c.Arg<bool>(3), c.Arg<bool>(4), c.Arg<bool>(5), c.Arg<std::string>(6)); });
		S("SetSexFlagsNPC", [](C& c) { SetSexFlagsNPC(c.Arg<RE::Actor*>(0), c.Arg<bool>(1), c.Arg<bool>(2), c.Arg<bool>(3)); });
		S("SetSpecialFlags", [](C& c) { SetSpecialFlags(c.Arg<RE::Actor*>(0), c.Arg<RE::Actor*>(2)); });
		S("TrainNPC", [](C& c) { TrainNPC(c.Arg<RE::Actor*>(0)); });
		S("TrainFaction", [](C& c) {  // 776
			auto* a = c.Arg<RE::Actor*>(0);
			auto* f = c.Arg<RE::TESFaction*>(1);
			if (a && f && Registry::Rank(a, f) < 127) {
				Registry::SetRank(a, f, std::max(0, Registry::Rank(a, f)) + c.Arg<std::int32_t>(2));
			}
		});
		S("TrainVirginity", [](C& c) {  // 788
			auto* a = c.Arg<RE::Actor*>(0);
			auto* f = c.Arg<RE::TESFaction*>(1);
			if (a && f && Registry::Rank(a, f) <= 1) {
				Registry::SetRank(a, f, !a->IsPlayerRef() && Registry::In(a, "DOMAnimatingWithPlayer") ? 2 : 3);
			}
		});
		S("TrainSex", [](C& c) {  // 804 (without SexLab's stat, see TrainNPC)
			auto* a = c.Arg<RE::Actor*>(0);
			auto* f = c.Arg<RE::TESFaction*>(1);
			if (a && f) {
				const float facet = Personality::GetFacetValueByName(a, c.Arg<std::string>(2));
				Registry::SetRank(a, f, std::min(100, std::max(0, Registry::Rank(a, f)) + static_cast<int>(c.Arg<float>(4) * (0.5f + facet))));
			}
		});
		S("GetReadyForScene", [](C& c) {
			auto* a = c.Arg<RE::Actor*>(0);
			if (!a) {
				a = ScriptActor(c, 1);
			}
			if (!a) {
				a = Player();
			}
			GetReadyForScene(a);
			c.Return(a);
		});
		S("GetSuppressedTags", [](C& c) { c.Return(GetSuppressedTags(c.Arg<RE::Actor*>(0), c.Arg<bool>(1), c.Arg<bool>(3), c.Arg<bool>(4))); });
		S("GetAdditionalTags", [](C& c) {
			c.Return(GetAdditionalTags(c.Arg<std::string>(0), c.Arg<RE::Actor*>(1), c.Arg<bool>(2), c.Arg<bool>(3), c.Arg<bool>(4), c.Arg<bool>(5)));
		});
		S("HasNoStripKeyword", [](C& c) {  // 247
			auto* form = c.Arg<RE::TESForm*>(0);
			auto* f = form ? form->As<RE::BGSKeywordForm>() : nullptr;
			c.Return(f && (f->HasKeywordString("SexLabNoStrip") || (g_env.sexlab && KeywordPart(form, "NoStrip"))));
		});
		S("HasAlwaysStripKeyword", [](C& c) {  // 263
			auto* form = c.Arg<RE::TESForm*>(0);
			auto* f = form ? form->As<RE::BGSKeywordForm>() : nullptr;
			c.Return(f && (f->HasKeywordString("SexLabAlwaysStrip") || f->HasKeywordString("AlwaysStrip") || (g_env.sexlab && KeywordPart(form, "AlwaysStrip"))));
		});
		S("ClearCum", [](C& c) {  // 311: SexLab.ClearCum (DOM_Ostim.ClearCum through OCum is not reached)
			if (auto* a = c.Arg<RE::Actor*>(0); a && g_env.framework) {
				Vm::CallMethod(g_env.framework, "SexLabFramework", "ClearCum", {}, std::move(a));
			}
		});
		S("ClearExtra", [](C&) {});  // 319: DoM's body is commented out
		S("PlayOrgasm", [](C& c) { PlayOrgasm(c.Arg<RE::Actor*>(0), true); });
		S("HasOrgasmEffects", [](C& c) { c.Return(g_env.sexlab); });  // 398 (SexLab's Config.OrgasmEffects: assumed on)
		S("UseLipSync", [](C& c) { c.Return(false); });               // 405 (lip sync of the moans is not ported)
		S("GetStat", [](C& c) { c.Return(0.0f); });                   // 369: SexLab's stats are not read
		S("GetSexlabValue", [](C& c) {  // 353 with SexLab's skill 0
			const int x = c.Arg<std::int32_t>(2);
			c.Return(static_cast<std::int32_t>(x < 0 ? 0 : x > 100 ? 100 : x));
		});
		S("UndressActorBeforeSex", [](C& c) {  // 717
			if (auto* m = MindOf(c.Arg<RE::Actor*>(1))) {
				m->UndressBeforeSex(ScriptActor(c, 3), c.Arg<bool>(4));
			}
		});
		S("CheckValidActors", [](C& c) { c.Return(static_cast<std::int32_t>(ActorArg(c, 0).size())); });
		S("ActorsReadyForScene", [](C& c) {
			auto list = ActorArg(c, 1);
			for (auto* a : list) {
				GetReadyForScene(a);
			}
			c.Return(std::move(list));
		});
		S("GetActorsSex", [](C& c) {
			std::vector<std::int32_t> out(8, 0);
			const auto                list = ActorArg(c, 1);
			for (std::size_t i = 0; i < list.size() && i < out.size(); ++i) {
				out[i] = GetActorSex(list[i]);
			}
			c.Return(std::move(out));
		});
		S("GetSceneVictim", [](C& c) { c.Return(GetSceneVictim(ActorArg(c, 1))); });
		S("ActorsFlagsForScene", [](C& c) { ActorsFlagsForScene(ActorArg(c, 1), c.Arg<bool>(3), c.Arg<bool>(4), c.Arg<std::string>(5)); });
		S("ActorsNPCStartScene", [](C& c) {
			for (auto* a : ActorArg(c, 1)) {
				if (!MindOf(a) && !a->IsPlayerRef()) {
					HandleSexStartNPC(a, c.Arg<bool>(3), c.Arg<bool>(4), c.Arg<bool>(5), c.Arg<bool>(6));
				}
			}
		});
		S("ActorsStartScene", [](C& c) {
			ActorsStartScene(ActorArg(c, 1), c.Arg<std::vector<std::string>>(3), c.Arg<bool>(4), c.Arg<bool>(5), c.Arg<bool>(6), c.Arg<bool>(7));
		});
		S("ActorsCheckOrgasm", [](C& c) { ActorsCheckOrgasm(ActorArg(c, 1), c.Arg<bool>(3)); });
		S("ActorsEndScene", [](C& c) { ActorsEndScene(ActorArg(c, 1), c.Arg<std::vector<std::string>>(3), c.Arg<bool>(4)); });
		S("StartNotSexlab", [](C& c) { StartNotSexlab(ActorArg(c, 0), c.Arg<std::string>(2), c.Arg<bool>(3), c.Arg<std::string>(4), false); });
		S("StartSexlabWithArrays", [](C& c) {
			StartScene(ActorArg(c, 0), c.Arg<std::string>(3), c.Arg<bool>(4), c.Arg<std::string>(5), c.Arg<RE::TESObjectREFR*>(6), c.Arg<bool>(7), c.Arg<std::string>(8), false);
		});
		S("StartSexlabWithAnims", [](C& c) {
			StartScene(ActorArg(c, 0), c.Arg<std::string>(3), c.Arg<bool>(4), c.Arg<std::string>(5), c.Arg<RE::TESObjectREFR*>(7), c.Arg<bool>(8), c.Arg<std::string>(9), false);
		});
		S("StartSexlabPP", [](C& c) {
			StartScene(ActorArg(c, 1), c.Arg<std::string>(3), c.Arg<bool>(4), "", c.Arg<RE::TESObjectREFR*>(5), c.Arg<bool>(6), c.Arg<std::string>(7), false);
		});
		S("QuickStart", [](C& c) {  // 1111
			std::vector<RE::Actor*> list;
			for (std::size_t i = 0; i < 6; ++i) {
				if (auto* a = c.Arg<RE::Actor*>(i)) {
					list.push_back(a);
				}
			}
			// DoM bug, fixed: without a DoM actor QuickStart handed the scene to SexLab and then (no return, 1127) started it
			// a second time through StartSexlabWithArrays; here it starts once
			StartScene(list, "", false, "", nullptr, true, c.Arg<std::string>(6), false);
		});
		S("QuickStartThreesome", [](C& c) {  // 1146
			std::vector<RE::Actor*> list;
			for (std::size_t i = 0; i < 5; ++i) {
				if (auto* a = c.Arg<RE::Actor*>(i)) {
					list.push_back(a);
				}
			}
			StartScene(list, "", false, "", nullptr, true, c.Arg<std::string>(5), false);
		});
		S("StartSex", [](C& c) {  // 1179 (the animations are not passed through: the tags of the request choose)
			auto list = ActorArg(c, 0);
			if (list.size() == 1 && MindOf(list[0])) {
				logger::info("sex: StartSex with one captive is DoMasturbate - masturbation is not ported");
				return;
			}
			StartScene(list, "", c.Arg<RE::Actor*>(2) != nullptr, "", nullptr, c.Arg<bool>(3), c.Arg<std::string>(4), false);
		});

		// --- DOM_Actor (the slot's alias script: the captive is SelfActor) ----------------------------------------------
		const auto A = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Actor", a_fn, std::move(a_handler)); };
		A("get:canAnimateSexlab", [](C& c) {
			auto* m = Self(c);
			c.Return(m ? m->aa_canAnimateSexlab() : !IsAnimating(c.SelfActor()));
		});
		A("set:canAnimateSexlab", [](C& c) {
			if (auto* m = Self(c)) {
				m->act_canAnimateSexlab = c.Arg<bool>(0);
			}
		});
		A("get:canIdleSexlab", [](C& c) {
			auto* m = Self(c);
			c.Return(!m || m->aa_canIdleSexlab());
		});
		A("set:canIdleSexlab", [](C& c) {
			if (auto* m = Self(c)) {
				m->act_canIdleSexlab = c.Arg<bool>(0);
			}
		});
		// DOM_Actor.canAnimate / CanAnimateActor are ActorMisc.cpp's (they include the scene test below)
		A("Anim_Sexlab", [](C& c) { AnimWith(c.SelfActor(), c.Arg<RE::Actor*>(0), c.Arg<std::string>(1), c.Arg<bool>(2), c.Arg<std::string>(3), false); });
		A("Anim_SexlabWithActor", [](C& c) { AnimWith(c.SelfActor(), ScriptActor(c, 0), c.Arg<std::string>(1), c.Arg<bool>(2), c.Arg<std::string>(3), false); });
		A("Anim_SexlabWithNPC", [](C& c) { AnimWith(c.SelfActor(), c.Arg<RE::Actor*>(0), c.Arg<std::string>(1), c.Arg<bool>(2), c.Arg<std::string>(3), false); });
		A("Anim_SexlabOnNPC", [](C& c) { AnimOnNPC(c.SelfActor(), c.Arg<RE::Actor*>(0), c.Arg<std::string>(1), c.Arg<bool>(2), c.Arg<std::string>(3)); });
		A("Anim_OStim", [](C& c) { AnimWith(c.SelfActor(), c.Arg<RE::Actor*>(0), c.Arg<std::string>(1), c.Arg<bool>(2), c.Arg<std::string>(3), g_env.ostim); });
		A("Anim_OStimWithActor", [](C& c) { AnimWith(c.SelfActor(), ScriptActor(c, 0), c.Arg<std::string>(1), c.Arg<bool>(2), c.Arg<std::string>(3), g_env.ostim); });
		A("Anim_OStimWithNPC", [](C& c) { AnimWith(c.SelfActor(), c.Arg<RE::Actor*>(0), c.Arg<std::string>(1), c.Arg<bool>(2), c.Arg<std::string>(3), g_env.ostim); });
		A("Anim_SexlabWith3AAP", [](C& c) { AnimGroup(c.SelfActor(), { ScriptActor(c, 0) }, nullptr, true, c.Arg<std::string>(1), c.Arg<bool>(2), c.Arg<std::string>(3)); });
		A("Anim_SexlabWith3ANP", [](C& c) {  // A 8168: the slave, an NPC and the player
			auto* slave = c.SelfActor();
			auto* npc = c.Arg<RE::Actor*>(0);
			if (auto* m = MindOf(slave); m && npc) {
				m->aa_OnSexStartNPC(npc, true, c.Arg<bool>(2));
				StartScene({ slave, npc, Player() }, c.Arg<std::string>(1), c.Arg<bool>(2), c.Arg<std::string>(3), nullptr, true, "", false);
			}
		});
		A("Anim_SexlabWith3AAA", [](C& c) {
			AnimGroup(c.SelfActor(), { ScriptActor(c, 0), ScriptActor(c, 1) }, nullptr, false, c.Arg<std::string>(2), c.Arg<bool>(3), c.Arg<std::string>(4));
		});
		A("Anim_SexlabWith3AAN", [](C& c) {
			AnimGroup(c.SelfActor(), { ScriptActor(c, 0) }, c.Arg<RE::Actor*>(1), false, c.Arg<std::string>(2), c.Arg<bool>(3), c.Arg<std::string>(4));
		});
		A("Anim_SexlabWith4AAAP", [](C& c) {
			AnimGroup(c.SelfActor(), { ScriptActor(c, 0), ScriptActor(c, 1) }, nullptr, true, c.Arg<std::string>(2), c.Arg<bool>(3), c.Arg<std::string>(4));
		});
		A("Anim_SexlabWith4AANP", [](C& c) {
			AnimGroup(c.SelfActor(), { ScriptActor(c, 0) }, c.Arg<RE::Actor*>(1), true, c.Arg<std::string>(2), c.Arg<bool>(3), c.Arg<std::string>(4));
		});
		A("Anim_SexlabWith4AAAA", [](C& c) {
			AnimGroup(c.SelfActor(), { ScriptActor(c, 0), ScriptActor(c, 1), ScriptActor(c, 2) }, nullptr, false, c.Arg<std::string>(3), c.Arg<bool>(4), c.Arg<std::string>(5));
		});
		A("Anim_SexlabWith4AAAN", [](C& c) {
			AnimGroup(c.SelfActor(), { ScriptActor(c, 0), ScriptActor(c, 1) }, c.Arg<RE::Actor*>(2), false, c.Arg<std::string>(3), c.Arg<bool>(4), c.Arg<std::string>(5));
		});
		// StartSex* (A 13206-13289): the slave answers (unless aggro), then the scene
		A("StartSexWith", [](C& c) { StartSexWith(c.SelfActor(), c.Arg<RE::Actor*>(0), c.Arg<std::string>(1), c.Arg<bool>(2), c.Arg<std::string>(3), false); });
		A("StartSexWithOstim", [](C& c) { StartSexWith(c.SelfActor(), c.Arg<RE::Actor*>(0), c.Arg<std::string>(1), c.Arg<bool>(2), c.Arg<std::string>(3), true); });
		A("StartSexWithNPC", [](C& c) { StartSexWith(c.SelfActor(), c.Arg<RE::Actor*>(0), c.Arg<std::string>(1), c.Arg<bool>(2), c.Arg<std::string>(3), false); });
		A("StartSexWithActor", [](C& c) { StartSexWith(c.SelfActor(), ScriptActor(c, 0), c.Arg<std::string>(1), c.Arg<bool>(2), c.Arg<std::string>(3), false); });
		A("StartSexOn", [](C& c) {  // A 13230: no question asked
			if (auto* m = Self(c)) {
				m->aa_ChooseAnswer("Yes");
				AnimOnNPC(c.SelfActor(), c.Arg<RE::Actor*>(0), c.Arg<std::string>(1), c.Arg<bool>(2), c.Arg<std::string>(3));
			}
		});
		A("StartSexWith3AAP", [](C& c) { Group(c, { ScriptActor(c, 0) }, nullptr, true, 1); });
		A("StartSexWith4AAAP", [](C& c) { Group(c, { ScriptActor(c, 0), ScriptActor(c, 1) }, nullptr, true, 2); });
		A("StartSexWith3ANP", [](C& c) {
			auto* slave = c.SelfActor();
			auto* npc = c.Arg<RE::Actor*>(0);
			if (auto* m = MindOf(slave); m && npc && Asks(m, c.Arg<bool>(2))) {
				m->aa_OnSexStartNPC(npc, true, c.Arg<bool>(2));
				StartScene({ slave, npc, Player() }, c.Arg<std::string>(1), c.Arg<bool>(2), c.Arg<std::string>(3), nullptr, true, "", false);
			}
		});
		A("StartSexWith4AANP", [](C& c) { Group(c, { ScriptActor(c, 0) }, c.Arg<RE::Actor*>(1), true, 2); });
		A("StartSexWith3AAA", [](C& c) { Group(c, { ScriptActor(c, 0), ScriptActor(c, 1) }, nullptr, false, 2); });
		A("StartSexWith4AAAA", [](C& c) { Group(c, { ScriptActor(c, 0), ScriptActor(c, 1), ScriptActor(c, 2) }, nullptr, false, 3); });
		A("StartSexWith3AAN", [](C& c) { Group(c, { ScriptActor(c, 0) }, c.Arg<RE::Actor*>(1), false, 2); });
		A("StartSexWith4AAAN", [](C& c) { Group(c, { ScriptActor(c, 0), ScriptActor(c, 1) }, c.Arg<RE::Actor*>(2), false, 3); });
		A("StartSexOnActor", [](C& c) { OnActor(c, { ScriptActor(c, 0) }, false, 1); });
		A("StartSexOnActor3AAP", [](C& c) { OnActor(c, { ScriptActor(c, 0) }, true, 1); });
		A("StartSexOnActor4AAAP", [](C& c) { OnActor(c, { ScriptActor(c, 1), ScriptActor(c, 0) }, true, 2); });
		A("StartSexOnActor3AAA", [](C& c) { OnActor(c, { ScriptActor(c, 1), ScriptActor(c, 0) }, false, 2); });
		A("StartSexOnActor4AAAA", [](C& c) { OnActor(c, { ScriptActor(c, 1), ScriptActor(c, 2), ScriptActor(c, 0) }, false, 3); });
		A("Dialogue_StartSexWith", [](C& c) {  // A 13014
			auto* m = Self(c);
			if (!m) {
				return;
			}
			if (!m->WillObey(21, -15, 19)) {  // 21 "no_sex", -15 naivety, 19 sex_training
				m->aa_ChooseAnswer("No");
				return;
			}
			m->aa_ChooseAnswer("Yes");
			const int type = c.Arg<std::int32_t>(0);
			SetActorToJoin(type < 20 ? 0 : 1, c.SelfActor(), type);
			logger::info("sex: {} {:08X} waits for a partner to join (type {})", m->name, m->ref, type);
		});
		A("Dialogue_StartSexJoin", [](C& c) { DialogueStartSexJoin(c.SelfActor()); });
		A("OnSexStart", [](C& c) {
			if (auto* m = Self(c)) {
				auto* partner = MindOf(ScriptActor(c, 0));
				m->aa_OnSexStart(partner, c.Arg<bool>(1), c.Arg<bool>(2));
			}
		});
		A("OnSexStartNPC", [](C& c) {
			if (auto* m = Self(c)) {
				m->aa_OnSexStartNPC(c.Arg<RE::Actor*>(0), c.Arg<bool>(1), c.Arg<bool>(2));
			}
		});
		A("OnSexStartAlone", [](C& c) {
			if (auto* m = Self(c)) {
				m->aa_OnSexStartAlone();
			}
		});
		A("OnSexStartOnNPC", [](C& c) {
			if (auto* m = Self(c)) {
				m->aa_OnSexStartOnNPC(c.Arg<RE::Actor*>(0), c.Arg<bool>(1), c.Arg<bool>(2));
			}
		});
		A("OnSexEnd", [](C& c) {
			if (auto* m = Self(c)) {
				m->aa_OnSexEnd();
			}
		});
		A("SexlabEndScene", [](C& c) {
			if (auto* m = Self(c)) {
				m->aa_SexlabEndScene();
			}
		});
		A("SexlabEndSexPartners", [](C& c) {
			if (auto* m = Self(c)) {
				m->aa_SexlabEndSexPartners();
			}
		});
		A("ClearSexPartners", [](C& c) {
			if (auto* m = Self(c)) {
				m->aa_ClearSexPartners();
			}
		});
		A("AddSexPartner", [](C& c) {
			if (auto* m = Self(c)) {
				m->aa_AddSexPartner(MindOf(ScriptActor(c, 0)));
			}
		});
		A("SetSexPartner", [](C& c) {
			if (auto* m = Self(c)) {
				m->aa_SetSexPartner(MindOf(ScriptActor(c, 0)));
			}
		});
		A("GetSexPartner", [](C& c) {
			auto* m = Self(c);
			auto* p = m ? m->aa_GetSexPartner(c.Arg<std::int32_t>(0)) : nullptr;
			c.ReturnScript(p ? DomActorScript(p->akRef) : nullptr);
		});
		A("GetSexTrainer", [](C& c) {
			auto* m = Self(c);
			auto* p = m ? m->aa_GetSexTrainer() : nullptr;
			c.ReturnScript(p ? DomActorScript(p->akRef) : nullptr);
		});
		A("GetCurrentSexTrainer", [](C& c) {
			auto*      m = Self(c);
			RE::Actor* trainer = m ? m->aa_GetCurrentSexTrainer() : nullptr;
			c.Return(trainer);
		});
		A("GetSexPartnerGender", [](C& c) {
			auto* m = Self(c);
			c.Return(static_cast<std::int32_t>(m ? m->aa_GetSexPartnerGender() : 0));
		});
		A("IsSceneReallyPenetration", [](C& c) {
			auto* m = Self(c);
			c.Return(m && m->aa_IsSceneReallyPenetration());
		});
		A("IsSceneReallyInMouth", [](C& c) {
			auto* m = Self(c);
			c.Return(m && m->aa_IsSceneReallyInMouth());
		});
		A("IsSceneReallySameSex", [](C& c) {
			auto* m = Self(c);
			c.Return(m && m->aa_IsSceneReallySameSex());
		});
		A("UndressBeforeSex", [](C& c) {  // A 16923
			if (auto* m = Self(c)) {
				m->act_canIdleSexlab = true;
				m->UndressBeforeSex(c.Arg<RE::Actor*>(0), c.Arg<bool>(1));
				m->act_canIdleSexlab = false;
			}
		});
		A("Anim_Orgasm", [](C& c) {
			if (auto* m = Self(c)) {
				m->aa_Anim_Orgasm();
			}
		});
		A("SexlabPlayOrgasm", [](C& c) {
			if (auto* m = Self(c)) {
				m->aa_SexlabPlayOrgasm(c.Arg<bool>(0));
			}
		});
		for (const char* name : { "SexlabPlayMoan", "SetDefaultSexlabVoice", "SetSexlabVoice", "GetSexlabVoice" }) {
			Shim::On("DOM_Actor", name, NoSexLabObjects);  // A 23667-23706: SexLab voices are not kept per captive here
		}
		A("SetShouldBeNoOrgasm", [](C& c) { SetNoOrgasm(c.SelfActor()); });
		A("UnsetShouldBeNoOrgasm", [](C& c) { UnsetNoOrgasm(c.SelfActor()); });
		A("OnOrderNoOrgasm", [](C& c) { SetNoOrgasm(c.SelfActor()); });      // A 3133
		A("OnOrderFreeOrgasm", [](C& c) { UnsetNoOrgasm(c.SelfActor()); });  // A 3140
		A("OnOrderUndressBeforeSex", [](C& c) {                               // A 3175
			if (auto* m = Self(c)) {
				m->UndressBeforeSex(c.Arg<RE::TESForm*>(0) ? c.Arg<RE::TESForm*>(0)->As<RE::Actor>() : nullptr, c.Arg<bool>(3));
			}
		});

		// --- DOM_Keys (K 4340-4430, 5397, 6485-6520) ---------------------------------------------------------------------
		const auto K = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Keys", a_fn, std::move(a_handler)); };
		K("DOMDoSex", [](C& c) {
			auto* target = c.Arg<RE::Actor*>(0);
			if (MindOf(target)) {
				StartSexWith(target, Player(), c.Arg<std::string>(1), c.Arg<bool>(2), "", false);
			} else {
				NpcSex(target, c.Arg<std::string>(1), c.Arg<bool>(2), false);
			}
		});
		K("DOMDoSexOstim", [](C& c) {
			auto* target = c.Arg<RE::Actor*>(0);
			if (MindOf(target)) {
				StartSexWith(target, Player(), c.Arg<std::string>(1), c.Arg<bool>(2), "", true);
			} else {
				NpcSex(target, c.Arg<std::string>(1), c.Arg<bool>(2), g_env.ostim);
			}
		});
		K("DOMDoSexWith", [](C& c) {  // K 5397 -> I 3226 Interact_Sex (Deviation: as StartSexWith of the captive)
			StartSexWith(ScriptActor(c, 0), c.Arg<RE::Actor*>(1), c.Arg<std::string>(2), c.Arg<bool>(3), "", false);
		});
		K("DOMDoAllowOrgasm", [](C& c) {  // K 6485
			if (auto* m = MindOf(c.Arg<RE::Actor*>(0))) {
				m->SetAllowOrgasm();
			}
		});
		K("DOMDoSetOrgasmStatus", [](C& c) {  // K 6500
			auto* target = c.Arg<RE::Actor*>(0);
			if (!MindOf(target)) {
				return;
			}
			if (!Registry::In(target, "DOMShouldBeNoOrgasm")) {
				SetNoOrgasm(target);
			} else {
				UnsetNoOrgasm(target);
			}
		});

		// --- DOM_Core: the actors to join a scene (C 10300-10380) ---------------------------------------------------------
		const auto Co = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Core", a_fn, std::move(a_handler)); };
		Co("SetActor1ToJoinSexlab", [](C& c) { SetActorToJoin(0, ScriptActor(c, 0), c.Arg<std::int32_t>(1)); });
		Co("SetActor2ToJoinSexlab", [](C& c) { SetActorToJoin(1, ScriptActor(c, 0), c.Arg<std::int32_t>(1)); });
		Co("SetActor3ToJoinSexlab", [](C& c) { SetActorToJoin(2, ScriptActor(c, 0), c.Arg<std::int32_t>(1)); });
		Co("GetActor1ToJoinSexlab", [](C& c) { c.ReturnScript(DomActorScript(ActorById(g_join[0]))); });
		Co("GetActor2ToJoinSexlab", [](C& c) { c.ReturnScript(DomActorScript(ActorById(g_join[1]))); });
		Co("GetActor3ToJoinSexlab", [](C& c) { c.ReturnScript(DomActorScript(ActorById(g_join[2]))); });
		Co("ResetDOMActor1ToJoinSexlab", [](C& c) { ResetActorToJoin(0, ScriptActor(c, 0)); });
		Co("ResetDOMActor2ToJoinSexlab", [](C& c) { ResetActorToJoin(1, ScriptActor(c, 0)); });
		Co("ResetDOMActor3ToJoinSexlab", [](C& c) { ResetActorToJoin(2, ScriptActor(c, 0)); });

		// --- DOM_API (other mods) -----------------------------------------------------------------------------------------
		const auto Api = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_API", a_fn, std::move(a_handler)); };
		Api("BlockOrgasm", [](C& c) {
			if (auto* m = MindOf(c.Arg<RE::Actor*>(0))) {
				m->BlockOrgasm();
			} else {
				logger::info("sex: DOM_API.BlockOrgasm on an actor that is not a captive");
			}
		});
		Api("BlockPlayerOrgasm", [](C& c) {
			if (auto* m = MindOf(c.Arg<RE::Actor*>(0))) {
				m->BlockPlayerOrgasm();
			}
		});
		Api("TryOrgasm", [](C& c) {
			auto* m = MindOf(c.Arg<RE::Actor*>(0));
			c.Return(m && m->IsOrgasmingAfterArousal(c.Arg<float>(1)));
		});
		Api("InjectArousal", [](C& c) {  // Deviation: DoM's InjectArousal is an empty TODO (always false); here it raises the arousal
			auto* m = MindOf(c.Arg<RE::Actor*>(0));
			if (m) {
				m->IncreaseArousal(c.Arg<float>(1), m->MOD_SocialBoldness());
			}
			c.Return(m != nullptr);
		});

		// --- DOM_Mind: the scene events DoM registered per captive are this module's native sink --------------------------
		for (const char* name : { "handleSexEvent", "handleSexOrgasmEvent", "handleSeparateOrgasmEvent", "handleSexEndEvent" }) {
			Shim::Quiet("DOM_Mind", name);
		}
		Shim::On("DOM_Mind", "handleOnSexStart", [](C& c) {  // 10150 with the controller None (DoM's own fallback)
			if (auto* m = MindOf(c.SelfActor())) {
				m->handleOnSexStartImpl(nullptr, m->is_slave(), true, false, {});
			}
		});

		OStim::Define();
	}

	// for the leftovers port (RestInteractor.cpp): DOM_Interactor.Interact_Sex between two actors without a mind
	// (I 3226: DOMSexlab.StartSexlabWithArrays with no DOM_Actor)
	void StartPlain(RE::Actor* a_first, RE::Actor* a_second, const std::string& a_type, bool a_aggressive)
	{
		StartScene({ a_first, a_second }, a_type, a_aggressive, "", nullptr, true, "", false);
	}

	float ArousalValue(RE::Actor* a_actor)  // DOM_Sexlab.GetArousalValue (499)
	{
		const auto rank = a_actor && g_env.arousal ? Forms::FactionRank(a_actor, g_env.arousal) : std::nullopt;
		return rank ? static_cast<float>(*rank) : 0.0f;
	}

	// for the final port (ActorTraining.cpp): DOM_Actor.Anim_SexlabWith3AAA / 4AAAA (A 8150-8328) of a trainer's orgy
	void AnimWithCaptives(RE::Actor* a_slave, std::vector<RE::Actor*> a_partners, const std::string& a_tag, bool a_punishment)
	{
		AnimGroup(a_slave, std::move(a_partners), nullptr, false, a_tag, a_punishment, "");
	}
}

// DOM_Core.GetActor1..3ToJoinSexlab for CoreFamily.cpp (DOM_Core.DoActorToJoinSexlab, C 10397)
namespace CoD::Sex
{
	RE::Actor* JoinActor(int a_slot) { return a_slot >= 0 && a_slot < 3 ? ActorById(g_join[static_cast<std::size_t>(a_slot)]) : nullptr; }
}
