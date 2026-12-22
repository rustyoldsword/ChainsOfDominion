#include "Captivity.h"

#include "ActorAlias.h"
#include "Animations.h"
#include "Api.h"
#include "Clothes.h"
#include "CoreLib.h"
#include "Devices.h"
#include "Diary.h"
#include "Forms.h"
#include "Input.h"
#include "Items.h"
#include "Knockout.h"
#include "legacy/AcheronBridge.h"
#include "Mind.h"
#include "Personality.h"
#include "QuestLines.h"
#include "Rest.h"
#include "Settings.h"
#include "WaitArea.h"
#include "Shim.h"
#include "Util.h"
#include "Vm.h"

#include <nlohmann/json.hpp>

// Source of every step: docs\analysis\capture-behaviour-contract.md (Diary of Mine 8.5.6f), section numbers in the
// comments. What is NOT here yet is listed at the end of that document's counterpart, docs\STATUS-RU.md.
namespace CoD::Captivity
{
	namespace
	{
		using Behaviour = Registry::Behaviour;

		constexpr const char* kManager = "dom_slavemanager";
		constexpr const char* kTiedPose = "DOMZapWriPose06";  // DOMTiedUpKneeling, the script's own default (4.2)
		// a sequence (FNIS "s"): the start event falls and the loop after it holds by itself, so it is sent once - sent
		// again she would stand up and fall all over again
		constexpr const char* kCollapsePose = "BaboFaintFStart";

		std::unordered_set<RE::FormID> g_loaded;  // captives whose 3D was loaded at the last tick
		Extension                      g_ext;     // ActorAlias: the DoM states this file does not own

		// held in place in a pose: the engine keeps neither the restraint nor the pose across a 3D reload
		bool Held(Behaviour a_behaviour)
		{
			return a_behaviour == Behaviour::Tied || a_behaviour == Behaviour::Chained || a_behaviour == Behaviour::Restrained || a_behaviour == Behaviour::Fleeing;
		}

		// Diary of Mine's own pose lists (StorageUtilData\Diary Of Mine\Animations.json, animationsList.<key>.animations1),
		// read once. DOM_Animator.Get<Kind>AnimationByIndex: an index outside the list is entry 0, no list is
		// "IdleHandsBehindBack".
		std::string PoseAt(std::string_view a_key, int a_index)
		{
			static std::unordered_map<std::string, std::vector<std::string>> lists;
			static bool                                                      loaded = false;
			if (!loaded) {
				loaded = true;
				std::ifstream in(std::filesystem::current_path() / L"Data" / L"SKSE" / L"Plugins" / L"StorageUtilData" / L"Diary Of Mine" / L"Animations.json");
				try {
					const auto doc = nlohmann::json::parse(in);
					for (const auto& [key, entry] : doc.value("animationsList", nlohmann::json::object()).items()) {
						auto& list = lists[Lower(key)];
						for (const auto& name : entry.value("animations1", nlohmann::json::array())) {
							if (name.is_string()) {
								list.push_back(name.get<std::string>());
							}
						}
					}
				} catch (const std::exception&) {
				}
				logger::info("captivity: {} pose list(s) read from Diary of Mine's Animations.json", lists.size());
			}
			const auto it = lists.find(Lower(a_key));
			if (it == lists.end() || it->second.empty()) {
				return "IdleHandsBehindBack";
			}
			return it->second[a_index >= 0 && static_cast<std::size_t>(a_index) < it->second.size() ? static_cast<std::size_t>(a_index) : 0];
		}

		// --- Papyrus natives of Actor / ObjectReference that have no clean C++ entry: queued on the VM ------------
		template <class... Args>
		void Pap(RE::Actor* a_actor, const char* a_function, Args... a_args)
		{
			if (a_actor) {
				Vm::CallNative(a_actor, a_function, Vm::Callback{}, std::move(a_args)...);
			}
		}

		std::function<bool(RE::Actor*, std::string_view)> g_animationVeto;  // false = do not play (set by Amputee)

		// Debug.SendAnimationEvent through the one send (R7, 19.12): this copy skipped the Acheron check, though the pose
		// re-sent every 3 s goes through it, and never put the weapon away
		void Anim(RE::Actor* a_actor, std::string_view a_event) { Animations::Send(a_actor, a_event); }

		void Calm(RE::Actor* a_actor)  // DOM_Util.CalmActorFast
		{
			Forms::StopCombatAlarm(a_actor);
			if (a_actor->IsInCombat()) {
				a_actor->StopCombat();
			}
			const auto* state = a_actor->AsActorState();
			if (state && state->IsWeaponDrawn()) {
				a_actor->DrawWeaponMagicHands(false);
			}
		}

		void CanMove(RE::Actor* a_actor, bool a_can)  // 3.3
		{
			// Papyrus SetRestrained is the life state "restrained", SetDontMove the movement-blocked flag: both are
			// written directly, in this frame. An unconscious, bleeding-out or dead actor keeps its life state.
			const auto* state = a_actor->AsActorState();
			const auto  life = state ? state->GetLifeState() : RE::ACTOR_LIFE_STATE::kDead;
			if (a_can) {
				if (life == RE::ACTOR_LIFE_STATE::kRestrained) {
					a_actor->SetLifeState(RE::ACTOR_LIFE_STATE::kAlive);
				}
				a_actor->GetActorRuntimeData().boolFlags.reset(RE::Actor::BOOL_FLAGS::kMovementBlocked);
				// A 211 SetVehicle(None): she leaves the pose marker she rode (the port kept her bound to it, 16.12)
				RE::TESObjectREFR* noVehicle = nullptr;
				Vm::CallNative(a_actor, "SetVehicle", Vm::Callback{}, std::move(noVehicle));
			} else {
				if (life == RE::ACTOR_LIFE_STATE::kAlive) {
					a_actor->SetLifeState(RE::ACTOR_LIFE_STATE::kRestrained);
				}
				a_actor->GetActorRuntimeData().boolFlags.set(RE::Actor::BOOL_FLAGS::kMovementBlocked);
			}
		}

		void CanIdle(RE::Actor* a_actor, bool a_can)
		{
			if (a_can) {
				Registry::Remove(a_actor, "DOMIdleNotAllowed");
			} else {
				Registry::SetRank(a_actor, "DOMIdleNotAllowed", 1);
			}
		}

		void Restrained(RE::Actor* a_actor, bool a_is)
		{
			if (a_is) {
				Registry::SetRank(a_actor, "DOMHasRestrains", 1);
			} else {
				Registry::Remove(a_actor, "DOMHasRestrains");
			}
		}

		// --- slots: slave001..128 and their slave_target aliases, in DOM_SlaveManager's own order (1.2) -----------
		RE::BGSRefAlias* Alias(RE::TESQuest* a_quest, std::int32_t a_id)
		{
			if (!a_quest || a_id < 0) {
				return nullptr;
			}
			for (auto* alias : a_quest->aliases) {
				if (alias && static_cast<std::int32_t>(alias->aliasID) == a_id) {
					return skyrim_cast<RE::BGSRefAlias*>(alias);
				}
			}
			return nullptr;
		}

		RE::VMHandle AliasHandle(RE::BGSRefAlias* a_alias)
		{
			auto* vm = Vm::Get();
			auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
			return policy && a_alias ? policy->GetHandleForObject(RE::BGSRefAlias::VMTYPEID, a_alias) : RE::VMHandle{};
		}

		RE::BSTSmartPointer<RE::BSScript::Object> Script(RE::BGSRefAlias* a_alias, const char* a_class)
		{
			RE::BSTSmartPointer<RE::BSScript::Object> object;
			auto*                                     vm = Vm::Get();
			if (vm && a_alias) {
				vm->FindBoundObject(AliasHandle(a_alias), a_class, object);
			}
			return object;
		}

		// what content scripts read straight from the alias scripts: DOM_Actor.akRef / .mind, DOM_Mind.akRef / .actor_alias
		void BindScripts(RE::BGSRefAlias* a_alias, RE::Actor* a_actor)
		{
			auto* vm = Vm::Get();
			auto  actorScript = Script(a_alias, "DOM_Actor");
			auto  mindScript = Script(a_alias, "DOM_Mind");
			if (!vm || !actorScript) {
				logger::warn("captivity: the slot's DOM_Actor script object was not found - dialogue fragments will not find the captive");
				return;
			}
			RE::BSScript::Variable ref;
			ref.Pack(a_actor);
			vm->SetPropertyValue(actorScript, "akRef", ref);
			if (mindScript) {
				vm->SetPropertyValue(mindScript, "akRef", ref);
				RE::BSScript::Variable mind, owner;
				mind.SetObject(mindScript);
				owner.SetObject(actorScript);
				vm->SetPropertyValue(actorScript, "mind", mind);
				vm->SetPropertyValue(mindScript, "actor_alias", owner);
			}
		}

		struct Slot
		{
			RE::TESQuest* quest{ nullptr };
			std::int32_t  alias{ -1 }, target{ -1 };
		};

		std::optional<Slot> FreeSlot()
		{
			auto*      quest = Forms::Home(kManager);
			const auto slaves = Forms::PropAliasIDs(kManager, "actorAliases");
			const auto targets = Forms::PropAliasIDs(kManager, "targetAliases");
			if (!quest || slaves.empty()) {
				logger::error("captivity: the slave slots of Diary of Mine were not found (quest {}, {} slots)", quest != nullptr, slaves.size());
				return std::nullopt;
			}
			for (std::size_t i = 0; i < slaves.size(); ++i) {
				auto* alias = Alias(quest, slaves[i]);
				if (alias && !alias->GetReference()) {
					return Slot{ quest, slaves[i], i < targets.size() ? targets[i] : -1 };
				}
			}
			return std::nullopt;
		}

		RE::BGSRefAlias* SlotOf(const Registry::Person& a_person)
		{
			return Alias(RE::TESForm::LookupByID<RE::TESQuest>(a_person.aliasQuest), a_person.aliasID);
		}

		// --- small pieces of the capture -------------------------------------------------------------------------
		std::vector<RE::FormID> HomeQuests(RE::Actor* a_actor)
		{
			std::vector<RE::FormID> out;
			auto*                   extra = a_actor->extraList.GetByType<RE::ExtraAliasInstanceArray>();
			if (!extra) {
				return out;
			}
			RE::BSReadLockGuard guard(extra->lock);
			for (const auto* data : extra->aliases) {
				auto* quest = data ? data->quest : nullptr;
				auto* file = quest ? quest->GetFile(0) : nullptr;
				if (quest && !(file && std::string_view(file->fileName) == kContent) && std::ranges::find(out, quest->GetFormID()) == out.end()) {
					out.push_back(quest->GetFormID());
				}
			}
			return out;
		}

