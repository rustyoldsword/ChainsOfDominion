#include "Interactions.h"

#include "Bathing.h"
#include "CoreLib.h"
#include "Mind.h"
#include "MindState.h"

#include "ActorAlias.h"
#include "Animator.h"
#include "Captivity.h"
#include "Clothes.h"
#include "Forms.h"
#include "Pah.h"
#include "PersonalityData.h"
#include "Registry.h"
#include "Rest.h"
#include "Settings.h"
#include "Sex.h"
#include "Shim.h"

#include <nlohmann/json.hpp>
#include <numeric>

// Diary of Mine 8.5.6f: the DOM_Actor / DOM_Keys / DOM_Interactor / DOM_Core entry points of the mind's interactions
// and the DOM_Actor pieces the mind calls on the same alias (victim, CorrectBehaviour, behaviour modifier, hits).
// Contract: docs-mind2-contract.md section 3. The dialogue lines the alias starts (ChooseAnswer*) are not ported and
// only log (aa_ChooseAnswer). Main thread only.
namespace CoD::Interactions
{
	using Mind::Find;
	using MindT = Mind::Mind;

	namespace
	{
		bool  Same(std::string_view a, std::string_view b) { return Personality::Data::Same(a, b); }
		float RandomFloat() { return Mind::RandomFloat(); }

		// --- PunishmentTypes.json / PraisingTypes.json (DOM_Core 2023-2281) ----------------------------------------
		struct Type
		{
			std::string name, anim, animBounded, tat, tatBounded;
			std::string key, desc, text;  // the JSON key and the texts (DOM_Core's GetJSON*Type* getters, CoreLib.cpp)
		};
		std::vector<Type> g_punishTypes, g_praiseTypes;

		std::string Field(const nlohmann::json& a_entry, const char* a_field)
		{
			const auto it = a_entry.find(a_field);
			if (it == a_entry.end()) {
				return {};
			}
			if (it->is_string()) {
				return it->get<std::string>();
			}
			if (it->is_array() && !it->empty() && it->front().is_string()) {
				return it->front().get<std::string>();
			}
			return {};
		}

		std::vector<Type> ReadTypes(const wchar_t* a_file, const char* a_list)
		{
			std::vector<Type> out;
			try {
				std::ifstream in(std::filesystem::current_path() / L"Data" / L"SKSE" / L"Plugins" / L"StorageUtilData" / L"Diary Of Mine" / a_file);
				if (!in) {
					return out;
				}
				const auto doc = nlohmann::json::parse(in, nullptr, false, true);
				const auto it = doc.is_object() ? doc.find(a_list) : doc.end();
				if (!doc.is_object() || it == doc.end() || !it->is_object()) {
					return out;
				}
				for (const auto& [key, e] : it->items()) {  // JsonUtil.PathMembers: key order
					if (e.is_object()) {
						out.push_back({ Field(e, "name"), Field(e, "animation1"), Field(e, "animation2"), Field(e, "tat1"), Field(e, "tat2"), key, Field(e, "desc"),
							Field(e, "text") });
					}
				}
			} catch (const std::exception& e) {
				logger::error("interactions: {} could not be read ({})", std::filesystem::path(a_file).string(), e.what());
			}
			return out;
		}

		const Type* TypeByName(const std::vector<Type>& a_types, std::string_view a_name)  // GetJSON*TypeIndexByName: entry 0 when unknown
		{
			for (const auto& t : a_types) {
				if (Same(t.name, a_name)) {
					return &t;
				}
			}
			return a_types.empty() ? nullptr : &a_types.front();
		}

		// --- DOM_Actor state that is not the mind's (not saved, as DoM's Auto properties reset on a new alias) -----
		struct HitState
		{
			bool        whipped{ false }, slapped{ false }, caned{ false };  // A 12860-12862
			RE::FormID  painGiver{ 0 };                                      // A 3790
			float       prehitHealth{ 100.0f };                              // A 3789
			bool        primed{ false };                                     // prehitHealth taken from the actor
			bool        inCombat{ false };
		};
		std::unordered_map<RE::FormID, HitState> g_hits;
		RE::FormID                               g_victim{ 0 };  // DOM_Core.currentVictim

		HitState& Hits(RE::Actor* a_actor) { return g_hits[a_actor ? a_actor->GetFormID() : 0]; }

		MindT* Captive(RE::Actor* a_actor)
		{
			if (!a_actor || !Registry::IsCaptive(a_actor)) {
				return nullptr;
			}
			return Find(a_actor);
		}

		RE::Actor* Player() { return RE::PlayerCharacter::GetSingleton(); }

		// a DOM_Actor / DOM_Mind argument (an alias script object) -> the actor in that alias
		RE::Actor* ScriptActor(Shim::Call& a_call, std::size_t a_index)
		{
			auto& var = a_call.ArgVar(a_index);
			if (!var.IsObject()) {
				return nullptr;
			}
			auto object = var.GetObject();
			auto* policy = a_call.vm.GetObjectHandlePolicy();
			if (!object || !policy) {
				return nullptr;
			}
			auto* alias = static_cast<RE::BGSRefAlias*>(policy->GetObjectForHandle(RE::BGSRefAlias::VMTYPEID, object->GetHandle()));
			return alias ? alias->GetActorReference() : nullptr;
		}

		bool HasKeywordID(RE::TESForm* a_form, std::string_view a_editorID)
		{
			auto* kwForm = a_form ? a_form->As<RE::BGSKeywordForm>() : nullptr;
			auto* kw = RE::TESForm::LookupByEditorID<RE::BGSKeyword>(a_editorID);  // soft: a keyword of a mod that is not there is absent
			return kwForm && kw && kwForm->HasKeyword(kw);
		}

		// DOM_Equip.IsWeaponWhip 2084 / IsWeaponCane 2104 / IsWeaponSlap 2114 (PAH whips: no Paradise Halls here)
		bool IsWhip(RE::TESForm* a) { return HasKeywordID(a, "WeapMaterialLeather") || HasKeywordID(a, "WeapTypeWhip") || HasKeywordID(a, "WeapTypeWhipAA"); }
		bool IsCane(RE::TESForm* a) { return HasKeywordID(a, "WeapMaterialWood"); }
		bool IsSlap(RE::TESForm* a) { return HasKeywordID(a, "WeapTypeUnarmed"); }

		bool BusyTelling(RE::Actor* a_slave)  // DOM01.singleTellToggle && interact_is_busy: an interaction is still playing
		{
			return Settings::Bool("SingleTellToggle") && Animator::Busy(a_slave);
		}

		// a reaction line DoM's script says between two scenes (DOM_Actor.ChooseAnswer<which>, A 12534-12735) as a cue
		// of the paired scene (Animator::Cue); the actors are looked up again when it runs
		Animator::Cue AnswerCue(RE::Actor* a_slave, RE::Actor* a_abuser, const char* a_which, int a_at)
		{
			const auto slave = a_slave ? a_slave->GetHandle() : RE::ActorHandle{};
			const auto abuser = a_abuser ? a_abuser->GetHandle() : RE::ActorHandle{};
			return { a_at, [slave, abuser, which = std::string(a_which)] {
						if (auto s = slave.get()) {
							auto t = abuser.get();
							ActorAlias::Answer(s.get(), which, t.get());
						}
					} };
		}

		// --- the DOM_Actor functions ------------------------------------------------------------------------------
		// A 12935 StartPunishingByActor
		void PunishByActor(MindT& m, RE::Actor* a_abuser, const std::string& a_reason, const std::string& a_type)
		{
			if (m.StartPunishing(a_abuser, a_reason, a_type) && !m.IsObedient()) {
				m.aa_ChooseAnswer("What");
			}
		}

		// A 12958 EndPunishing
		void EndPunishingActor(MindT& m, RE::Actor* a_abuser, const std::string& a_type)
		{
			m.EndPunishing(a_abuser, a_type);
			m.aa_EndPunishmentState();
		}