		// A scene of a quest that held the captive before (a dungeon's patrol or chat scene) keeps it dialogue-locked
		// (proved 25.11, Embershard bridge bandit): the scene is stopped.
		void LeaveHomeScene(RE::Actor* a_actor, const std::vector<RE::FormID>& a_quests)
		{
			auto* scene = a_quests.empty() ? nullptr : a_actor->GetCurrentScene();
			auto* quest = scene ? scene->parentQuest : nullptr;
			if (quest && std::ranges::find(a_quests, quest->GetFormID()) != a_quests.end()) {
				Vm::CallNative(scene, "Stop", Vm::Callback{});
				logger::info("captivity: {} {:08X} taken out of scene {:08X} of quest '{}'", a_actor->GetDisplayFullName(), a_actor->GetFormID(), scene->GetFormID(),
					quest->GetName());
			}
		}

		int Reaction(RE::TESFaction* a_faction, const RE::TESForm* a_other)
		{
			for (const auto* reaction : a_faction->reactions) {
				if (reaction && reaction->form == a_other) {
					return static_cast<int>(reaction->fightReaction);
				}
			}
			return 0;
		}

		// DOM_Core.CleanFactions (2.4): out of WEPlayerEnemy and of every faction hostile to the player or to Whiterun's
		// guards, so a captured bandit is no longer a bandit
		int CleanEnemyFactions(RE::Actor* a_actor)
		{
			auto* player = Forms::Get<RE::TESFaction>("PlayerFaction");
			auto* whiterun = Forms::Get<RE::TESFaction>("CrimeFactionWhiterun");
			std::vector<RE::TESFaction*> factions;
			a_actor->VisitFactions([&](RE::TESFaction* a_faction, std::int8_t a_rank) {
				if (a_faction && a_rank >= 0) {
					factions.push_back(a_faction);
				}
				return false;
			});
			int removed = 0;
			if (auto* enemy = Forms::Get<RE::TESFaction>("WEPlayerEnemy"); enemy && Forms::InFaction(a_actor, enemy)) {
				Forms::RemoveFaction(a_actor, enemy);
				++removed;
			}
			for (auto* faction : factions) {
				if ((player && Reaction(faction, player) == 1) || (whiterun && Reaction(faction, whiterun) == 1)) {
					Forms::RemoveFaction(a_actor, faction);
					++removed;
				}
			}
			// C 9754 DOMGenerator.RemoveExtraFactions(akRef, cleanExtraFaction) (G 6914), the last step of CleanFactions:
			// the port left it out, so a captured bandit stayed in BanditFaction and the Imperial soldiers kept attacking
			// her as a slave (18.12)
			std::vector<const char*> extra{ "IsGuardFaction", "GuardDialogueFaction" };
			if (Settings::Bool("CleanExtraFaction")) {
				extra.insert(extra.end(), { "BanditFaction", "ForswornFaction", "HagravenFaction", "NecromancerFaction", "WarlockFaction", "VampireFaction" });
			}
			for (const char* name : extra) {
				if (auto* faction = Forms::PropAs<RE::TESFaction>("DOM_Generator", name); faction && Forms::InFaction(a_actor, faction)) {
					Forms::RemoveFaction(a_actor, faction);
					++removed;
				}
			}
			return removed;
		}

		void RemoveVanilla(RE::Actor* a_actor, const char* a_editorID)
		{
			if (auto* faction = Forms::Get<RE::TESFaction>(a_editorID)) {
				Forms::RemoveFaction(a_actor, faction);
			}
		}

		void AddVanilla(RE::Actor* a_actor, const char* a_editorID)
		{
			if (auto* faction = Forms::Get<RE::TESFaction>(a_editorID); faction && !Forms::InFaction(a_actor, faction)) {
				Forms::SetFaction(a_actor, faction, 0);
			}
		}

		const char* PoseFor(Capture::How a_how)
		{
			switch (a_how) {
			case Capture::How::Unconscious:
				// DoM's pick, the last stage of DOMCaptureFloor, DOMBaboFaintF_S, is a one-shot (FNIS "-a", 5.7 s: she sits up
				// from the floor). It is no pose to hold: at its end the graph went back to the standing idle, and the
				// re-send below laid her down again - up and down while she waited for her first words (owner, 18.12).
				// The faint's own loop (FNIS cyclic, 8 s, pelvis 13 / head 36 throughout) keeps her down for good.
				return "DOMBaboFaintF_Loop";
			// Capture::How::Asleep: the sleeper is woken and stands before it is enslaved (owner's rule 28.11), so it
			// cowers like any other new captive instead of DoM's DOMZapBedTied (DOMCaptureSleeping)
			case Capture::How::FromBehind:
			case Capture::How::Asleep:
				// choked from behind standing (Babo's choke hug, Capture.cpp), she collapses: the old pose was the victim's
				// half of DoM's choke on the floor, played with no fall to it, and in the game she stayed on her feet
				// (owner, 05.12). Babo's faint (Baka Motion Data Pack): standing to slumped on the floor in 1.6 s, then
				// its own loop holds her there
				return kCollapsePose;
			default:
				return "DOMBabo_ChokeRape03_A1_S2";  // DOMCaptureStandingFront / Back
			}
		}

		bool Worn(RE::Actor* a_actor, RE::TESBoundObject* a_object)
		{
			if (!a_actor || !a_object) {
				return false;
			}
			const auto inventory = a_actor->GetInventory([a_object](RE::TESBoundObject& a_item) { return &a_item == a_object; });
			const auto it = inventory.find(a_object);
			return it != inventory.end() && it->second.second && it->second.second->IsWorn();
		}

		void Wear(RE::Actor* a_actor, RE::TESBoundObject* a_object)
		{
			if (!a_actor || !a_object || Worn(a_actor, a_object)) {
				return;
			}
			const auto counts = a_actor->GetInventoryCounts([a_object](RE::TESBoundObject& a_item) { return &a_item == a_object; });
			const auto it = counts.find(a_object);
			if (it == counts.end() || it->second < 1) {
				a_actor->AddObjectToContainer(a_object, nullptr, 1, nullptr);
			}
			if (auto* manager = RE::ActorEquipManager::GetSingleton()) {
				manager->EquipObject(a_actor, a_object, nullptr, 1, nullptr, false, true, false);
			}
		}

		// DOM_Actor.RemoveGag / RemoveCuffs / RemoveBlindfold (A 5502 / 5725 / 5545): unequipped AND taken out of the
		// slave's inventory - every copy - so no later equip pass can find the restraint and put it back on. Given to
		// a_to (DoM: the cuffs to the player who unties) or deleted.
		void TakeOff(RE::Actor* a_actor, RE::TESBoundObject* a_object, RE::TESObjectREFR* a_to = nullptr)
		{
			if (!a_actor || !a_object) {
				return;
			}
			// Deviation (R6): DoM unequipped, then removed; never both in one frame here - every copy leaves, so RemoveItem
			// alone, which takes the worn one off itself (Gear::TakeAway)
			if (const auto n = Gear::Count(a_actor, a_object); n > 0) {
				Gear::TakeAway(a_actor, a_object, n, a_to ? Gear::Away::kStore : Gear::Away::kDelete, a_to, false, true);
			}
		}

		RE::TESObjectREFR* PlayerOrNone(RE::Actor* a_abuser)  // RemoveCuffs: "if akAbuser != PlayerRef: akAbuser = None"
		{
			return a_abuser && a_abuser->IsPlayerRef() ? a_abuser : nullptr;
		}

		RE::TESObjectARMO* Cuffs() { return Forms::Get<RE::TESObjectARMO>("DOMCuffsRope"); }

		RE::TESObjectARMO* Gag()  // DOM_ZAZ.GetGagCloth: ZaZ's cloth gag, else the vanilla one
		{
			auto* data = RE::TESDataHandler::GetSingleton();
			auto* gag = data ? data->LookupForm<RE::TESObjectARMO>(0x002004, "ZaZAnimationPack.esm"sv) : nullptr;
			return gag ? gag : RE::TESForm::LookupByID<RE::TESObjectARMO>(0x000F9670);
		}

		// DOM_Core.SetMoodFaction (9803): one mood = one or two mood factions with a rank. The other mood factions are
		// cleared first, as DOM_Mind.CheckMoodFactions leaves only the current mood standing.
		void SetMood(RE::Actor* a_actor, std::string_view a_mood)
		{
			static constexpr const char* all[] = { "DOMMoodJustCaptured", "DOMMoodAngry", "DOMMoodAfraid", "DOMMoodAshamed", "DOMMoodSad", "DOMMoodShock",
				"DOMMoodBroken", "DOMMoodLoyal", "DOMMoodInlove", "DOMMoodHappy", "DOMMoodNeutral" };
			struct Entry
			{
				std::string_view mood;
				const char*      faction;
				int              rank;
				const char*      second{ nullptr };
				int              secondRank{ 0 };
			};
			static constexpr Entry table[] = {
				{ "just_captured", "DOMMoodJustCaptured", 1 }, { "angry", "DOMMoodAngry", 1 }, { "defiant", "DOMMoodAngry", 2 },
				{ "jealous", "DOMMoodAngry", 3, "DOMMoodInlove", 3 }, { "afraid", "DOMMoodAfraid", 1 }, { "terrified", "DOMMoodAfraid", 2 },
				{ "scared", "DOMMoodAfraid", 3 }, { "ashamed", "DOMMoodAshamed", 1 }, { "proud", "DOMMoodAshamed", 2 },
				{ "insecure", "DOMMoodAshamed", 3, "DOMMoodInlove", 4 }, { "sad", "DOMMoodSad", 1 }, { "depressed", "DOMMoodSad", 2, "DOMMoodInlove", 2 },
				{ "shock", "DOMMoodShock", 1 }, { "broken", "DOMMoodBroken", 1 }, { "loyal", "DOMMoodLoyal", 1 }, { "inlove", "DOMMoodInlove", 1 },
				{ "fine", "DOMMoodHappy", 1 }, { "happy", "DOMMoodHappy", 2 }, { "charmed", "DOMMoodHappy", 3, "DOMMoodInlove", 0 },
			};
			for (const char* faction : all) {
				Registry::Remove(a_actor, faction);
			}
			for (const auto& entry : table) {
				if (entry.mood == a_mood) {
					Registry::SetRank(a_actor, entry.faction, entry.rank);
					if (entry.second) {
						Registry::SetRank(a_actor, entry.second, entry.secondRank);
					}
					return;
				}
			}
			Registry::SetRank(a_actor, "DOMMoodNeutral", 1);  // the original's fallback
		}

		RE::TESBoundObject* Blindfold()  // DOM_ZAZ.GetBlindfold0: ZaZ's eye mask, else the Moth Priest blindfold
		{
			auto* data = RE::TESDataHandler::GetSingleton();
			auto* zaz = data ? data->LookupForm<RE::TESObjectARMO>(0x005010, "ZaZAnimationPack.esm"sv) : nullptr;
			return zaz ? zaz : (data ? data->LookupForm<RE::TESObjectARMO>(0x0047DA, "Dawnguard.esm"sv) : nullptr);
		}