		// A 12763 StartThreatening (the actor's part)
		void ThreatenActor(MindT& m, RE::Actor* a_abuser, const std::string& a_reason)
		{
			m.aa_ChooseAnswer(m.StartThreatening(a_abuser, a_reason) ? "Sorry" : "Bad");
			m.CheckAndRegisterKink(9, 1.0f);  // "being threatened"
		}

		// A 3781 HandlePunishmentOnHit
		void PunishmentOnHit(MindT& m, RE::Actor* a_abuser, RE::TESForm* a_source)
		{
			if (!m.whipping_active) {
				PunishByActor(m, a_abuser, "", "pain");  // StartWhipping
			}
			m.HandlePunishmentOnHit(a_abuser, a_source);
		}

		// A 3786 HandleHealthOnHit: the damage of this hit (whip / slap / cane strokes count 1)
		float HealthOnHit(RE::Actor* a_slave, RE::TESForm* a_source)
		{
			auto* av = a_slave->AsActorValueOwner();
			auto& h = Hits(a_slave);
			if (!h.primed && av) {
				// DoM bug, fixed: prehit_health started at 100 for everyone (A 3789), so the first hit of a plain weapon on
				// a slave with more than 100 health gave a negative damage and was not counted; it starts at her full health
				h.primed = true;
				h.prehitHealth = av->GetPermanentActorValue(RE::ActorValue::kHealth);
			}
			float       current = av ? av->GetActorValue(RE::ActorValue::kHealth) : 0.0f;
			float       damage;
			const auto  id = a_source ? a_source->GetFormID() : 0;
			if (a_source) {
				if (id != h.painGiver) {
					h.painGiver = id;
					h.whipped = IsWhip(a_source);
					h.slapped = !h.whipped && IsSlap(a_source);
					h.caned = !h.whipped && !h.slapped && IsCane(a_source);
					damage = (h.whipped || h.slapped || h.caned) ? 1.0f : h.prehitHealth - current;
				} else if (h.whipped || h.slapped || h.caned) {
					damage = 1.0f;
				} else {
					damage = h.prehitHealth - current;
				}
			} else {
				damage = h.prehitHealth - current;
			}
			h.prehitHealth = current;
			return damage;
		}

		// A 1750 HitIsHostile
		bool HitIsHostile(RE::TESForm* a_source, RE::TESForm* a_projectile)
		{
			auto* player = Player();
			if (!player || !player->IsInCombat()) {
				return false;
			}
			if (!a_source) {
				return a_projectile != nullptr;
			}
			if (HasKeywordID(a_source, "zbfWeaponPunishment") || HasKeywordID(a_source, "DOMPunisher")) {  // DOM_ZAZ.IsWeaponPunishment
				return false;
			}
			if (auto* weapon = a_source->As<RE::TESObjectWEAP>()) {
				return weapon->GetAttackDamage() > 2;  // GetBaseDamage
			}
			auto* spell = a_source->As<RE::SpellItem>();
			if (!spell) {
				return true;
			}
			for (auto* effect : spell->effects) {
				if (effect && effect->baseEffect && effect->baseEffect->data.flags.any(RE::EffectSetting::EffectSettingData::Flag::kHostile)) {
					return true;
				}
			}
			return false;
		}

		// DOM_Core.IsAllowedToPunish 3274
		bool IsAllowedToPunish(RE::Actor* a_aggro)
		{
			if (Registry::In(a_aggro, "DOMPlayerSlaverFaction") || Registry::Rank(a_aggro, "DOMPlayerSlaveFaction") == 2) {
				return true;
			}
			// C 3282-3288 sHitToggle: a slave of the player - DoM's, Paradise Halls' (C 3284) or Home Sweet Home's house
			// slave (C 3286); the port tested DoM's only
			if (Settings::Bool("sHitToggle") &&
				(Registry::In(a_aggro, "DOMPlayerSlaveFaction") || Pah::IsPlayerSlave(a_aggro) || CoreLib::IsHshHouseSlave(a_aggro))) {
				return true;
			}
			auto* followers = Forms::Get<RE::TESFaction>("PlayerFollowerFaction");
			return Settings::Bool("fHitToggle") && followers && a_aggro->IsInFaction(followers);
		}

		// A 1791 OnHit
		void OnHit(RE::Actor* a_slave, RE::TESObjectREFR* a_aggressor, RE::TESForm* a_source, RE::TESForm* a_projectile)
		{
			auto* m = Captive(a_slave);
			if (!m || m->is_initializing) {
				return;
			}
			if (!m->is_slave() && !m->whipping_active) {
				return;
			}
			auto* abuser = a_aggressor ? a_aggressor->As<RE::Actor>() : nullptr;
			if (!abuser) {
				return;
			}
			if (!abuser->IsPlayerRef()) {  // a stranger hitting the player's slave
				const auto* person = Registry::Find(abuser);
				if (!Registry::In(abuser, "DOMActorFaction") && !abuser->IsPlayerTeammate() && !(person && person->Is(Registry::kCaptive))) {
					return;
				}
			}
			if (HasKeywordID(a_source, "MagicDamageWater") || HasKeywordID(a_projectile, "MagicDamageWater")) {
				if (!Bathing::IsBathing(a_slave)) {  // A 1815-1829: water cleans - the hose
					Bathing::InteractHose(a_slave, abuser);
				}
				return;
			}
			const float damage = HealthOnHit(a_slave, a_source);
			if (damage <= 0.0f) {
				return;
			}
			// A 3837 HandleAlarmOnHit: an alarmed (enemy) captive is subdued - no longer an enemy, calmed, trains combat and
			// goes back to the player or trainer. Only stopping the combat left her in DOMPlayerEnemyFaction and
			// running_away: she turned hostile again at once and could never be talked to (Skulvar, 16.12).
			// Deviation: also a captive hostile to the player for another reason (owner 18.12: a slave turned hostile by
			// its rank to the player was whipped again and again and never calmed) is subdued by the player's hit. Only
			// hostility to the player counts - a fighter in combat with someone else, or a slave fighting her rival, is
			// not (A 3839 tests DOMPlayerEnemyFaction only).
			bool alarmed = false;
			if (Registry::In(a_slave, "DOMPlayerEnemyFaction") || (abuser->IsPlayerRef() && a_slave->IsHostileToActor(abuser))) {
				alarmed = true;
				ActorAlias::Subdue(a_slave);
				m->TrainCombat(2.0f);
				m->aa_CorrectBehaviour(ActorAlias::Trainer(a_slave), 0, true);  // A 3856: EnterFollowPlayerOrTrainer
			}
			if (abuser->IsPlayerRef()) {
				if (!alarmed && !HitIsHostile(a_source, a_projectile)) {
					m->aa_SetAsVictim(1);
					m->whipping_by_trainer = false;
					PunishmentOnHit(*m, abuser, a_source);
					m->aa_CorrectBehaviour(abuser, m->whipping_reason, true);
				}
			} else {
				if (a_slave->IsHostileToActor(abuser)) {
					Forms::StopCombatAlarm(a_slave);
				}
				if (!alarmed && IsAllowedToPunish(abuser)) {
					PunishmentOnHit(*m, abuser, a_source);
					m->aa_CorrectBehaviour(abuser, m->whipping_reason, true);
				}
			}
		}