		void EndBehaviour(RE::Actor* a_actor, Behaviour a_old)  // each state removes exactly what it set (3.4)
		{
			switch (a_old) {
			case Behaviour::None:
				// a new captive (no behaviour yet) may carry the follow rank of a free NPC the player had following
				// (C 6334 NPCStartFollowMe); RestartBehaviour drops every DOMAction rank (A 12047), the follow one too
				Registry::Remove(a_actor, "DOMActionFollowing");
				[[fallthrough]];
			case Behaviour::Wait:
			case Behaviour::Sandbox:
				Registry::Remove(a_actor, "DOMActionWaiting");
				break;
			case Behaviour::Follow:
				Registry::Remove(a_actor, "DOMActionFollowing");
				break;
			case Behaviour::Fleeing:
				Registry::Remove(a_actor, "DOMActionFleeing");
				Restrained(a_actor, false);
				break;
			case Behaviour::Tied:
			case Behaviour::Chained:
			case Behaviour::Restrained:
				Registry::Remove(a_actor, "DOMActionTied");
				Restrained(a_actor, false);
				break;
			default:
				break;
			}
		}

		void Hold(RE::Actor* a_actor, const std::string& a_pose)
		{
			Calm(a_actor);
			CanMove(a_actor, false);
			Anim(a_actor, a_pose);
		}
	}

	std::int32_t Bind(RE::Actor* a_actor)
	{
		if (!a_actor) {
			return 0;
		}
		auto& person = Registry::Ensure(a_actor);
		auto* av = a_actor->AsActorValueOwner();
		if (av && !person.Is(Registry::kOriginals)) {
			// taken BEFORE they are zeroed: DoM read them after its own LockActor and gave every freed slave 0 (7.1)
			person.aggression = av->GetActorValue(RE::ActorValue::kAggression);
			person.confidence = av->GetActorValue(RE::ActorValue::kConfidence);
			person.assistance = av->GetActorValue(RE::ActorValue::kAssistance);
			person.morality = av->GetActorValue(RE::ActorValue::kMorality);
			person.flags |= Registry::kOriginals;
		}
		// knocked out by Knockout Extensions or defeated by Acheron: handed back the way its own mod does it first
		const auto woken = Knockout::Wake(a_actor);
		Calm(a_actor);
		if (av) {  // DOM_SlaveManager.LockActor (2.3)
			av->SetActorValue(RE::ActorValue::kAggression, 0.0f);
			av->SetActorValue(RE::ActorValue::kConfidence, 0.0f);
			av->SetActorValue(RE::ActorValue::kAssistance, 0.0f);
			av->SetActorValue(RE::ActorValue::kMorality, 0.0f);
		}
		Registry::SetRank(a_actor, "DOMBeingCaptured", 1);
		// SM 274; remembered when it was ours, so that an NPC Enslave does not take gets out of it again
		if (auto* ally = Forms::Get<RE::TESFaction>("DunPlayerAllyFaction"); ally && !Forms::InFaction(a_actor, ally)) {
			Forms::SetFaction(a_actor, ally, 0);
			person.flags |= Registry::kAllyByBind;
		}
		CanMove(a_actor, false);
		return woken;
	}

	bool Enslave(RE::Actor* a_actor, Capture::How a_how)
	{
		auto* player = RE::PlayerCharacter::GetSingleton();
		if (!a_actor || !player || a_actor->IsChild()) {
			return false;
		}
		// SM 412-416 AddActor: one already in a slave alias is not added again. A capture that ends later than another one
		// on the same NPC (the abduction spell or a bleed-out effect during the capture scene) gave her a second slot.
		// Nothing of a second Bind is undone: everything it set she has as a captive already.
		if (Registry::IsCaptive(a_actor)) {
			logger::info("captivity: {} {:08X} is already a captive - not taken twice", a_actor->GetDisplayFullName(), a_actor->GetFormID());
			return false;
		}
		const auto slot = FreeSlot();
		auto&      person = Registry::Ensure(a_actor);
		if (!slot) {
			// nothing of Bind may stay on an NPC that is not taken after all.
			// DoM bug, fixed: AddActor refused her (SM 420) after LockActor (SM 274) and MakeActorPlayerFriend (SM 283) had
			// put her into DunPlayerAllyFaction, and nothing took her out (K 10747 only drops DOMBeingCaptured): a bandit
			// the player failed to take stayed a player ally for good. Out again, unless she was an ally before.
			Notify("You have reached your maximum number of slaves");
			Registry::Remove(a_actor, "DOMBeingCaptured");
			if (person.Is(Registry::kAllyByBind)) {
				RemoveVanilla(a_actor, "DunPlayerAllyFaction");
				person.flags &= ~static_cast<std::uint32_t>(Registry::kAllyByBind);
			}
			if (auto* av = a_actor->AsActorValueOwner(); av && person.Is(Registry::kOriginals)) {
				av->SetActorValue(RE::ActorValue::kAggression, person.aggression);
				av->SetActorValue(RE::ActorValue::kConfidence, person.confidence);
				av->SetActorValue(RE::ActorValue::kAssistance, person.assistance);
				av->SetActorValue(RE::ActorValue::kMorality, person.morality);
			}
			CanMove(a_actor, true);
			logger::warn("captivity: {} {:08X} not taken - all {} slave slots are in use", a_actor->GetDisplayFullName(), a_actor->GetFormID(),
				Forms::PropAliasIDs(kManager, "actorAliases").size());
			return false;
		}

		// identity (CAPTIVITY-SYSTEM 2.2): the same NPC stays. Its own base (a spawn's temporary base, or a unique NPC)
		// loses the Respawn flag so a cell reset cannot re-roll it; a base shared with other NPCs is never written to.
		auto*      base = a_actor->GetActorBase();
		const bool own = base && (base->IsDynamicForm() || base->IsUnique());
		person.flags |= Registry::kKept;
		if (own) {
			if (base->Respawns()) {
				base->SetActorBaseFlag(RE::ACTOR_BASE_DATA::Flag::kRespawn, false, true);
				person.flags |= Registry::kRespawnCleared;
			}
		} else {
			person.flags |= Registry::kSharedBase;
		}
		person.homeQuests = HomeQuests(a_actor);
		LeaveHomeScene(a_actor, person.homeQuests);
		// out of every other mod's quest roles: the slave is only ours now (owner's rule 28.11; QuestLines.h)
		person.roles.clear();
		for (const auto& role : QuestLines::Leave(a_actor)) {
			person.roles.emplace_back(role.quest, role.alias);
		}

		// the personality (traits, origin, virginity) is read or generated BEFORE the vanilla job / enemy factions are
		// removed below: DOM_Core.CloneOrNot reads the five origin indices first, and the generator reads them too
		Personality::Ensure(a_actor);

		// crime faction and friendship (2.3 C4-C5, 2.4): SM 345-346, CloneOrNot's cleanCrimeFaction (C 8897-8903), SM 376-381
		// and DOM_Actor.SetCrimeFaction (A 9398-9412, from AddActor A 671) folded into one step on the kept NPC.
		// person.crimeFaction is DoM's origCrimeFaction; 0 stands for the DOMPlayerEnemyFaction placeholder (A 9404), for
		// which GetCrimeFaction gives None (A 9432) and no alarm is raised (A 9585).
		{
			auto* crime = a_actor->GetCrimeFaction();
			if (crime && crime == Forms::Get<RE::TESFaction>("DOMPlayerEnemyFaction")) {  // A 9403
				crime = nullptr;
			}
			person.crimeFaction = 0;
			if (crime) {
				RE::TESFaction* none = nullptr;
				Pap(a_actor, "SetCrimeFaction", std::move(none));  // SM 346 / A 9411
				// out of the faction either way: option on C 8901, option off A 9408.
				// DoM bug, fixed: with the option on, SM 346 had already set the crime faction to None before CloneOrNot
				// read it (C 8898), so C 8901 never ran and the slave stayed a member of her old crime faction.
				Forms::RemoveFaction(a_actor, crime);
			}
			if (crime && !Settings::Bool("CleanCrimeFaction")) {
				person.crimeFaction = crime->GetFormID();                   // A 9402
				Registry::SetRank(a_actor, "DOMNoCleanCrimeFaction", 1);  // A 9407 (SM 379 / 380)
			} else {
				// no crime faction (A 9404-9405), or "clean crime faction" on: forgotten (C 8899-8903 -> A 9404)
				Registry::Remove(a_actor, "DOMNoCleanCrimeFaction");
			}
		}
		const int cleaned = CleanEnemyFactions(a_actor);

		// DOM_Actor.SetProperties, slave owned by the player (2.6)
		a_actor->formFlags |= RE::TESObjectREFR::RecordFlags::kIgnoreFriendlyHits;
		Pap(a_actor, "SetNotShowOnStealthMeter", true);
		a_actor->GetActorRuntimeData().boolBits.reset(RE::Actor::BOOL_BITS::kPlayerTeammate);
		for (const char* faction : { "MarriageExcludedFaction", "PlayerFollowerFaction", "CurrentFollowerFaction", "CurrentHireling", "PotentialFollowerFaction",
				 "MQ201PartyGuestUnhappy" }) {
			RemoveVanilla(a_actor, faction);
		}
		Registry::Remove(a_actor, "DOMActorExcludedFaction");
		Registry::Remove(a_actor, "DOMActorExcludedDialogue");
		Registry::Remove(a_actor, "DOMActorInTransfer");
		if (auto* knockedOut = CoreLib::HshKnockedOutFaction()) {  // A 666-668 (AfterAssign): Home Sweet Home's knocked-out mark
			Forms::RemoveFaction(a_actor, knockedOut);
		}
		for (const char* faction : { "DunPlayerAllyFaction", "BardAudienceExcludedFaction", "WINeverFillAliasesFaction", "dunPrisonerFaction" }) {
			AddVanilla(a_actor, faction);
		}
		Registry::SetRank(a_actor, "DOMActorFaction", 1);
		Registry::SetRank(a_actor, "DOMPlayerSlaveFaction", 1);
		Registry::Remove(a_actor, "DOMPlayerSlaverFaction");
		Registry::Remove(a_actor, "DOMNotPlayerSlaveFaction");
		Registry::Remove(a_actor, "DOMNotPlayerSlaverFaction");
		Registry::Remove(a_actor, "DOMActionFighting");  // 3.6: the behaviour tree also replaces combat reactions
		Registry::SetRank(a_actor, "DOMSlaveManagerFaction", 0);
		const auto sex = base ? base->GetSex() : RE::SEX::kMale;
		Registry::SetRank(a_actor, "DOMActorGender", sex == RE::SEX::kFemale ? 1 : 0);

		person.flags &= ~static_cast<std::uint32_t>(Registry::kAllyByBind);  // taken: the faction is the slave's now (SM 283)

		// A 676 AfterAssign: ActorUtil.ClearPackageOverride - a free NPC the player had following or waiting
		// (DOMFollowPlayerAndWait, C 6334) or tied as a stranger (DOMBeTiedOrWait) keeps no override of before; the slot's
		// packages lead from here (A 677 SetCombatPackageOverride is the mind's, Mind::OnCaptured)
		{
			RE::Actor* actor = a_actor;
			Vm::CallStatic("ActorUtil", "ClearPackageOverride", Vm::Callback{}, std::move(actor));
		}

		// the slot: DoM's own alias gives the packages and satisfies the dialogue that tests the alias (2.5 A5)
		slot->quest->ForceRefIntoAlias(static_cast<std::uint32_t>(slot->alias), a_actor);
		person.aliasQuest = slot->quest->GetFormID();
		person.aliasID = slot->alias;
		person.targetAliasID = slot->target;
		BindScripts(Alias(slot->quest, slot->alias), a_actor);

		// mood of a new slave (2.7): the blocking "You're a slave now!" dialogue needs DOMMoodJustCaptured (6.2). The
		// mind (below) sets it again through its own "just_captured" state; these two lines stay for a captive the
		// mind does not take.
		SetMood(a_actor, "just_captured");
		Registry::SetRank(a_actor, "DOMMoodShock", 1);  // 2.9: a fresh captive carries both

		person.flags |= Registry::kCaptive;
		person.capturedDay = Registry::DaysPassed();
		auto* cell = a_actor->GetParentCell();
		person.cell = cell ? cell->GetFormID() : 0;
		person.pose = PoseFor(a_how);
		person.behaviour = Behaviour::None;
		Registry::Remove(a_actor, "DOMBeingCaptured");
		const auto profile = Personality::OnCaptured(a_actor);  // DOM_Mind.SetPersonality: base traits, virginity, training from JSON, kinks
		Mind::OnCaptured(a_actor, true, profile);  // DOM_SlaveManager.AddActor -> DOM_Mind.AfterAssign(true, newActor = true, true)
		Diary::OnCaptured(a_actor, a_how);  // DOM_SlaveManager.Capture 389-390: DOM04.NotifyCapture / NotifyCaptureCircumstances1 (+2 from DOM_Keys)

		// DoM bug, fixed: a DOMActionTied rank she carried in from before (Kimli's X-cross in DOM03 = 4, a stranger the
		// player tied = 1) survived the capture: AfterAssign's tied branch is thrown away by SetInitialBehaviour
		// (__behaviour = "do_nothing", A 1350), whose EndBehaviour does not drop the rank. The rank opens
		// "You're a slave now!" > DOM01SlaveNewKeepTied, which only calls InformIsCaptured: she stayed fleeing for good,
		// her capture pose re-sent on the floor and the slave panel hidden (owner, Kimli 18.12). The capture pose holds
		// her now; she is not tied until a tie-up says so.
		if (const int tied = Registry::Rank(a_actor, "DOMActionTied"); tied >= 0) {  // KeepTied asks for membership, any rank
			Registry::Remove(a_actor, "DOMActionTied");
			logger::info("captivity: {} {:08X} - leftover DOMActionTied {} dropped at the capture", a_actor->GetDisplayFullName(), a_actor->GetFormID(), tied);
		}
		// 2.8: cowering in the pose the capture ended in, until the player talks to the new slave
		SetBehaviour(a_actor, Behaviour::Fleeing, "captured");
		a_actor->AllowPCDialogue(true);  // DOM_Actor.ResetDialogue, the last step of AddActor
		a_actor->AllowBleedoutDialogue(true);
		// Bind calmed her while she was still a bandit; her factions changed since, and the engine caches fight reactions:
		// calmed once more on her new factions, or she stays the player's enemy (18.12)
		Forms::StopCombatAlarm(a_actor);
		// DOM_Util.CalmActorFast (U 216): StopCombatAlarm, sheathe, Wait(1.0). A captive taken by H with her weapon still
		// out re-acquired the player as her combat target right after this calm and stayed hostile - no dialogue (owner
		// 19.12, Bandit 000E5F76 wounded: combat state 2, target the player, weapon out after the commit; a second calm once
		// the weapon was away held). The Acheron path calmed her once more by chance; every capture does now.
		{
			const auto id = a_actor->GetFormID();
			Util::AfterSheathe(a_actor, "the new captive's calm", [id] {
				auto* a = RE::TESForm::LookupByID<RE::Actor>(id);
				if (a && Registry::IsCaptive(a) && !Forms::IsDeadState(a)) {
					Forms::StopCombatAlarm(a);
					logger::info("captivity: {} {:08X} calmed again with her weapon away (CalmActorFast)", a->GetDisplayFullName(), id);
				}
			});
		}
		DOMFW::Acheron::OnCaptured(a_actor);  // still pacified by Acheron: released now and calmed after it
		g_loaded.insert(a_actor->GetFormID());

		SKSE::ModCallbackEvent event{ "COD_CaptiveCommitted", "", 0.0f, a_actor };
		SKSE::GetModCallbackEventSource()->SendEvent(&event);
		logger::info("captivity: {} {:08X} is now a captive ({}): slot {} of {}, base {:08X} {}{}, {} enemy faction(s) removed, originals a{:.0f} c{:.0f} as{:.0f} m{:.0f}",
			a_actor->GetDisplayFullName(), a_actor->GetFormID(), Capture::Name(a_how), slot->alias, slot->quest->GetFormEditorID(), base ? base->GetFormID() : 0,
			own ? "own" : "SHARED - never written to", person.Is(Registry::kRespawnCleared) ? ", Respawn cleared" : "", cleaned, person.aggression, person.confidence,
			person.assistance, person.morality);
		return true;
	}

	void SetBehaviour(RE::Actor* a_actor, Behaviour a_behaviour, const char* a_why)
	{
		auto* person = Registry::Find(a_actor);
		// a captive or a recruited slaver: DOM_Actor's behaviour setter (A 18171) runs on DOM01's slaver slots as well
		// (the thug dialogue's follow / wait / guard / camp / punish / sex-train orders, SetInitialBehaviour A 1461)
		if (!a_actor || !person || !(person->Is(Registry::kCaptive) || person->Is(Registry::kSlaver)) || Forms::IsDeadState(a_actor)) {
			return;
		}
		const auto old = person->behaviour;
		if (g_ext.veto && g_ext.veto(a_actor, a_behaviour)) {
			logger::info("captivity: {} {:08X} {} -> {} refused ({})", a_actor->GetDisplayFullName(), a_actor->GetFormID(), Registry::Name(old),
				Registry::Name(a_behaviour), a_why ? a_why : "");
			return;
		}
		if (g_ext.leave) {
			g_ext.leave(a_actor, old);
		}
		EndBehaviour(a_actor, old);  // 3.2 step 1
		const bool wasHeld = Held(old) || (g_ext.held && g_ext.held(a_actor, old));
		const bool held = Held(a_behaviour) || (g_ext.held && g_ext.held(a_actor, a_behaviour));
		if (wasHeld && !held) {
			Anim(a_actor, "IdleForceDefaultState");
		}
		if (a_behaviour != Behaviour::Fleeing) {
			Registry::Remove(a_actor, "DOMActionFleeing");
		}
		person->behaviour = a_behaviour;
		switch (a_behaviour) {  // 3.4
		case Behaviour::Wait:
			Registry::SetRank(a_actor, "DOMActionWaiting", 1);
			CanMove(a_actor, true);
			CanIdle(a_actor, true);
			break;
		case Behaviour::Sandbox:
			Registry::SetRank(a_actor, "DOMActionWaiting", 2);
			if (!Registry::In(a_actor, "DOMWaitMode")) {
				Registry::SetRank(a_actor, "DOMWaitMode", Settings::Int("DefaultWaitMode"));
			}
			CanMove(a_actor, true);
			CanIdle(a_actor, true);
			break;
		case Behaviour::Follow:
			if (auto* quest = RE::TESForm::LookupByID<RE::TESQuest>(person->aliasQuest); quest && person->targetAliasID >= 0) {
				quest->ForceRefIntoAlias(static_cast<std::uint32_t>(person->targetAliasID), RE::PlayerCharacter::GetSingleton());
			}
			Registry::SetRank(a_actor, "DOMActionFollowing", 1);
			if (!Registry::In(a_actor, "DOMFollowMode")) {
				Registry::SetRank(a_actor, "DOMFollowMode", Settings::Int("DefaultFollowMode"));
			}
			CanMove(a_actor, true);
			CanIdle(a_actor, true);
			break;
		case Behaviour::Fleeing:
			Registry::SetRank(a_actor, "DOMActionFleeing", 1);
			CanIdle(a_actor, false);
			Restrained(a_actor, true);
			Hold(a_actor, person->pose);
			break;
		case Behaviour::Tied:
		case Behaviour::Chained:
		case Behaviour::Restrained:
			Registry::SetRank(a_actor, "DOMActionTied", a_behaviour == Behaviour::Tied ? 1 : a_behaviour == Behaviour::Chained ? 2 : 3);
			CanIdle(a_actor, false);
			Restrained(a_actor, true);
			Hold(a_actor, person->pose);
			break;
		default:  // do_nothing
			if (g_ext.enter && g_ext.enter(a_actor, a_behaviour)) {
				break;
			}
			Registry::SetRank(a_actor, "DOMActionWaiting", 4);
			CanMove(a_actor, true);
			CanIdle(a_actor, false);
			break;
		}
		if (!held) {
			// 4.3 "cuffed but walking": cuffs left on after an untie keep the hands behind the back, and the package
			// tree has its own follow branches for a cuffed actor (DOMHasCuffsBack)
			if (Worn(a_actor, Cuffs())) {
				Registry::SetRank(a_actor, "DOMHasCuffsBack", 1);
				Anim(a_actor, "offsetBoundStandingStartBack");
			} else if (Registry::In(a_actor, "DOMHasCuffsBack")) {
				Registry::Remove(a_actor, "DOMHasCuffsBack");
				Anim(a_actor, "OffsetStop");
			}
		}
		if (g_ext.combat) {
			g_ext.combat(a_actor, a_behaviour);  // 3.2 step 5: SetCombatStatus (A 18441)
		} else {
			a_actor->GetActorRuntimeData().boolBits.reset(RE::Actor::BOOL_BITS::kPlayerTeammate);
		}
		a_actor->EvaluatePackage();
		Diary::NotifyChangeBehaviour(a_actor, old, a_behaviour);  // A 18222: DOM04.NotifyChangeBehaviour
		Api::OnBehaviourChange(a_actor);                          // A 18224: the "BehaviourChange" mod event
		logger::info("captivity: {} {:08X} {} -> {} ({})", a_actor->GetDisplayFullName(), a_actor->GetFormID(), Registry::Name(old), Registry::Name(a_behaviour),
			a_why ? a_why : "");
	}

	void TieUp(RE::Actor* a_actor, const char* a_why)
	{
		auto* person = Registry::Find(a_actor);
		// a captive or a recruited slaver (K 7776 akActor.EnterTieUp on the GetActor alias, a slaver slot too)
		if (!a_actor || !person || !(person->Is(Registry::kCaptive) || person->Is(Registry::kSlaver))) {
			return;
		}
		Wear(a_actor, Cuffs());  // 4.3 T3-T5
		if (person->pose.empty() || person->behaviour == Behaviour::Fleeing) {
			person->pose = kTiedPose;
		}
		SetBehaviour(a_actor, Behaviour::Tied, a_why);
		Notify(std::string(a_actor->GetDisplayFullName()) + " is tied up");
	}