		// A 12847 StartSlapping (DOMMagicSlapHit): only once until the punishment is over
		void StartSlapping(MindT& m)
		{
			auto& h = Hits(m.akRef);
			if (h.slapped) {
				return;
			}
			h.whipped = false;
			h.slapped = true;
			h.caned = false;
			if (RandomFloat() > m.MOD_Humility()) {
				return;
			}
			// A 12876-12905: a slave who poses (reason 15 "didnt pose") or masturbates (reason 20 "refusing to masturbate")
			// on order holds still when trained or warned; else she moves away from the slap and earns the reason
			const auto held = [&m](int a_reason, const char* a_move) {
				if (RandomFloat() * 100.0f < m.pose_training()) {  // A 12877 / 12893
					ActorAlias::ChooseYellPain(m.akRef);
					return;
				}
				if (!m.HasNextPunishmentReason(a_reason) && m.WillObeyBecauseWarned(a_reason) > 0) {  // A 12881 / 12897
					ActorAlias::ChooseYellPain(m.akRef);
					m.SendNotificationEmotion(m.name + " quivers from " + m.GetOwnerPossessive() + " slap but remembers " + m.GetOwnerPossessive() + " warning");
					return;
				}
				ActorAlias::ChooseYellPain(m.akRef);  // A 12886 / 12902
				// A 12887 / 12903 mind.IsPunishingFor (M 19332): whipping_reason or current_punishment_reason
				if (!m.HasNextPunishmentReason(a_reason) && (m.whipping_reason == a_reason || m.current_punishment_reason == a_reason)) {
					m.aa_Anim_Stagger();
					m.SetNextPunishmentReasonOnceMessage(a_reason, std::string(a_move) + m.GetOwnerPossessive() + " slap");
				}
			};
			if (m.aa_is_behaviour_pose()) {  // A 12876
				held(15, "couldn't help but moved trying to avoid ");  // "didnt pose" (DoM's wording)
				return;
			}
			if (ActorAlias::IsMasturbating(m.akRef)) {  // A 12892 is_behaviour_masturbate
				held(20, "couldn't help but move trying to avoid ");  // "refusing to masturbate"
				return;
			}
			if (RandomFloat() * 100.0f > m.pose_training()) {  // A 12909
				m.aa_Anim_Stagger();
			}
			ActorAlias::ChooseYellPain(m.akRef);  // A 12912
		}

		// A 12822 StartPromising (the actor's part): a free NPC only takes promises of rapture and money
		void PromiseActor(MindT& m, RE::Actor* a_abuser, const std::string& a_oath)
		{
			if (BusyTelling(m.akRef)) {
				return;
			}
			if (!m.is_slave() && !Same(a_oath, "rapture") && !Same(a_oath, "money")) {
				return;
			}
			if (m.StartPromising(a_abuser, a_oath)) {
				m.aa_ChooseAnswer("NewPromise");
			}
		}

		void ScoldActor(MindT& m, RE::Actor* a_abuser, const std::string& a_reason)  // A 12918
		{
			if (BusyTelling(m.akRef)) {
				return;
			}
			if (m.StartScolding(a_abuser, a_reason)) {
				m.aa_ChooseAnswer("Sorry");
				m.CheckAndRegisterKink(4, 0.25f);  // "being scolded"
			} else {
				m.aa_ChooseAnswer("Bad");
			}
		}

		// A 17090 Interact_Punish
		// a_tag: the sex tags of a "rape" punishment (the act and the kinky choices of the sex wheels)
		void PunishActor(MindT& m, RE::Actor* a_abuser, std::string a_reason, std::string a_key, const std::string& a_tag = {})
		{
			if (a_key.empty()) {
				a_key = MindT::core_text("DefaultPunishmentType");
			}
			if (Same(a_key, "rape")) {
				// A 17097 / 12944. Port bug, fixed: the WithTag routes (Interact_PunishWithTag, StartPunishingWithTag,
				// StartPunishmentOn) dropped their tag, so the act chosen on the rape wheel never reached the scene
				Sex::AnimSexlab(m.akRef, a_abuser, a_tag, true, a_reason);
				return;
			}
			if (Same(a_key, "scold")) {
				ScoldActor(m, a_abuser, a_reason);
				return;
			}
			if (Same(a_key, "pain")) {
				PunishByActor(m, a_abuser, a_reason, a_key);
				return;
			}
			if (BusyTelling(m.akRef)) {
				return;
			}
			if (a_reason.empty()) {
				a_reason = "being disrespectful";
			}
			const auto* type = TypeByName(g_punishTypes, a_key);
			bool        bounded = false;
			std::string anim = type ? type->anim : std::string{};
			// A 17107 is_bounded (tied, cuffs, armbinder, yoke, any arm device: the shared getter): the bound variant when
			// the type has one, else the normal scene (R4)
			if (type && m.aa_is_bounded() && !type->animBounded.empty()) {
				anim = type->animBounded;
				bounded = true;
			}
			const std::string tat = type ? (bounded ? type->tatBounded : type->tat) : std::string{};
			PunishByActor(m, a_abuser, a_reason, a_key);
			m.aa_ChooseAnswer(m.IsDevoted() ? "Yes" : "What");
			// A 17140-17183: StartJSONAnimation (scene 0), the touch line, PlayJSONAnimation(1), then
			// PlayJSONAnimations(2, n-1) - every scene, with the slave's line between scenes 0 and 1 (it was not said)
			std::vector<int> order(static_cast<std::size_t>(std::max(0, Animator::SceneCount(anim))));
			std::iota(order.begin(), order.end(), 0);
			const char* touch = Same(tat, "choke") ? "TouchNeck" : Same(tat, "spank") ? "TouchButt" : Same(tat, "slap face") ? "TouchBegin" :
			                    Same(tat, "slap boobs")                       ? "TouchBreast" : "Sorry";  // A 17150-17165 ChooseAnswer*
			Animator::PlayScenes(m.akRef, a_abuser, anim, bounded, std::move(order), 0.0f, { AnswerCue(m.akRef, a_abuser, touch, 1) });
			// Deviation: the marks (TryApplyChoke / Spank / Slap / SlapBoobs, A 17150-17163) go on when the scene starts, not
			// after its first scene; the punishment state, kinks and threat below are set at once as well (a load during the
			// scene must not leave her punished forever)
			if (!tat.empty()) {
				Marks::Apply(m.akRef, tat);  // TryApplyChoke / TryApplySpank / TryApplySlap / TryApplySlapBoobs (ActorMarks.cpp)
			}
			EndPunishingActor(m, a_abuser, a_key);
			if (Same(a_key, "public humiliation")) {
				m.CheckAndRegisterKink(5, 0.5f);  // "being publicly humiliated"
				ThreatenActor(m, a_abuser, a_reason);
			}
			if (Same(tat, "choke")) {
				m.CheckAndRegisterKink(6, 0.5f);  // "being choked"
				if (!Same(a_key, "public humiliation")) {
					ThreatenActor(m, a_abuser, a_reason);
				}
			} else if (Same(tat, "spank")) {
				m.CheckAndRegisterKink(3, 0.5f);  // "being spanked"
			} else if (Same(tat, "slap face")) {
				m.CheckAndRegisterKink(38, 0.5f);  // "being slapped on the face"
			} else if (Same(tat, "slap boobs")) {
				m.CheckAndRegisterKink(39, 0.5f);  // "being slapped on the tits"
			}
			m.MakeSadFor(5.0f);
		}

		// A 17026 Interact_Praise
		void PraiseActor(MindT& m, RE::Actor* a_abuser, const std::string& a_reason, std::string a_key)
		{
			if (a_key.empty()) {
				a_key = MindT::core_text("DefaultPraiseType");
			}
			if (!Same(a_key, "tell") && BusyTelling(m.akRef)) {
				return;
			}
			const bool is_success = m.StartPraising(a_abuser, a_reason, a_key);
			if (Same(a_key, "tell")) {
				if (is_success) {
					m.aa_ChooseAnswer("Thanks");
					m.CheckAndRegisterKink(14, 0.25f);  // "being called a good girl"
				} else {
					m.aa_ChooseAnswer("Bad");
				}
				return;
			}
			const auto* type = TypeByName(g_praiseTypes, a_key);
			bool        bounded = false;
			std::string anim = type ? type->anim : std::string{};
			// A 17047 is_bounded: the bound variant when the type has one, else the normal scene (R4). DoM bug, fixed:
			// Interact_Praise did not pass do_bounded to StartJSONAnimation (A 17058), so a tied slave never played the
			// bound variant chosen for her - only the partner's half would have run
			if (type && m.aa_is_bounded() && !type->animBounded.empty()) {
				anim = type->animBounded;
				bounded = true;
			}
			// A 17058-17085: scene 0 (StartJSONAnimation), then success: PlayJSONAnimation(2), the touch line,
			// PlayJSONAnimations(3, n-1); a refusal: PlayJSONAnimation(1) and "Bad". Scene 1 is the refusal: the port played
			// it inside every successful praise (R5, 19.12)
			std::vector<int> order{ 0 };
			if (is_success) {
				for (int i = 2; i < Animator::SceneCount(anim); ++i) {
					order.push_back(i);
				}
			} else {
				order.push_back(1);
			}
			// the line after the second scene played (position 2 of the order; past the end = when the scene ends)
			const char* line = !is_success ? "Bad" : Same(a_key, "grope ass") ? "TouchButt" : "TouchBegin";
			Animator::PlayScenes(m.akRef, a_abuser, anim, bounded, std::move(order), 0.0f, { AnswerCue(m.akRef, a_abuser, line, 2) });
			if (!is_success) {
				return;
			}
			// the kinks DoM registers with the line (A 17062-17080) are registered at once (mind state, not timing)
			if (Same(a_key, "grope ass")) {
				m.CheckAndRegisterKink(79, 0.5f);  // "being groped"
			} else if (Same(a_key, "hold chin")) {
				m.CheckAndRegisterKink(76, 0.5f);  // "being held by the chin"
			} else if (Same(a_key, "pat cheek")) {
				m.CheckAndRegisterKink(77, 0.5f);  // "being patted on the cheek"
			} else if (Same(a_key, "pat head")) {
				m.CheckAndRegisterKink(78, 0.5f);  // "being patted on the head"
			} else if (Personality::Data::Contains(a_key, "kiss")) {
				m.CheckAndRegisterKink(30, 0.5f);  // "being kissed"
			}
		}