	void Untie(RE::Actor* a_actor, const char* a_why)
	{
		auto* person = Registry::Find(a_actor);
		if (!a_actor || !person || !(person->Is(Registry::kCaptive) || person->Is(Registry::kSlaver))) {  // as TieUp
			return;
		}
		Calm(a_actor);
		// 4.4 U4: DoM keeps gag and cuffs unless its remove toggles are on (all off by default)
		if (Settings::Bool("RemoveCuffsToggle")) {
			TakeOff(a_actor, Cuffs(), RE::PlayerCharacter::GetSingleton());  // ExitTieUp: RemoveCuffs(akAbuser = the player)
		}
		if (Settings::Bool("RemoveGagToggle")) {
			TakeOff(a_actor, Gag());
			Registry::Remove(a_actor, "DOMHasMouthGag");
		}
		person->pose.clear();
		SetBehaviour(a_actor, Behaviour::Follow, a_why);  // U5: untied by the player
	}

	void TakeOffRestraints(RE::Actor* a_actor)
	{
		if (!a_actor) {
			return;
		}
		Devices::OnRelease(a_actor);  // the gag / blindfold / plug / cuffs orders' items (A 1298 ExitCuffed)
		TakeOff(a_actor, Cuffs());
		TakeOff(a_actor, Gag());
		TakeOff(a_actor, Blindfold());
		Registry::Remove(a_actor, "DOMHasBlindfold");
		if (Registry::In(a_actor, "DOMHasCuffsBack")) {
			Registry::Remove(a_actor, "DOMHasCuffsBack");
			Anim(a_actor, "OffsetStop");
		}
		CanMove(a_actor, true);
	}

	// A 1224-1230 BeforeClear on a dead DOM_Actor: reset_on_behaviour_change = false, behaviour = "dead" - the setter
	// (A 18171, the IsPassedOut test spares the dead) runs the old state's EndBehaviour, so its ranks, markers and the
	// whip go; no state starts, and canMove is never set on a corpse (A 1263). The port skipped this: a dead slave on
	// duty or a dead guard kept DOMActionOnDuty / DOMActionGuard (review 19.12).
	void EndBehaviourOnDeath(RE::Actor* a_actor)
	{
		auto* person = Registry::Find(a_actor);
		if (!a_actor || !person || (person->behaviour == Behaviour::None && ActorAlias::StateName(a_actor).empty())) {
			return;
		}
		const auto old = person->behaviour;
		if (g_ext.leave) {
			g_ext.leave(a_actor, old);
		}
		EndBehaviour(a_actor, old);
		Registry::Remove(a_actor, "DOMActionFleeing");
		person->behaviour = Behaviour::None;
		logger::info("captivity: {} {:08X} {} -> dead (its behaviour ends)", a_actor->GetDisplayFullName(), a_actor->GetFormID(), Registry::Name(old));
	}

	void Release(RE::Actor* a_actor, const char* a_why, bool a_freed, bool a_ransomed)
	{
		auto* person = Registry::Find(a_actor);
		if (!a_actor || !person || !person->Is(Registry::kCaptive)) {
			return;
		}
		const bool dead = Forms::IsDeadState(a_actor);
		// DOM_SlaveManager.ReleaseAlias (S 491-505): the slave cart, DOM_Core's actor-to-join and the sex join slots; then
		// DoClear -> BeforeClear A 1219 / 1221: her trainees go back to their owner, she leaves her trainer. The port
		// skipped all of it: the trainees of a released or dead trainer kept following her (19.12)
		ActorAlias::ReleaseLinks(a_actor);
		if (!dead) {
			SetBehaviour(a_actor, Behaviour::None, "release");  // 5.2: behaviour do_nothing
			if (auto* av = a_actor->AsActorValueOwner(); av && person->Is(Registry::kOriginals)) {
				av->SetActorValue(RE::ActorValue::kConfidence, person->confidence);
				av->SetActorValue(RE::ActorValue::kAssistance, person->assistance);
				av->SetActorValue(RE::ActorValue::kMorality, person->morality);
				av->SetActorValue(RE::ActorValue::kAggression, person->aggression >= 1.0f ? 1.0f : 0.0f);  // DoM's cap for a freed slave
			}
			TakeOffRestraints(a_actor);
			a_actor->AllowPCDialogue(true);
		} else {
			EndBehaviourOnDeath(a_actor);  // A 1228 behaviour = "dead"
		}
		if (!dead) {
			// A 1313: DOM04.NotifyRelease (before the mind lets go). A ransom (DOM_SlaveManager 766) is noted as the
			// ransom only. DoM bug, fixed: DoM noted it twice - NotifyReleaseRansom, then ReleaseOrDelete's NotifyRelease
			// (SetMoodReleased had just made her a freed slave): two ledger entries and capture_ftimes + 2
			a_ransomed ? Diary::NotifyReleaseRansom(a_actor) : Diary::NotifyRelease(a_actor);
			Api::OnReleased(a_actor);       // A 1314 / 1322 / 1336: the "Released" mod event
		}
		Diary::OnReleased(a_actor, dead);  // A BeforeClear 1241: DOM04.CloseDiary
		if (dead) {
			Mind::Forget(a_actor);
		} else {
			Mind::OnReleased(a_actor, a_freed);  // DOM_Actor.ReleaseOrDelete(is_freed): mind.SetMoodReleased, mind.BeforeClear
		}
		Clothes::OnRelease(a_actor);  // DOM_Actor.BeforeClear: EmptyInventoryBag, DOM_Equip.RestoreOutfit
		Rest::ForgetHome(a_actor);    // A 1057 ClearValues: __hsh_home_cell = None (DOMActorHasHSHCell stays: A 1170 is commented out)
		// DOM_Actor.ClearFactions (5.2); a corpse keeps its game state untouched except the registry-owned factions
		for (const char* faction : { "DOMActorFaction", "DOMPlayerSlaveFaction", "DOMPlayerSlaverFaction", "DOMNotPlayerSlaveFaction", "DOMNotPlayerSlaverFaction",
				 "DOMSlaveManagerFaction", "DOMActorExcludedFaction", "DOMActorExcludedDialogue", "DOMBeingCaptured", "DOMTobeComfortedFaction", "DOMFailedToFight",
				 "DOMFailedToPose", "DOMActionWaiting", "DOMActionFollowing", "DOMActionTied", "DOMActionFleeing", "DOMIsNaked", "DOMIsLeashed", "DOMHasArmor",
				 "DOMHasBodyArmor", "DOMHasShield", "DOMHasWeapon", "DOMHasJewelry", "DOMIdleNotAllowed", "DOMHasRestrains", "DOMHasMouthGag",
				 "DOMMoodJustCaptured", "DOMMoodShock", "DOMHasCuffsBack" }) {
			Registry::Remove(a_actor, faction);
		}
		if (!dead) {
			RemoveVanilla(a_actor, "BardAudienceExcludedFaction");
			Registry::SetRank(a_actor, "DOMHistoryFaction", 2);  // freed slave
		}
		if (auto* alias = SlotOf(*person)) {
			// ReferenceAlias.Clear on the slot: its package, override lists and Protected flag end here (5.2 step 3)
			Vm::Callback none;
			if (auto* vm = Vm::Get()) {
				vm->DispatchMethodCall(AliasHandle(alias), "DOM_Actor", "Clear", RE::MakeFunctionArguments(), none);
			}
		}
		if (!dead && !person->roles.empty()) {
			// back into the quest roles it held before (after the slot alias is cleared above)
			std::vector<QuestLines::Role> roles;
			for (const auto& [quest, alias] : person->roles) {
				roles.push_back({ quest, alias });
			}
			QuestLines::Return(a_actor, roles);
		}
		person->roles.clear();
		const float held = Registry::DaysPassed() - person->capturedDay;
		// kClothesInit too (fixed 18.12): it outlived the release, so a slave caught again skipped the clothes set-up of a
		// new slave - no outfit swap (the release had restored hers), no armour order, weapons not put away
		person->flags &= ~static_cast<std::uint32_t>(Registry::kCaptive | Registry::kClothesInit);
		person->behaviour = Behaviour::None;
		person->aliasQuest = 0;
		person->aliasID = person->targetAliasID = -1;
		person->pose.clear();
		g_loaded.erase(a_actor->GetFormID());
		// A 1198 BeforeClear: markers, friends and the alias state go now, at the release itself. The tick's sweep did it
		// later, but it keeps a slaver's entry (its trainee list), so a slave promoted to slaver (SM 359-363: released,
		// then recruited in the same call) kept her captive state for good (review 19.12)
		ActorAlias::Forget(a_actor);
		logger::info("captivity: {} {:08X} is no longer a captive ({}), held {:.2f} day(s){}", a_actor->GetDisplayFullName(), a_actor->GetFormID(), a_why ? a_why : "",
			held, dead ? " - dead, the body was not touched" : "");
	}

	void OnDeath(RE::Actor* a_actor)
	{
		if (Registry::IsCaptive(a_actor)) {
			Release(a_actor, "died");
		} else if (Slavers::IsSlaver(a_actor)) {
			// A 1892 DOM_Actor.OnDeath on a slaver alias: "<name> is dead", DOM01.ReleaseAlias(self) -> C 3095
			// ReleaseSlaverAlias -> SM 414 ReleaseAlias. The port left a dead slaver in its slot (with its trainees)
			Notify(std::string(a_actor->GetDisplayFullName()) + " is dead");
			Slavers::Release(a_actor);
		}
	}

	// DOM_Core.RegisterPerks (2694), for the perks whose choices have native code: the interaction perk (wake up, tie
	// up, untie, enslave a tied or downed NPC by activating it) and the abduction perk (gated by the global
	// DOM_ActivateCombatAbduction, off by default). The burlap sack and recruit perks wait for their features.
	void OnGame()
	{
		auto* player = RE::PlayerCharacter::GetSingleton();
		if (!player) {
			return;
		}
		const std::pair<const char*, const char*> perks[] = { { "HasWakeUpPerk", "DOMWakeupPerk" }, { "HasAbductionPerk", "DOMEnslavePerk" } };
		for (const auto& [setting, property] : perks) {
			auto* perk = Forms::PropAs<RE::BGSPerk>("DOM_Core", property);
			if (!perk) {
				continue;
			}
			const bool want = Settings::Bool(setting);
			if (want && !player->HasPerk(perk)) {
				player->AddPerk(perk);
				logger::info("player: perk {} added", property);
			} else if (!want && player->HasPerk(perk)) {
				player->RemovePerk(perk);
				logger::info("player: perk {} removed (turned off in the settings)", property);
			}
		}
	}

	void OnPostLoad()
	{
		g_loaded.clear();  // the next tick re-applies the hold and the pose of every loaded captive
		// Steps that a load cuts in half (audit fix 19.12, R8): the delayed second half no longer runs after a load, so a
		// save made inside the window would keep the first half for good. No such window survives a load:
		// - the sack take-out hides the victim (SetAlpha 0) and shows her 1-3 s later (ActorSack / CoreKeys);
		// - PostRape turns her dialogue off for ~3.5 s (Sex.cpp); a captive is always spoken to (ResetDialogue A 12089);
		// - a bath marks DOMActionBathing until its chain ends; the chain itself (g_bathing) does not survive a load.
		for (const auto id : Registry::Captives()) {
			auto* actor = RE::TESForm::LookupByID<RE::Actor>(id);
			if (!actor || Forms::IsDeadState(actor)) {
				continue;
			}
			Pap(actor, "SetAlpha", 1.0f, false);
			actor->AllowPCDialogue(true);
			Registry::Remove(actor, "DOMActionBathing");
		}
	}