		void FlatterActor(MindT& m, RE::Actor* a_abuser, std::string a_type)  // A 12742 / 12759
		{
			if (BusyTelling(m.akRef)) {
				return;
			}
			if (a_type.empty()) {
				a_type = m.GetBestFlatter();
			}
			if (m.StartFlatteringWith(a_abuser, a_type)) {
				m.aa_ChooseAnswer("Thanks");
				if (Same(a_type, "dirty") || Same(a_type, "sexy")) {
					m.CheckAndRegisterKink(8, 0.5f);  // "being talked dirty"
				}
			} else {
				m.aa_ChooseAnswer("Bad");
			}
		}

		void InsultActor(MindT& m, RE::Actor* a_abuser, std::string a_type)  // A 12773 / 12790
		{
			if (BusyTelling(m.akRef)) {
				return;
			}
			if (a_type.empty()) {
				a_type = m.GetBestInsult();
			}
			if (m.StartInsultingWith(a_abuser, a_type)) {
				m.aa_ChooseAnswer("Sorry");
				m.CheckAndRegisterKink(7, 0.5f);  // "being insulted"
			} else {
				m.aa_ChooseAnswer("Bad");
			}
		}

		void ComfortActor(MindT& m, RE::Actor* a_abuser, const std::string& a_type)  // A 12804
		{
			if (BusyTelling(m.akRef)) {
				return;
			}
			switch (m.StartComfortingWith(a_abuser, a_type)) {
			case 0:
				m.aa_ChooseAnswer("Bad");  // not responsive
				break;
			case 1:
				m.aa_ChooseAnswer("Sorry");  // feels sorry
				break;
			case 2:
				m.aa_ChooseAnswer("Thanks");  // thankful
				break;
			default:
				m.aa_ChooseAnswer("What");
				break;
			}
		}

		void SetRespectful(MindT& m, RE::Actor* a_abuser, bool a_on)  // A SetShouldBeRespectful / UnsetShouldBeRespectful
		{
			if (a_on) {
				const float x = m.respect_training() + m.submission();
				const bool  choose_not = !m.WillObey(13, -31, 5, 1.0f, false) && RandomFloat() * 100.0f > x;
				if (choose_not) {
					m.aa_ChooseAnswer("No");
					m.SendNotificationOrderMaster(m.name + " doesn't feel like calling " + m.GetOwnerObjective() + " ", "");
					m.SetNextPunishmentReasonSilent(13);  // "being disrespectful"
					m.aa_Anim_AggressiveGesture();
					logger::info("mind: {} {:08X} refuses to be respectful", m.name, m.ref);
					return;
				}
				m.SendNotificationOrderMaster(m.name + " will now call " + m.GetOwnerObjective() + " ", "");
				m.aa_ChooseAnswer("Yes");
				m.set_should_be_respectful(true);
			} else {
				m.aa_ChooseAnswer(m.IsObedient() ? "Thanks" : "What");
				m.SendNotificationOrderMaster(m.name + " doesn't have to call " + m.GetOwnerObjective() + " ", "");
				m.set_should_be_respectful(false);
			}
			logger::info("mind: {} {:08X} respectful order: {}", m.name, m.ref, a_on);
			(void)a_abuser;
		}

		void SetWalkOnFour(MindT& m, RE::Actor* a_abuser, bool a_on)  // A SetShouldWalkOnFour / UnsetShouldWalkOnFour
		{
			if (a_on) {
				const float x = m.submission() + m.humiliation();
				const bool  choose_not = !m.WillObey(32, -13, 2, 1.0f, false) && RandomFloat() * 100.0f > x;
				if (choose_not) {
					m.aa_ChooseAnswer("No");
					m.SendNotificationOrder(m.name + " doesn't feel like walking like a dog");
					m.SetNextPunishmentReasonSilent(32);  // "not walking on four"
					m.aa_Anim_AggressiveGesture();
					logger::info("mind: {} {:08X} refuses to walk on all fours", m.name, m.ref);
					return;
				}
				m.SendNotificationOrder(m.name + " will now walk on four like a good pet");
				m.aa_ChooseAnswer("Yes");
				Captivity::SetCuffs(m.akRef, false);  // ExitCuffed
				m.set_should_walk_on_four(true);
			} else {
				m.aa_ChooseAnswer(m.IsObedient() ? "Thanks" : "What");
				m.SendNotificationOrder(m.name + " doesn't have to walk like a dog anymore");
				m.set_should_walk_on_four(false);
			}
			logger::info("mind: {} {:08X} walk on all fours order: {}", m.name, m.ref, a_on);
			(void)a_abuser;
		}

		// DOM_Core DOMInfoTraitsMod 4106 / DOMInfoTrainingMod 4118 for a captive; an NPC without a mind goes to
		// CoreLib's DOMInfoNPCTraitsAdjust / DOMInfoNPCTrainingAdjust (C 4128 / 4390) with DoM's relationship cap a_rel
		void ChatTraits(RE::Actor* a_target, RE::TESFaction* a_control, int a_trait, float a_base, int a_rel = 3)
		{
			auto* m = Captive(a_target);
			if (!m) {
				CoreLib::ChatNpcTraits(a_target, a_control, a_trait, a_base, a_rel);
				return;
			}
			if (Settings::Bool("StaticTraitsChat")) {
				m->StartChattingFeelings(Player(), a_control, a_trait, a_base);
			} else {
				m->StartChattingPersonality(Player(), a_control, a_trait, a_base);
			}
		}

		void ChatFeelings(RE::Actor* a_target, RE::TESFaction* a_control, int a_stat, float a_base, int a_rel = 3)
		{
			auto* m = Captive(a_target);
			if (!m) {
				CoreLib::ChatNpcTraining(a_target, a_control, a_stat, a_base, a_rel);
				return;
			}
			m->StartChattingFeelings(Player(), a_control, a_stat, a_base);
		}

		RE::TESFaction* Faction(const char* a_editorID) { return Forms::Get<RE::TESFaction>(a_editorID); }

		// the two-trait chats keep the control rank of the first adjustment (DOMInfoNPCTraits2..4, DOMInfoNPCMods1/2)
		template <class F>
		void KeepRank(RE::Actor* a_target, RE::TESFaction* a_control, F&& a_second)
		{
			const int rank = Registry::Rank(a_target, a_control);
			a_second();
			if (rank >= 0) {
				Registry::SetRank(a_target, a_control, rank);
			}
		}
	}

	// =============================================================================================== public API
	std::vector<JsonType> JsonTypes(bool a_punish)  // the table this file read at Install, for DOM_Core's getters
	{
		std::vector<JsonType> out;
		for (const auto& t : a_punish ? g_punishTypes : g_praiseTypes) {
			out.push_back({ t.key, t.name, t.desc, t.text, t.anim, t.animBounded, t.tat, t.tatBounded });
		}
		return out;
	}