	void Tick()
	{
		static auto last = std::chrono::steady_clock::now();
		const auto  now = std::chrono::steady_clock::now();
		if (now - last < std::chrono::seconds(1)) {
			return;
		}
		last = now;
		// one beat per tick: it was counted per fleeing captive, so with two or more each got the pose at an uneven
		// interval and one of three never
		static int beat = 0;
		const bool resend = ++beat % 3 == 0;
		// the captives and the recruited slavers: a slaver's wait area (DOMWaitMode, A 6322 SetWaitMode) and a tied
		// slaver's pose after a cell load are kept as a captive's
		auto ids = Registry::Captives();
		const auto slavers = Registry::SlaverIDs();
		ids.insert(ids.end(), slavers.begin(), slavers.end());
		for (const auto id : ids) {
			auto*      actor = RE::TESForm::LookupByID<RE::Actor>(id);
			auto*      person = Registry::Find(id);
			const bool loaded = actor && actor->Is3DLoaded() && !Forms::IsDeadState(actor);
			if (!loaded || !person) {
				g_loaded.erase(id);
				continue;
			}
			WaitArea::Update(actor, person->behaviour == Behaviour::Sandbox, Registry::Rank(actor, "DOMWaitMode"));
			if (g_loaded.insert(id).second) {
				// 3D just came back (cell load, game load): the pose and the restraint are not kept by the engine
				if (person->Is(Registry::kCaptive)) {  // a slaver keeps its own quest scenes (it was never taken from them)
					LeaveHomeScene(actor, person->homeQuests);
				}
				if (Held(person->behaviour)) {
					Hold(actor, person->pose);
				}
				actor->EvaluatePackage();
			} else if (resend && person->behaviour == Behaviour::Fleeing && !InDialogue(actor) && person->pose != kCollapsePose) {
				Anim(actor, person->pose);  // DoM re-sends the capture pose on every update (2.9)
			}
		}
	}

	// ------------------------------------------------------------------------------------------ content entry points
	namespace
	{
		RE::Actor* Captive(RE::Actor* a_actor) { return Registry::IsCaptive(a_actor) ? a_actor : nullptr; }
		// a captive or a recruited slaver (DOM_Core.GetActor C 2825 answers both): the DOM_Actor orders a slaver slot takes
		RE::Actor* DomActor(RE::Actor* a_actor) { return Registry::IsCaptive(a_actor) || Registry::IsSlaver(a_actor) ? a_actor : nullptr; }

		// DOM_Actor.InformIsCaptured (2.10): the first words to a new slave
		void Inform(RE::Actor* a_actor)
		{
			auto* person = Registry::Find(a_actor);
			if (!a_actor || !person) {
				return;
			}
			if (person->behaviour == Behaviour::Fleeing) {
				if (auto* idle = Forms::PropAs<RE::TESIdleForm>("DOM_Core", "bleedOutStop"); idle && Animations::Allowed(a_actor, "bleedOutStop")) {
					Pap(a_actor, "PlayIdle", std::move(idle));
				}
			}
			// mind.SetObedientTimer(3) / ResetMood / ApplyPredatorBonusAtCapture (A 1486-1497)
			if (Mind::Has(a_actor)) {
				Mind::OnInformed(a_actor);
			} else {
				SetMood(a_actor, "afraid");
			}
			Diary::NotifyIsCaptured(a_actor);  // A 1501: DOM04.NotifyIsCaptured (the diary goes into her inventory)
			Api::OnCaptured(a_actor);          // A 1502: the "Captured" mod event
			if (Registry::Rank(a_actor, "DOMHistoryFaction") < 0) {
				Registry::SetRank(a_actor, "DOMHistoryFaction", 0);
			}
		}

		void ReturnSlaveScript(Shim::Call& a_call, RE::Actor* a_actor)
		{
			auto* person = Registry::Find(a_actor);
			a_call.ReturnScript(person && person->Is(Registry::kCaptive) ? Script(SlotOf(*person), "DOM_Actor") : nullptr);
		}

		const char* PoseByIndex(int a_type)  // DOM_Keys.GetDOMTieupChoiceMenu (4.2)
		{
			switch (a_type) {
			case 1:
			case 5:
				return "IdleHandsBehindBack";
			case 2:
				return "DOMZapWriPose14";
			case 3:
				return "DOMZapWriPose11";
			case 4:
				return "DOMZazStruggleRope_Loop";
			default:
				return kTiedPose;
			}
		}
	}

	namespace
	{
		void DefineNpc();
	}

	void Define()
	{
		DefineNpc();
		// a captive's death is seen natively (TESDeathEvent): the alias scripts' own death events need no code
		Shim::Quiet("DOM_Actor", "OnDeath");
		// the player as a slave (Simple Slavery, Submissive Lola) is not part of this mod (owner's decision 26.11)
		for (const char* name : { "OnSimpleSlaveryAuction", "OnSimpleSlaveryAuctions", "OnSimpleSlaveryCaptive", "OnSimpleSlaveryEntry", "OnSimpleSlaveryExit",
				 "OnSimpleSlaveryStart", "OnSubmissiveLolaAddDays", "OnSubmissiveLolaButtSlap", "OnSubmissiveLolaDance", "OnSubmissiveLolaExit",
				 "OnSubmissiveLolaEyeCandyEnd", "OnSubmissiveLolaEyeCandyStart", "OnSubmissiveLolaOwnerChanged", "OnSubmissiveLolaPimpEnd",
				 "OnSubmissiveLolaPimpStart", "OnSubmissiveLolaRopedEnd", "OnSubmissiveLolaRopedStart", "OnSubmissiveLolaScoreChanged",
				 "OnSubmissiveLolaStart", "OnSubmissiveLolaStartQuest", "OnSubmissiveLolaZapped" }) {
			Shim::Quiet("DOM_PlayerAlias", name);
		}
		// DoM's inventory key (default O): the captive or slaver under the crosshair opens its inventory (K 6443
		// isADOMActor); with the modifier its bundle (K 532; a slaver has none: Clothes::OpenBundle opens its inventory)
		Input::Bind("inventorykey", [](bool a_modifier) {
			auto* pick = RE::CrosshairPickData::GetSingleton();
			auto  ref = pick ? pick->GetActiveTarget().get() : nullptr;
			if (auto* actor = DomActor(ref ? ref->As<RE::Actor>() : nullptr)) {
				if (a_modifier && Registry::IsCaptive(actor)) {
					Clothes::OpenBundle(actor);
				} else {
					Pap(actor, "OpenInventory", true);
				}
			}
		});

		// lookups the dialogue fragments start with
		Shim::On("DOM_Core", "GetSlave", [](Shim::Call& a_call) { ReturnSlaveScript(a_call, a_call.Arg<RE::Actor*>(0)); });
		// C 2825 GetActor: a slave, else (C 2899-2904) a slaver of DOM01 - the thug dialogue (DOMThugLoadSlave,
		// DOMThugListSlaves ...) and the trainer keys take their DOM_Actor from here. The port answered None for a slaver
		Shim::On("DOM_Core", "GetActor", [](Shim::Call& a_call) {
			auto* actor = a_call.Arg<RE::Actor*>(0);
			if (!Registry::IsCaptive(actor) && Slavers::IsSlaver(actor)) {
				a_call.ReturnScript(Slavers::Script(actor));
				return;
			}
			ReturnSlaveScript(a_call, actor);
		});
		Shim::On("DOM_SlaveManager", "GetActor", [](Shim::Call& a_call) { ReturnSlaveScript(a_call, a_call.Arg<RE::Actor*>(0)); });
		Shim::On("DOM_Core", "isASlave", [](Shim::Call& a_call) { a_call.Return(Registry::IsCaptive(a_call.Arg<RE::Actor*>(0))); });

		// the first dialogue with a new slave (2.10)
		Shim::On("DOM_Actor", "InformIsASlave", [](Shim::Call&) {});
		Shim::On("DOM_Actor", "InformIsCaptured", [](Shim::Call& a_call) { Inform(Captive(a_call.SelfActor())); });
		Shim::On("DOM_Actor", "InformIsCapturedAndFollow", [](Shim::Call& a_call) {
			if (auto* actor = Captive(a_call.SelfActor())) {
				Inform(actor);
				SetBehaviour(actor, Behaviour::Follow, "first dialogue: follow");
			}
		});
		Shim::On("DOM_Actor", "InformIsCapturedAndWait", [](Shim::Call& a_call) {
			if (auto* actor = Captive(a_call.SelfActor())) {
				Inform(actor);
				SetBehaviour(actor, Behaviour::Wait, "first dialogue: wait");
			}
		});
		Shim::On("DOM_Actor", "InformIsCapturedAndTieUp", [](Shim::Call& a_call) {
			if (auto* actor = Captive(a_call.SelfActor())) {
				Inform(actor);
				TieUp(actor, "first dialogue: tie up");
				Wear(actor, Gag());
				Registry::SetRank(actor, "DOMHasMouthGag", 1);
			}
		});

		// DOM_Actor.SetFollowMode / SetWaitMode (6304, 6322): how closely a slave follows, how far it strays while waiting
		Shim::On("DOM_Actor", "SetFollowMode", [](Shim::Call& a_call) {
			if (auto* actor = DomActor(a_call.SelfActor())) {
				static constexpr const char* text[] = { " will follow tightly", " will follow closely", " will follow from a short distance", " will follow from afar" };
				const int mode = std::clamp(a_call.Arg<std::int32_t>(0), 0, 3);
				Registry::SetRank(actor, "DOMFollowMode", mode);
				actor->EvaluatePackage();
				Notify(std::string(actor->GetDisplayFullName()) + text[mode]);
			}
		});
		Shim::On("DOM_Actor", "SetWaitMode", [](Shim::Call& a_call) {
			if (auto* actor = DomActor(a_call.SelfActor())) {
				static constexpr const char* text[] = { " will stay around here", " will wait around here", " will busy around here", " will stroll around here",
					" will wander around this place", " will roam around this place" };
				const int mode = std::clamp(a_call.Arg<std::int32_t>(0), 0, 5);
				Registry::SetRank(actor, "DOMWaitMode", mode);
				actor->EvaluatePackage();
				Notify(std::string(actor->GetDisplayFullName()) + text[mode]);
			}
		});

		// orders: a captive's and a recruited slaver's alike - the thug dialogue (DOMThugOrderFollow / Wait, A 6365 / 6078)
		// and the slaver menus reach the DOM_Actor of a slaver slot through DOM_Core.GetActor (C 2899), and DoM runs the
		// same behaviour setter there. The port set the slaver's package ranks by hand (Slavers::Order, 19.12).
		// A 6366 / 6995: EnterFollowPlayer and EnterFollow (through EnterFollowPlayerOrTrainer) do nothing to a slave on
		// duty - "Follow me" does not take her off her post (audit 18.12 row 8)
		Shim::On("DOM_Actor", "EnterFollowPlayer", [](Shim::Call& a_call) {
			if (auto* actor = DomActor(a_call.SelfActor()); actor && !ActorAlias::IsOnDuty(actor)) {
				SetBehaviour(actor, Behaviour::Follow, "order: follow");
			}
		});
		Shim::On("DOM_Actor", "EnterFollow", [](Shim::Call& a_call) {
			if (auto* actor = DomActor(a_call.SelfActor()); actor && !ActorAlias::IsOnDuty(actor)) {
				SetBehaviour(actor, Behaviour::Follow, "order: follow");
			}
		});
		Shim::On("DOM_Actor", "EnterWait", [](Shim::Call& a_call) { SetBehaviour(DomActor(a_call.SelfActor()), Behaviour::Wait, "order: wait"); });
		Shim::On("DOM_Actor", "EnterWaitSandbox", [](Shim::Call& a_call) {
			SetBehaviour(DomActor(a_call.SelfActor()), Behaviour::Sandbox, "order: wait and keep busy");
		});
		// A 1296 ReleaseOrDelete: a slave is freed; on a slaver slot (DOMThugRelease) the slaver is dismissed - the mind's
		// SetMoodReleased, then DOM01.ReleaseAlias (C 3032 -> 3095 -> SM 414)
		Shim::On("DOM_Actor", "ReleaseOrDelete", [](Shim::Call& a_call) {
			auto* actor = a_call.SelfActor();
			if (!Registry::IsCaptive(actor) && Slavers::IsSlaver(actor)) {
				Slavers::Dismiss(actor);
				return;
			}
			Release(Captive(actor), "freed in dialogue");
		});
		// K 4434 / 4497 / 4465: DOMCore.GetActor - a slave or a slaver
		Shim::On("DOM_Keys", "DOMDoFollowMe", [](Shim::Call& a_call) { SetBehaviour(DomActor(a_call.Arg<RE::Actor*>(0)), Behaviour::Follow, "order: follow me"); });
		Shim::On("DOM_Keys", "DOMDoWaitSandbox", [](Shim::Call& a_call) { SetBehaviour(DomActor(a_call.Arg<RE::Actor*>(0)), Behaviour::Sandbox, "order: wait and keep busy"); });
		Shim::On("DOM_Keys", "DOMDoStandStill", [](Shim::Call& a_call) { SetBehaviour(DomActor(a_call.Arg<RE::Actor*>(0)), Behaviour::Wait, "order: stand still"); });
		// K 6443 (DOMThugOpenInventory): isADOMActor - a slave or a slaver opens its inventory
		Shim::On("DOM_Keys", "DOMDoOpenInventory", [](Shim::Call& a_call) {
			if (auto* actor = DomActor(a_call.Arg<RE::Actor*>(0))) {
				Pap(actor, "OpenInventory", true);
			}
		});
		Shim::On("DOM_Keys", "DOMDoUntie", [](Shim::Call& a_call) { Untie(DomActor(a_call.Arg<RE::Actor*>(0)), "order: untie"); });
		Shim::On("DOM_Keys", "DOMTiedUpByIndex", [](Shim::Call& a_call) {  // K 7759: GetActor - a slave or a slaver (A EnterTieUp)
			auto* actor = DomActor(a_call.Arg<RE::Actor*>(0));
			if (auto* person = Registry::Find(actor)) {
				person->pose = PoseByIndex(a_call.Arg<std::int32_t>(1));
				TieUp(actor, "order: tie up");
				if (a_call.Arg<bool>(2)) {
					Wear(actor, Gag());
					Registry::SetRank(actor, "DOMHasMouthGag", 1);
				}
			}
		});
		// DOM_Interactor.DoEquipGag / DoRemoveGag are Devices.cpp's (the chosen gag, the stranger branch)
	}

	// ------------------------------------------------------------------------- NPCs that are not (yet) captives
	namespace
	{
		void Override(RE::Actor* a_actor, const char* a_package, bool a_add)
		{
			auto* package = Forms::Get<RE::TESPackage>(a_package);
			if (!a_actor || !package) {
				return;
			}
			RE::Actor* actor = a_actor;
			if (a_add) {
				Vm::CallStatic("ActorUtil", "AddPackageOverride", Vm::Callback{}, std::move(actor), std::move(package), std::int32_t{ 100 }, std::int32_t{ 1 });
			} else {
				Vm::CallStatic("ActorUtil", "RemovePackageOverride", Vm::Callback{}, std::move(actor), std::move(package));
			}
		}

		// DOM_Core.NPCStartFollowMe / NPCStartWaitHere / NPCStartWaitSandbox / NPCStopFollowAndWait (6334-6373): a free
		// NPC the player talked into following or waiting, through the package DOMFollowPlayerAndWait
		void NpcFollowOrWait(RE::Actor* a_actor, const char* a_set, int a_rank, const char* a_clear)
		{
			if (!a_actor) {
				return;
			}
			if (Registry::In(a_actor, a_clear)) {
				Registry::Remove(a_actor, a_clear);
			} else {
				Override(a_actor, "DOMFollowPlayerAndWait", true);
			}
			Registry::SetRank(a_actor, a_set, a_rank);
			a_actor->EvaluatePackage();
		}

		// DOM_Interactor.TieupActor (761, contract 4.5): an NPC that is not a DoM actor is tied where it is.
		// Not ported from the original: the witness check before the tie-up and the unequipping of hands and feet.
		void NpcTieUp(RE::Actor* a_actor, bool a_gag)
		{
			if (!a_actor || Registry::In(a_actor, "DOMBeingCaptured") || Forms::IsDeadState(a_actor)) {
				return;
			}
			const auto* state = a_actor->AsActorState();
			int         type = 1;  // 1 kneeling, 2 tied to the bed, 3 laying
			if (state && state->IsUnconscious()) {
				type = 3;
			} else if (state && state->GetSitSleepState() == RE::SIT_SLEEP_STATE::kIsSleeping) {
				type = 2;
			} else if (const int rank = Registry::Rank(a_actor, "DOMActionTied"); rank >= 1) {
				type = rank == 2 ? 3 : rank;
			}
			const char* pose = type == 2 ? "DOMZapBedTied" : type == 3 ? "DOMZapWriPose14" : kTiedPose;
			Anim(a_actor, pose);
			Registry::SetRank(a_actor, "DOMActionTied", type);
			Override(a_actor, "DOMBeTiedOrWait", true);
			a_actor->EvaluatePackage();
			if (a_gag) {
				Wear(a_actor, Gag());
			}
			Wear(a_actor, Cuffs());
			CanMove(a_actor, false);
			Anim(a_actor, pose);
			logger::info("captivity: {} {:08X} (not a captive) tied up, type {}", a_actor->GetDisplayFullName(), a_actor->GetFormID(), type);
		}

		// DOM_Interactor.UnTieActor (706): the reverse; a freed stranger may call for help or attack
		void NpcUntie(RE::Actor* a_actor, RE::Actor* a_abuser, bool a_callForHelp)
		{
			if (!a_actor || !Registry::In(a_actor, "DOMActionTied")) {
				return;
			}
			TakeOff(a_actor, Gag());
			TakeOff(a_actor, Cuffs(), PlayerOrNone(a_abuser));
			Registry::Remove(a_actor, "DOMActionTied");
			Override(a_actor, "DOMBeTiedOrWait", false);
			a_actor->EvaluatePackage();
			CanMove(a_actor, true);
			Anim(a_actor, "IdleForceDefaultState");
			const auto* state = a_actor->AsActorState();
			if (!a_callForHelp || !a_abuser || !a_abuser->IsPlayerRef() || !Settings::Bool("AlarmToggleAbduction2") || (state && state->IsUnconscious())) {
				return;
			}
			auto* a = a_actor->GetActorBase();
			auto* b = a_abuser->GetActorBase();
			auto* rel = a && b ? RE::BGSRelationship::GetRelationship(a, b) : nullptr;
			const int rank = rel ? 4 - static_cast<int>(rel->level.get()) : 0;
			if (rank <= 2) {
				Pap(a_actor, "SendAssaultAlarm");
				if (rank <= 1) {
					RE::Actor* target = a_abuser;
					Pap(a_actor, "StartCombat", std::move(target));
				}
			}
			if (rank < 4) {
				RE::Actor* other = a_abuser;
				Pap(a_actor, "SetRelationshipRank", std::move(other), std::int32_t{ rank - 1 });
			}
		}