	void Punish(RE::Actor* a_slave, RE::Actor* a_abuser, const std::string& a_reason, const std::string& a_type, const std::string& a_tag)
	{
		if (auto* m = Captive(a_slave)) {
			PunishActor(*m, a_abuser ? a_abuser : Player(), a_reason, a_type, a_tag);
		}
	}

	void Praise(RE::Actor* a_slave, RE::Actor* a_abuser, const std::string& a_reason, const std::string& a_type)
	{
		if (auto* m = Captive(a_slave)) {
			PraiseActor(*m, a_abuser ? a_abuser : Player(), a_reason, a_type);
		}
	}

	void Scold(RE::Actor* a_slave, RE::Actor* a_abuser, const std::string& a_reason)
	{
		if (auto* m = Captive(a_slave)) {
			ScoldActor(*m, a_abuser ? a_abuser : Player(), a_reason);
		}
	}

	void Threaten(RE::Actor* a_slave, RE::Actor* a_abuser, const std::string& a_reason)
	{
		auto* m = Captive(a_slave);
		if (!m || BusyTelling(a_slave)) {
			return;
		}
		std::string reason = a_reason;
		if (reason.empty()) {  // the panel has no reason wheel: her next punishment reason, else "didnt obey"
			const int next = m->GetNextPunishmentReasonByIndex();
			reason = next > 0 ? MindT::core_GetJSONPunishmentReasonNameByIndex(next, m->actorSex) : "didnt obey";
		}
		ThreatenActor(*m, a_abuser ? a_abuser : Player(), reason);
	}

	void Comfort(RE::Actor* a_slave, RE::Actor* a_abuser, const std::string& a_type)
	{
		if (auto* m = Captive(a_slave)) {
			ComfortActor(*m, a_abuser ? a_abuser : Player(), a_type.empty() ? "care" : a_type);
		}
	}

	void Flatter(RE::Actor* a_slave, RE::Actor* a_abuser, const std::string& a_type)
	{
		if (auto* m = Captive(a_slave)) {
			FlatterActor(*m, a_abuser ? a_abuser : Player(), a_type);
		}
	}

	void Insult(RE::Actor* a_slave, RE::Actor* a_abuser, const std::string& a_type)
	{
		if (auto* m = Captive(a_slave)) {
			InsultActor(*m, a_abuser ? a_abuser : Player(), a_type);
		}
	}

	void Promise(RE::Actor* a_slave, RE::Actor* a_abuser, const std::string& a_oath)
	{
		if (auto* m = Captive(a_slave)) {
			const std::string oath = !a_oath.empty() ? a_oath : (m->promiseOath != "nothing" ? m->promiseOath : std::string("freedom"));
			PromiseActor(*m, a_abuser ? a_abuser : Player(), oath);
		}
	}

	void ToggleRespectful(RE::Actor* a_slave)  // K 4801 DOMDoBeRespectful
	{
		if (auto* m = Captive(a_slave)) {
			SetRespectful(*m, Player(), !m->should_be_respectful());
		}
	}

	void ToggleSilent(RE::Actor* a_slave)  // K 6834 DOMDoBeSilent
	{
		if (auto* m = Captive(a_slave)) {
			m->should_be_silent() ? m->UnsetShouldBeSilent() : m->SetShouldBeSilent();
		}
	}

	void ToggleFightForMe(RE::Actor* a_slave)  // K 8280 DOMDoFightForMe
	{
		if (auto* m = Captive(a_slave)) {
			m->should_fight_for_player() ? m->UnsetShouldFightForPlayer() : m->SetShouldFightForPlayer();
		}
	}

	void ToggleWalkOnFour(RE::Actor* a_slave)  // K 5018 DOMDoWalkOnFour
	{
		if (auto* m = Captive(a_slave)) {
			SetWalkOnFour(*m, Player(), !m->should_walk_on_four());
		}
	}

	void Install()
	{
		g_punishTypes = ReadTypes(L"PunishmentTypes.json", "punishmentTypes");
		g_praiseTypes = ReadTypes(L"PraisingTypes.json", "praiseTypes");
		logger::info("interactions: {} punishment type(s), {} praise type(s)", g_punishTypes.size(), g_praiseTypes.size());
	}

	void OnGame()
	{
		g_hits.clear();
		g_victim = 0;
	}