		void DefineNpc()
		{
			Shim::On("DOM_Core", "NPCStartFollowMe", [](Shim::Call& a_call) { NpcFollowOrWait(a_call.Arg<RE::Actor*>(0), "DOMActionFollowing", 1, "DOMActionWaiting"); });
			Shim::On("DOM_Core", "NPCStartWaitHere", [](Shim::Call& a_call) { NpcFollowOrWait(a_call.Arg<RE::Actor*>(0), "DOMActionWaiting", 1, "DOMActionFollowing"); });
			Shim::On("DOM_Core", "NPCStartWaitSandbox", [](Shim::Call& a_call) { NpcFollowOrWait(a_call.Arg<RE::Actor*>(0), "DOMActionWaiting", 2, "DOMActionFollowing"); });
			Shim::On("DOM_Core", "NPCStopFollowAndWait", [](Shim::Call& a_call) {
				if (auto* actor = a_call.Arg<RE::Actor*>(0)) {
					Registry::Remove(actor, "DOMActionFollowing");
					Registry::Remove(actor, "DOMActionWaiting");
					Override(actor, "DOMFollowPlayerAndWait", false);
					actor->EvaluatePackage();
				}
			});
			// chains, posts, crosses, wheels, pillories, cages: DOM_Actor.EnterChained / EnterRestrained - a pose from
			// DoM's list by index, no cuffs added, no escape roll (the furniture itself is part of the animation)
			struct Kind
			{
				const char* function;
				const char* list;
				Behaviour   behaviour;
			};
			static constexpr Kind kinds[] = { { "DOMChainsByIndex", "DOMTiedUpChained", Behaviour::Chained }, { "DOMPostByIndex", "DOMTiedUpPost", Behaviour::Restrained },
				{ "DOMCrossByIndex", "DOMTiedUpCross", Behaviour::Restrained }, { "DOMWheelByIndex", "DOMTiedUpWheel", Behaviour::Restrained },
				{ "DOMPilloryByIndex", "DOMTiedUpPillory", Behaviour::Restrained }, { "DOMCageByIndex", "DOMTiedUpCaged", Behaviour::Restrained } };
			for (const auto& kind : kinds) {
				Shim::On("DOM_Keys", kind.function, [kind](Shim::Call& a_call) {
					auto*      actor = a_call.Arg<RE::Actor*>(0);
					const auto pose = PoseAt(kind.list, a_call.Arg<std::int32_t>(1));
					if (!actor) {
						return;
					}
					if (auto* person = Registry::Find(actor); person && person->Is(Registry::kCaptive)) {
						person->pose = pose;
						SetBehaviour(actor, kind.behaviour, kind.function);
					} else {
						NpcTieUp(actor, false);
						Anim(actor, pose);
					}
					if (a_call.Arg<bool>(2)) {
						Wear(actor, Gag());
						if (Registry::IsCaptive(actor)) {
							Registry::SetRank(actor, "DOMHasMouthGag", 1);
						}
					}
				});
			}
			Shim::On("DOM_Interactor", "TieupActor", [](Shim::Call& a_call) { NpcTieUp(a_call.Arg<RE::Actor*>(0), a_call.Arg<bool>(3)); });
			Shim::On("DOM_Interactor", "UnTieActor", [](Shim::Call& a_call) { NpcUntie(a_call.Arg<RE::Actor*>(0), a_call.Arg<RE::Actor*>(1), a_call.Arg<bool>(2)); });
			// DOM_SlaveManager.Capture(captive, last_anim): the entry every other capture path of the content uses
			// (the necromantic and bleed-out effects, the family "[Enslave]" lines). Same refusals, same result.
			Shim::On("DOM_SlaveManager", "Capture", [](Shim::Call& a_call) {
				auto*      actor = a_call.Arg<RE::Actor*>(0);
				const auto pose = a_call.Arg<std::string>(1);
				if (!actor || Registry::Rank(actor, "DOMBeingCaptured") == 1 || !Capture::Refusal(actor).empty()) {
					return;
				}
				Bind(actor);
				if (Enslave(actor, pose == "BleedOutStart" ? Capture::How::Wounded : Capture::How::ByForce)) {
					if (auto* person = Registry::Find(actor); person && !pose.empty()) {
						person->pose = pose;
						Anim(actor, pose);
					}
					ReturnSlaveScript(a_call, actor);
				}
			});
			// DOM_Keys.DOMActorEnslave(actor, pose): "I want you to be my slave!" - an NPC that gives itself up.
			// Not ported from the original: the Submission / Resignation / Respect boosts that follow (training).
			Shim::On("DOM_Keys", "DOMActorEnslave", [](Shim::Call& a_call) {
				auto*      actor = a_call.Arg<RE::Actor*>(0);
				const auto pose = a_call.Arg<std::string>(1);
				if (!actor || Registry::In(actor, "DOMBeingCaptured") || Registry::IsCaptive(actor) || !Capture::Refusal(actor).empty()) {
					return;
				}
				const bool tied = Registry::Rank(actor, "DOMActionTied") > 0;
				if (tied) {
					Override(actor, "DOMBeTiedOrWait", false);
				} else {
					Anim(actor, "IdleForceDefaultState");
					Override(actor, "DOMFollowPlayerAndWait", false);
				}
				for (const char* faction : { "DOMActorExcludedFaction", "DOMActorExcludedDialogue", "DOMActionWaiting", "DOMActionFollowing" }) {
					Registry::Remove(actor, faction);
				}
				if (Registry::Rank(actor, "DOMTrainSubmission") < 1) {
					Registry::SetRank(actor, "DOMTrainSubmission", 1);
				}
				Bind(actor);
				if (!Enslave(actor, Capture::How::Trusting)) {
					return;
				}
				auto* person = Registry::Find(actor);
				if (tied) {
					if (person) {
						person->pose = kTiedPose;
					}
					TieUp(actor, "gave itself up while tied");
				} else if (person && !pose.empty()) {
					person->pose = pose;
					Anim(actor, pose);
				}
			});
			Shim::On("DOM_Core", "NPCStartAbduction", [](Shim::Call& a_call) {
				if (auto* actor = a_call.Arg<RE::Actor*>(0)) {
					Registry::Remove(actor, "DOMActionFollowing");
					Registry::Remove(actor, "DOMActionWaiting");
					Override(actor, "DOMFollowPlayerAndWait", false);
					Capture::Try(actor);
				}
			});
			// blindfold on / off (DOM_Keys.DOMDoEquipBlindfold / DOMDoRemoveBlindfold) are Devices.cpp's
			// the activation perk and the abduction spell reach the same capture as the key
			Shim::On("DOM_Keys", "DOMActorAbduction", [](Shim::Call& a_call) {
				auto* actor = a_call.Arg<RE::Actor*>(0);
				Capture::Try(actor);
				ReturnSlaveScript(a_call, actor);  // set when the capture finished in this frame (no struggle)
			});
			// DOM_Keys.TieupActorAbduction (10753): an NPC tied up as a stranger is enslaved as it is, staying tied
			Shim::On("DOM_Keys", "TieupActorAbduction", [](Shim::Call& a_call) { EnslaveTied(a_call.Arg<RE::Actor*>(0)); });
		}
	}

	void Install()
	{
		// a missing form here means a different Diary of Mine version: say so once, at start-up
		int missing = 0;
		for (const char* name : { "DOMActorFaction", "DOMPlayerSlaveFaction", "DOMActionWaiting", "DOMActionFollowing", "DOMActionFleeing", "DOMActionTied",
				 "DOMFollowMode", "DOMWaitMode", "DOMMoodJustCaptured", "DOMMoodAfraid", "DOMBeingCaptured", "DOMIdleNotAllowed", "DOMHasRestrains", "DOMCuffsRope" }) {
			if (!Forms::Find(name)) {
				++missing;
			}
		}
		// DOM_MCM OnOptionSelect 5582-5589: the perk is added or removed at once, not at the next load
		for (const char* key : { "HasWakeUpPerk", "HasAbductionPerk" }) {
			Settings::OnChange(key, [] { OnGame(); });
		}
		const auto slots = Forms::PropAliasIDs(kManager, "actorAliases");
		logger::info("captivity: {} slave slot(s) in {}, {} required form(s) missing", slots.size(), Forms::Home(kManager) ? "DOM02Topic" : "NO QUEST", missing);
	}

	// ------------------------------------------------------------------------------------------- public orders
	void SetGag(RE::Actor* a_actor, bool a_on)
	{
		if (!a_actor) {
			return;
		}
		if (a_on) {
			Wear(a_actor, Gag());
		} else {
			TakeOff(a_actor, Gag());
		}
		if (Registry::IsCaptive(a_actor)) {
			if (a_on) {
				Registry::SetRank(a_actor, "DOMHasMouthGag", 1);
				Diary::NotifyEquipGag(a_actor);  // A 6553
			} else {
				Registry::Remove(a_actor, "DOMHasMouthGag");
			}
		}
	}

	void SetBlindfold(RE::Actor* a_actor, bool a_on)
	{
		if (!a_actor) {
			return;
		}
		if (a_on) {
			Wear(a_actor, Blindfold());
			Registry::SetRank(a_actor, "DOMHasBlindfold", 1);
			if (Registry::IsCaptive(a_actor)) {
				Diary::NotifyEquipBlindfold(a_actor);  // A 6578
			}
		} else {
			TakeOff(a_actor, Blindfold());
			Registry::Remove(a_actor, "DOMHasBlindfold");
		}
	}

	void SetCuffs(RE::Actor* a_actor, bool a_on)
	{
		if (!a_actor) {
			return;
		}
		auto* person = Registry::Find(a_actor);
		const bool captive = person && (person->Is(Registry::kCaptive) || person->Is(Registry::kSlaver));
		if (a_on) {
			Wear(a_actor, Cuffs());
			// as SetBehaviour (4.3): cuffed but walking = hands behind the back; a held captive keeps its pose
			if (captive && !Held(person->behaviour) && !Registry::In(a_actor, "DOMHasCuffsBack")) {
				Registry::SetRank(a_actor, "DOMHasCuffsBack", 1);
				Anim(a_actor, "offsetBoundStandingStartBack");
			}
		} else {
			TakeOff(a_actor, Cuffs(), RE::PlayerCharacter::GetSingleton());  // the panel: the player takes them off
			if (Registry::In(a_actor, "DOMHasCuffsBack")) {
				Registry::Remove(a_actor, "DOMHasCuffsBack");
				if (!captive || !Held(person->behaviour)) {
					Anim(a_actor, "OffsetStop");
				}
			}
		}
		a_actor->EvaluatePackage();
		logger::info("captivity: {} {:08X} cuffs {}", a_actor->GetDisplayFullName(), a_actor->GetFormID(), a_on ? "on" : "off");
	}

	bool HasCuffs(RE::Actor* a_actor) { return Worn(a_actor, Cuffs()); }

	bool IsRestraintItem(const RE::TESForm* a_form)
	{
		return a_form && (a_form == Cuffs() || a_form == Gag() || a_form == Blindfold());
	}

	void SetFollowMode(RE::Actor* a_actor, int a_mode)
	{
		if (Registry::IsCaptive(a_actor) || Registry::IsSlaver(a_actor)) {
			Registry::SetRank(a_actor, "DOMFollowMode", std::clamp(a_mode, 0, 3));
			a_actor->EvaluatePackage();
		}
	}

	void SetWaitMode(RE::Actor* a_actor, int a_mode)
	{
		if (Registry::IsCaptive(a_actor) || Registry::IsSlaver(a_actor)) {
			Registry::SetRank(a_actor, "DOMWaitMode", std::clamp(a_mode, 0, 5));
			a_actor->EvaluatePackage();
		}
	}

	void OpenInventory(RE::Actor* a_actor)
	{
		if (a_actor) {
			Pap(a_actor, "OpenInventory", true);
		}
	}

	void Restrain(RE::Actor* a_actor, std::string_view a_poseList, int a_index, bool a_chained)
	{
		auto* person = Registry::Find(a_actor);
		if (a_actor && person && (person->Is(Registry::kCaptive) || person->Is(Registry::kSlaver))) {  // as TieUp (A 6834 EnterRestrained)
			person->pose = PoseAt(a_poseList, a_index);
			SetBehaviour(a_actor, a_chained ? Behaviour::Chained : Behaviour::Restrained, "order: restrain");
		}
	}

	void TieStranger(RE::Actor* a_actor, bool a_gag) { NpcTieUp(a_actor, a_gag); }

	void UntieStranger(RE::Actor* a_actor, bool a_callForHelp) { NpcUntie(a_actor, RE::PlayerCharacter::GetSingleton(), a_callForHelp); }

	bool EnslaveTied(RE::Actor* a_actor)
	{
		if (!a_actor || Registry::IsCaptive(a_actor) || !Capture::Refusal(a_actor).empty()) {
			return false;
		}
		Override(a_actor, "DOMBeTiedOrWait", false);
		Bind(a_actor);
		if (!Enslave(a_actor, Capture::How::ByForce)) {
			return false;
		}
		if (auto* person = Registry::Find(a_actor)) {
			person->pose = kTiedPose;
		}
		TieUp(a_actor, "tied up, then abducted");
		return true;
	}

	void SetExtension(const Extension& a_extension) { g_ext = a_extension; }

	bool AnimationAllowed(RE::Actor* a_actor, std::string_view a_event)
	{
		// one owner (18.12): an actor Acheron has defeated plays Acheron's bleedout; CoD's poses (re-sent every 3 s to a
		// cowering slave) and scenes would stand it up inside Acheron's defeat
		if (Knockout::IsDefeated(a_actor)) {
			return false;
		}
		return !g_animationVeto || g_animationVeto(a_actor, a_event);
	}

	void SetAnimationVeto(std::function<bool(RE::Actor*, std::string_view)> a_allowed) { g_animationVeto = std::move(a_allowed); }
}