	void Define()
	{
		using C = Shim::Call;
		const auto A = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Actor", a_fn, std::move(a_handler)); };
		const auto self = [](C& c) { return Captive(c.SelfActor()); };

		// --- DOM_Actor: praise and punishments -----------------------------------------------------------------------
		A("StartPunishing", [self](C& c) {
			if (auto* m = self(c)) {
				PunishActor(*m, c.Arg<RE::Actor*>(0), c.Arg<std::string>(1), c.Arg<std::string>(2));
			}
		});
		A("Interact_Punish", [self](C& c) {
			if (auto* m = self(c)) {
				PunishActor(*m, c.Arg<RE::Actor*>(0), c.Arg<std::string>(1), c.Arg<std::string>(2));
			}
		});
		A("StartPunishingWithTag", [self](C& c) {  // A 12944: the tag only selects a sex scene
			if (auto* m = self(c)) {
				PunishActor(*m, c.Arg<RE::Actor*>(0), c.Arg<std::string>(1), c.Arg<std::string>(2), c.Arg<std::string>(3));
			}
		});
		A("StartPunishingByActor", [self](C& c) {
			if (auto* m = self(c)) {
				PunishByActor(*m, c.Arg<RE::Actor*>(0), c.Arg<std::string>(1), c.Arg<std::string>(2));
			}
		});
		A("EndPunishing", [self](C& c) {
			if (auto* m = self(c)) {
				EndPunishingActor(*m, c.Arg<RE::Actor*>(0), c.Arg<std::string>(1));
			}
		});
		A("StartWhipping", [self](C& c) {  // A 12966 (trainers are not ported)
			if (auto* m = self(c)) {
				PunishByActor(*m, c.Arg<RE::Actor*>(0), c.Arg<std::string>(1), "pain");
			}
		});
		A("EndWhipping", [self](C& c) {
			if (auto* m = self(c)) {
				EndPunishingActor(*m, c.Arg<RE::Actor*>(0), "pain");
			}
		});
		A("StartSlapping", [self](C& c) {
			if (auto* m = self(c)) {
				StartSlapping(*m);
			}
		});
		A("HandlePunishmentOnHit", [self](C& c) {
			if (auto* m = self(c)) {
				PunishmentOnHit(*m, c.Arg<RE::Actor*>(0), c.Arg<RE::TESForm*>(1));
			}
		});
		A("StartPraising", [self](C& c) {
			if (auto* m = self(c)) {
				PraiseActor(*m, c.Arg<RE::Actor*>(0), c.Arg<std::string>(1), c.Arg<std::string>(2));
			}
		});
		A("Interact_Praise", [self](C& c) {
			if (auto* m = self(c)) {
				PraiseActor(*m, c.Arg<RE::Actor*>(0), c.Arg<std::string>(1), c.Arg<std::string>(2));
			}
		});
		A("StartScolding", [self](C& c) {
			if (auto* m = self(c)) {
				ScoldActor(*m, c.Arg<RE::Actor*>(0), c.Arg<std::string>(1));
			}
		});
		A("StartThreatening", [self](C& c) {
			if (auto* m = self(c); m && !BusyTelling(m->akRef)) {
				ThreatenActor(*m, c.Arg<RE::Actor*>(0), c.Arg<std::string>(1));
			}
		});
		A("StartComfortingWith", [self](C& c) {
			if (auto* m = self(c)) {
				ComfortActor(*m, c.Arg<RE::Actor*>(0), c.Arg<std::string>(1));
			}
		});
		A("StartFlattering", [self](C& c) {
			if (auto* m = self(c)) {
				FlatterActor(*m, c.Arg<RE::Actor*>(0), "");
			}
		});
		A("StartFlatteringWith", [self](C& c) {
			if (auto* m = self(c)) {
				FlatterActor(*m, c.Arg<RE::Actor*>(0), c.Arg<std::string>(1));
			}
		});
		A("StartInsulting", [self](C& c) {
			if (auto* m = self(c)) {
				InsultActor(*m, c.Arg<RE::Actor*>(0), "");
			}
		});
		A("StartInsultingWith", [self](C& c) {
			if (auto* m = self(c)) {
				InsultActor(*m, c.Arg<RE::Actor*>(0), c.Arg<std::string>(1));
			}
		});
		A("StartPromising", [self](C& c) {
			if (auto* m = self(c)) {
				PromiseActor(*m, c.Arg<RE::Actor*>(0), c.Arg<std::string>(1));
			}
		});
		A("Alter_Pain", [self](C& c) {  // A 17619 (DOMMagicPainEffect)
			if (auto* m = self(c)) {
				const float amount = c.Arg<float>(0);
				m->IncreasePainForced(amount);
				if (amount > 0.0f) {
					m->SendNotificationAbuse(m->name + " shivers for a short while");
				} else if (amount < 0.0f) {
					m->SendNotificationAbuse(m->name + " doesn't feel so sensitive anymore");
				} else {
					m->SendNotificationAbuse("Lash spell has no effect on " + m->name);
				}
			}
		});

		// --- DOM_Actor: life style orders ----------------------------------------------------------------------------
		A("SetShouldBeRespectful", [self](C& c) {
			if (auto* m = self(c)) {
				SetRespectful(*m, c.Arg<RE::Actor*>(0), true);
			}
		});
		A("UnsetShouldBeRespectful", [self](C& c) {
			if (auto* m = self(c)) {
				SetRespectful(*m, c.Arg<RE::Actor*>(0), false);
			}
		});
		A("SetShouldWalkOnFour", [self](C& c) {
			if (auto* m = self(c)) {
				SetWalkOnFour(*m, c.Arg<RE::Actor*>(0), true);
			}
		});
		A("UnsetShouldWalkOnFour", [self](C& c) {
			if (auto* m = self(c)) {
				SetWalkOnFour(*m, c.Arg<RE::Actor*>(0), false);
			}
		});

		// --- DOM_Actor: the pieces the mind calls ----------------------------------------------------------------
		A("CorrectBehaviour", [self](C& c) {
			if (auto* m = self(c)) {
				m->aa_CorrectBehaviour(c.Arg<RE::Actor*>(0), c.Arg<std::int32_t>(1), c.Arg<bool>(2));
			}
		});
		A("GetBehaviourString", [self](C& c) {
			auto* m = self(c);
			c.Return(m ? m->aa_GetBehaviourString() : std::string{});
		});
		A("GetBehaviourModifier", [self](C& c) {
			auto* m = self(c);
			c.Return(m ? m->aa_GetBehaviourModifier() : 1.0f);
		});
		A("SetAsVictim", [self](C& c) {
			if (auto* m = self(c)) {
				m->aa_SetAsVictim(c.Arg<std::int32_t>(0));
			}
		});
		A("UnsetAsVictim", [self](C& c) {
			if (auto* m = self(c)) {
				m->aa_UnsetAsVictim();
			}
		});
		A("HandleWeatherOnUpdate", [self](C& c) {
			if (auto* m = self(c)) {
				m->aa_HandleWeatherOnUpdate();
			}
		});
		A("Anim_CoverSelf", [self](C& c) {
			auto* m = self(c);
			c.Return(m && m->aa_Anim_CoverSelf());
		});
		A("Anim_Shamed", [self](C& c) {
			auto* m = self(c);
			c.Return(m && m->aa_Anim_Shamed());
		});
		A("Anim_Shocked", [self](C& c) {
			auto* m = self(c);
			c.Return(m && m->aa_Anim_Shocked());
		});
		A("Anim_Stagger", [self](C& c) {
			if (auto* m = self(c)) {
				m->aa_Anim_Stagger();
			}
		});
		A("OnHit", [](C& c) {
			OnHit(c.SelfActor(), c.Arg<RE::TESObjectREFR*>(0), c.Arg<RE::TESForm*>(1), c.Arg<RE::TESForm*>(2));
		});
		A("OnCombatStateChanged", [self](C& c) {  // A 3723
			auto* m = self(c);
			auto* target = c.Arg<RE::Actor*>(0);
			const int status = c.Arg<std::int32_t>(1);
			if (!m) {
				return;
			}
			Hits(m->akRef).inCombat = status != 0;
			// DoM bug, fixed: DoM returned when the combat target was NOT the slave herself (`akTarget != akRef`), so
			// UpdateIsFighting never ran and a slave ordered to fight was never seen fighting; the slave's own target
			// counts, as the function's name says
			if (!target || target == m->akRef) {
				return;
			}
			auto* player = Player();
			if (player && m->akRef->IsHostileToActor(player)) {
				return;
			}
			m->UpdateIsFighting(target, status);
		});

		// --- DOM_Keys ------------------------------------------------------------------------------------------------
		const auto K = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Keys", a_fn, std::move(a_handler)); };
		K("DOMDoFlatter", [](C& c) { Flatter(c.Arg<RE::Actor*>(0), Player(), c.Arg<std::string>(1)); });
		K("DOMDoInsult", [](C& c) { Insult(c.Arg<RE::Actor*>(0), Player(), c.Arg<std::string>(1)); });
		K("DOMDoPraise", [](C& c) { Praise(c.Arg<RE::Actor*>(0), Player(), "", ""); });
		K("DOMDoPraisingTell", [](C& c) { Praise(c.Arg<RE::Actor*>(0), Player(), "", "tell"); });
		K("DOMDoScold", [](C& c) { Scold(c.Arg<RE::Actor*>(0), Player(), ""); });
		K("DOMDoBeRespectful", [](C& c) { ToggleRespectful(c.Arg<RE::Actor*>(0)); });
		K("DOMDoBeSilent", [](C& c) { ToggleSilent(c.Arg<RE::Actor*>(0)); });
		K("DOMDoFightForMe", [](C& c) { ToggleFightForMe(c.Arg<RE::Actor*>(0)); });
		K("DOMDoWalkOnFour", [](C& c) { ToggleWalkOnFour(c.Arg<RE::Actor*>(0)); });

		// --- DOM_Interactor (a captive target; an NPC target without a mind is not ported) ---------------------------
		const auto I = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Interactor", a_fn, std::move(a_handler)); };
		I("Interact_Punish", [](C& c) {
			auto* target = c.Arg<RE::Actor*>(0);
			if (!Captive(target)) {
				logger::info("interactions: Interact_Punish on {:08X}, an NPC without a mind, is not ported", target ? target->GetFormID() : 0);
				return;
			}
			Punish(target, c.Arg<RE::Actor*>(2), c.Arg<std::string>(4), c.Arg<std::string>(5));
		});
		I("Interact_PunishWithTag", [](C& c) {
			auto* target = c.Arg<RE::Actor*>(0);
			if (!Captive(target)) {
				logger::info("interactions: Interact_PunishWithTag on {:08X}, an NPC without a mind, is not ported", target ? target->GetFormID() : 0);
				return;
			}
			Punish(target, c.Arg<RE::Actor*>(2), c.Arg<std::string>(4), c.Arg<std::string>(5), c.Arg<std::string>(6));
		});
		I("Interact_Praise", [](C& c) {
			auto* target = c.Arg<RE::Actor*>(0);
			if (!Captive(target)) {
				logger::info("interactions: Interact_Praise on {:08X}, an NPC without a mind, is not ported", target ? target->GetFormID() : 0);
				return;
			}
			Praise(target, c.Arg<RE::Actor*>(2), c.Arg<std::string>(4), c.Arg<std::string>(5));
		});

		// --- DOM_Core: the chat dialogues, the victim, the skill modifiers ------------------------------------------
		const auto Co = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Core", a_fn, std::move(a_handler)); };
		Co("DOMInfoTraitsMod", [](C& c) {
			ChatTraits(c.Arg<RE::Actor*>(0), c.Arg<RE::TESFaction*>(1), c.Arg<std::int32_t>(2), c.Arg<float>(3), c.Arg<std::int32_t>(4));
		});
		Co("DOMInfoTraitsAdjust", [](C& c) {
			ChatTraits(c.Arg<RE::Actor*>(0), c.Arg<RE::TESFaction*>(1), c.Arg<std::int32_t>(2), c.Arg<float>(3), c.Arg<std::int32_t>(4));
		});
		Co("DOMInfoTrainingMod", [](C& c) {
			ChatFeelings(c.Arg<RE::Actor*>(0), c.Arg<RE::TESFaction*>(1), c.Arg<std::int32_t>(2), c.Arg<float>(3), c.Arg<std::int32_t>(4));
		});
		Co("DOMInfoTrainingAdjust", [](C& c) {
			ChatFeelings(c.Arg<RE::Actor*>(0), c.Arg<RE::TESFaction*>(1), c.Arg<std::int32_t>(2), c.Arg<float>(3), c.Arg<std::int32_t>(4));
		});
		// DOM_Core 4033-4104; the relationship caps (rel) as DoM passed them; SetMinRelationShip after Traits1 / Feelings1
		Co("DOMInfoNPCTraits1", [](C& c) {
			auto* target = c.Arg<RE::Actor*>(0);
			ChatTraits(target, Faction("DOMControlPersonalityDialogue1"), c.Arg<std::int32_t>(1), 5.0f, 2);
			CoreLib::SetMinRelationship(target);  // C 4035
		});
		for (const auto& [fn, faction, amount] : { std::tuple{ "DOMInfoNPCTraits2", "DOMControlPersonalityDialogue2", 4.0f },
				 std::tuple{ "DOMInfoNPCTraits3", "DOMControlPersonalityDialogue3", 6.0f }, std::tuple{ "DOMInfoNPCTraits4", "DOMControlPersonalityDialogue4", 8.0f } }) {
			const char* f = faction;
			const float a = amount;
			const bool  two = std::string_view(fn) == "DOMInfoNPCTraits2";  // C 4038: rel 3 then 2; C 4045 / 4053: max then 3
			Co(fn, [f, a, two](C& c) {
				auto* target = c.Arg<RE::Actor*>(0);
				auto* control = Faction(f);
				ChatTraits(target, control, c.Arg<std::int32_t>(1), a, two ? 3 : CoreLib::GetMaxRelationship(target));
				KeepRank(target, control, [&] { ChatTraits(target, control, c.Arg<std::int32_t>(2), a, two ? 2 : 3); });
			});
		}
		for (const auto& [fn, faction, amount] : { std::tuple{ "DOMInfoNPCFeelings1", "DOMControlFeelingsDialogue1", 8.0f },
				 std::tuple{ "DOMInfoNPCFeelings2", "DOMControlFeelingsDialogue2", 10.0f }, std::tuple{ "DOMInfoNPCFeelings3", "DOMControlFeelingsDialogue3", 12.0f },
				 std::tuple{ "DOMInfoNPCFeelings4", "DOMControlFeelingsDialogue4", 14.0f } }) {
			const char* f = faction;
			const float a = amount;
			const int   rel = std::string_view(fn) == "DOMInfoNPCFeelings1" ? 2 : std::string_view(fn) == "DOMInfoNPCFeelings2" ? 3 : -1;  // -1: max (C 4070 / 4075)
			Co(fn, [f, a, rel](C& c) {
				auto* target = c.Arg<RE::Actor*>(0);
				ChatFeelings(target, Faction(f), c.Arg<std::int32_t>(1), a, rel >= 0 ? rel : CoreLib::GetMaxRelationship(target));
				if (rel == 2) {
					CoreLib::SetMinRelationship(target);  // C 4063 (DOMInfoNPCFeelings1)
				}
			});
		}
		for (const auto& [fn, faction, feelings, traits] : { std::tuple{ "DOMInfoNPCMods1", "DOMControlModifiersDialogue1", 10.0f, 6.0f },
				 std::tuple{ "DOMInfoNPCMods2", "DOMControlModifiersDialogue2", 12.0f, 8.0f } }) {
			const char* f = faction;
			const float fa = feelings;
			const float ta = traits;
			Co(fn, [f, fa, ta](C& c) {
				auto* target = c.Arg<RE::Actor*>(0);
				auto* control = Faction(f);
				int   trait = c.Arg<std::int32_t>(1);
				trait = trait < 0 ? -2 : trait + 6;
				ChatFeelings(target, control, trait, fa, CoreLib::GetMaxRelationship(target));  // C 4086 / 4099
				KeepRank(target, control, [&] { ChatTraits(target, control, trait, ta, 3); });
			});
		}
		Co("SetAsVictim", [](C& c) {
			if (auto* m = Captive(ScriptActor(c, 0))) {
				m->aa_SetAsVictim(c.Arg<std::int32_t>(1));
			}
		});
		Co("UnsetAsVictim", [](C& c) {
			if (auto* m = Captive(ScriptActor(c, 0))) {
				m->aa_UnsetAsVictim();
			}
		});
		Co("IsAllowedToPunish", [](C& c) {
			auto* a = c.Arg<RE::Actor*>(0);
			c.Return(a && IsAllowedToPunish(a));
		});
		Co("GetTrainingSpeed", [](C& c) { c.Return(MindT::core_GetTrainingSpeed(c.Arg<RE::Actor*>(0))); });
		// the skill modifiers and training of any aggressor: answered by a mind (the player's, a captive's) or a faction
		static constexpr std::array<const char*, 6> skills{ "Enforcer", "Persuader", "Depraver", "Predator", "Slaver", "Deceiver" };
		for (int i = 0; i < 6; ++i) {
			const int skill = 12 + i;
			Co(std::format("Get{}Modifier", skills[static_cast<std::size_t>(i)]), [skill](C& c) {
				c.Return(Mind::SkillModifier(c.Arg<RE::Actor*>(0), skill));
			});
			Co(std::format("TrainSkill{}", skills[static_cast<std::size_t>(i)]), [skill](C& c) { Mind::TrainSkill(c.Arg<RE::Actor*>(0), skill, c.Arg<float>(1)); });
			// DOM_PlayerAlias 842-897: the player's own skills
			Shim::On("DOM_PlayerAlias", std::format("Get{}Modifier", skills[static_cast<std::size_t>(i)]),
				[skill](C& c) { c.Return(MindT::player_GetModifier(skill)); });
			Shim::On("DOM_PlayerAlias", std::format("GetSkill{}", skills[static_cast<std::size_t>(i)]),
				[skill](C& c) { c.Return(MindT::player_GetSkills()[static_cast<std::size_t>(skill - 12)]); });
			Shim::On("DOM_PlayerAlias", std::format("TrainSkill{}", skills[static_cast<std::size_t>(i)]),
				[skill](C& c) { MindT::player_TrainSkill(skill, c.Arg<float>(0)); });
		}
	}
}

// =================================================================================================== Mind members
// DOM_Actor pieces of the same alias that need the interaction state above
namespace CoD::Mind
{
	using Interactions::Hits;
	using Interactions::g_victim;

	bool Mind::aa_is_whipped() const { return akRef && Interactions::g_hits.contains(akRef->GetFormID()) && Hits(akRef).whipped; }
	bool Mind::aa_is_slapped() const { return akRef && Interactions::g_hits.contains(akRef->GetFormID()) && Hits(akRef).slapped; }
	bool Mind::aa_is_caned() const { return akRef && Interactions::g_hits.contains(akRef->GetFormID()) && Hits(akRef).caned; }

	void Mind::aa_EndPunishmentState()  // A 12961-12964
	{
		if (!akRef) {
			return;
		}
		auto& h = Hits(akRef);
		h.whipped = false;
		h.slapped = false;
		h.caned = false;
		h.painGiver = 0;
	}

	// DOM_Core.SetAsVictim 10462 (the family force-greet, the friends and the rival are not ported)
	void Mind::aa_SetAsVictim(int type)
	{
		g_victim = ref;
		if (is_player_actor() ? !core_bool("friendPlayerToggle") : !core_bool("friendToggle")) {
			return;
		}
		SetRank("DOMActorIsVictim", type);
	}

	void Mind::aa_UnsetAsVictim()  // DOM_Core.UnsetAsVictim 10528
	{
		if (g_victim == 0 || g_victim != ref) {
			return;
		}
		RemoveFaction("DOMActorIsVictim");
		g_victim = 0;
	}

	// A 18251 GetBehaviourString and the state overrides (tied 19932, chained 20081, restrained 20225, restrained in
	// furniture 20375, pose 19672 / 20504, masturbate 19765, jail 21753)
	std::string Mind::aa_GetBehaviourString() const
	{
		const auto* person = Registry::Find(akRef);
		switch (person ? person->behaviour : Registry::Behaviour::None) {
		case Registry::Behaviour::Tied:
			return "tied ";
		case Registry::Behaviour::Chained:
			return "chained ";
		case Registry::Behaviour::Restrained:
		case Registry::Behaviour::Caged:
			return "restrained ";
		case Registry::Behaviour::Pose:
			return "posing ";
		default:
			return "";
		}
	}

	float Mind::aa_GetBehaviourModifier() const
	{
		const auto* person = Registry::Find(akRef);
		switch (person ? person->behaviour : Registry::Behaviour::None) {
		case Registry::Behaviour::Tied:
			return 1.3f;  // rope cuffs (iron 1.4, steel 1.5 are not ported)
		case Registry::Behaviour::Chained:
			return 1.5f;
		case Registry::Behaviour::Restrained:
		case Registry::Behaviour::Caged:
			return 2.0f;  // restrained in furniture
		case Registry::Behaviour::Pose:
			return 1.2f;
		default:
			return 1.0f;
		}
	}

	bool Mind::aa_TrainFriends(int a_reason, std::string_view a_type, float a_amount)  // A 9908 (ActorFriends.cpp)
	{
		return Friends::TrainFriends(akRef, a_reason, a_type, a_amount);
	}

	void Mind::aa_HasChatWith() {}  // DOM_PlayerAlias.HasChatWith: jealous lovers nearby are not ported

	void Mind::aa_Anim_Stagger()  // A 8344
	{
		if (aa_canIdle()) {
			aa_PlayIdle("staggerStart");
		}
	}

	void Mind::aa_Anim_GetPlayerHug() { Rest::Hug(akRef, RE::PlayerCharacter::GetSingleton()); }  // A 8996 (ActorRoutes.cpp)

	// A 3925 HandleWeatherOnUpdate: a naked slave outside trains by the weather
	void Mind::aa_HandleWeatherOnUpdate()
	{
		if (!aa_is_naked() || !Is3DLoaded() || is_player_actor()) {
			return;
		}
		TrainForWeather(GetWeatherType());
	}

	// A 13470 CorrectBehaviour: what the slave does after being corrected for a reason
	void Mind::aa_CorrectBehaviour(RE::Actor* akAbuser, int reason, bool do_follow)
	{
		using B = Registry::Behaviour;
		const auto* person = Registry::Find(akRef);
		const B     behaviour = person ? person->behaviour : B::None;
		const bool  waiting = behaviour == B::Wait || behaviour == B::Sandbox || behaviour == B::Fleeing || behaviour == B::RunAway;  // A 13480 (running_away: ActorAlias)
		// A 13531 / 13565 / 13572 / 13597: wait, wait_sandbox or running_away - DoM's own test, without the cowering
		const bool  stopped = behaviour == B::Wait || behaviour == B::Sandbox || behaviour == B::RunAway;
		if (do_follow && (reason == 25 || aa_is_running_away())) {
			if (waiting) {
				ActorAlias::EnterFollowPlayerOrTrainer(akRef);  // A 13482 (not plain Follow: she may have a trainer)
			}
			aa_ChooseAnswer("Sorry");
			if (reason == 25) {
				return;
			}
		}
		if (reason <= 0) {
			return;
		}
		switch (reason) {
		case 2:  // "covering self"
			if (!Clothes::Busy(akRef) && !aa_is_naked() && should_be_naked()) {
				if (RandomFloat() * 50.0f < humiliation()) {
					SetObedientTimer(10);
					Clothes::EquipNow(akRef, true, "covering self corrected");
					aa_ChooseAnswer("Sorry");
					SendNotificationAbuse(getName() + " hastily removes " + actorPossessive + " clothes");
				} else {
					aa_ChooseAnswer("Bad");
					if (whipping_reason == 2 || current_punishment_reason == 2) {  // punished for it now: adding it again would not hold
						correct_cover_self = false;
					} else {
						SetNextPunishmentReasonSilent(2);
					}
				}
			}
			break;
		case 10:  // "being a bad maid"
			if (RandomFloat() * 50.0f < submission()) {
				aa_ChooseAnswer("Sorry");
				SetObedientTimer(10);
				if (stopped) {  // A 13531: she goes back to sweeping
					ActorAlias::WorkOrder(akRef, 0);  // EnterSweep
				}
			} else {
				aa_ChooseAnswer("Bad");
				SetNextPunishmentReasonSilent(10);
			}
			break;
		case 11:  // "being jealous"
			if (RandomFloat() < MOD_Authority() && (!IsAngry() || RecoverFrom())) {
				aa_ChooseAnswer("Sorry");
			}
			break;
		case 12:  // "being angry"
			if (RandomFloat() < MOD_Authority()) {
				if (!IsAngry() || RecoverFrom()) {
					aa_ChooseAnswer("Sorry");
				}
			} else {
				aa_ChooseAnswer("Bad");
			}
			break;
		case 14:  // "didnt fight"
			set_was_fighting_for_player(true);
			break;
		case 15:  // "didnt pose"
			RemoveFaction("DOMFailedToPose");
			if (stopped && RandomFloat() * 50.0f < resignation()) {  // A 13564-13569: back into the pose she broke
				aa_ChooseAnswer("Sorry");
				SetObedientTimer(10);
				ActorAlias::ResumePose(akRef);
			}
			break;
		case 20:  // "refusing to masturbate"
			if (stopped && RandomFloat() * 50.0f < submission()) {  // A 13571-13578
				aa_ChooseAnswer("Sorry");
				SetObedientTimer(10);
				ActorAlias::ResumeMasturbate(akRef);
			}
			break;
		case 22:  // "refusing to strip"
			if (RandomFloat() * 50.0f < humiliation()) {
				aa_ChooseAnswer("Sorry");
				SetObedientTimer(10);
				if (!aa_is_bounded()) {
					Clothes::OrderStrip(akRef, false);  // Interact_Strip
				}
			} else {
				aa_ChooseAnswer("Bad");
				SetNextPunishmentReasonSilent(22);
			}
			break;
		case 30:  // "being a bad worker"
			if (RandomFloat() * 50.0f < resignation()) {
				aa_ChooseAnswer("Sorry");
				SetObedientTimer(10);
				if (stopped && !InFaction("DOMActionWorking")) {  // A 13595-13599: back to her work, in her work mode
					const int mode = Registry::Rank(akRef, "DOMWorkMode");
					ActorAlias::WorkOrder(akRef, mode >= 1 && mode <= 6 ? mode : 1);  // EnterWork: a mode out of 1..6 is 1 (A 6263)
				}
			} else {
				aa_ChooseAnswer("Bad");
				SetNextPunishmentReasonSilent(30);
			}
			break;
		case 32:  // "not walking on four"
			if (RandomFloat() * 50.0f < humiliation()) {
				aa_ChooseAnswer("Sorry");
				SetObedientTimer(10);
				if (should_walk_on_four()) {
					set_is_walking_on_four(true);
				}
			} else {
				aa_ChooseAnswer("Bad");
				// DoM bug, fixed: DoM noted reason 30 "being a bad worker" here (A 13607, copied from the case above)
				SetNextPunishmentReasonSilent(32);
			}
			break;
		default:
			break;
		}
		if (reason == 16 && behaviour == B::Sandbox) {  // "didnt wait": from roaming to standing
			aa_ChooseAnswer("Sorry");
			SetObedientTimer(10);
			Captivity::SetBehaviour(akRef, B::Wait, "corrected: didnt wait");
		}
		(void)akAbuser;
	}
}
