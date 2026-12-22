#include "CoreFamily.h"

#include "ActorInternal.h"
#include "Captivity.h"
#include "Capture.h"
#include "CorePlayer.h"
#include "Forms.h"
#include "Mind.h"
#include "MindState.h"
#include "Pah.h"
#include "Personality.h"
#include "PersonalityData.h"
#include "Registry.h"
#include "Rest.h"
#include "Settings.h"
#include "Sex.h"
#include "Shim.h"
#include "Util.h"
#include "Vm.h"

#include <nlohmann/json.hpp>

// Diary of Mine 8.5.6f DOM_Core.psc lines 7555-11029 ("C <line>"), the DOM_Core.SlaveFamilyCheck / SlaveFamilyRansom
// wrappers (C 3205 / 3235) and DOM_SlaveManager.psc ("SM <line>"); DOM_Generator lines are "G <line>". DoM's bugs are
// fixed where found ("DoM bug, fixed"), other differences are marked "Deviation:". The player as a slave is not part
// of this mod: those branches are skipped. Everything here runs on the main thread.

// Accessors the parent adds to two existing modules (one line each, see notes_B.md): the state lives in their
// anonymous namespaces.
namespace CoD::ActorAlias
{
	RE::Actor* ActorToJoin();  // ActorBehaviours.cpp g_actorToJoin (DOM_Core.SetActorToJoin / GetActorToJoin)
}
namespace CoD::Sex
{
	RE::Actor* JoinActor(int a_slot);  // Sex.cpp g_join[a_slot] (DOM_Core.GetActor1..3ToJoinSexlab)
}

namespace CoD::CoreFamily
{
	namespace
	{
		using C = Shim::Call;
		using Behaviour = Registry::Behaviour;

		constexpr const char* kCore = "DOM_Core";
		constexpr const char* kManager = "DOM_SlaveManager";

		RE::PlayerCharacter* Player() { return RE::PlayerCharacter::GetSingleton(); }
		RE::Actor*           ById(RE::FormID a_id) { return a_id ? RE::TESForm::LookupByID<RE::Actor>(a_id) : nullptr; }
		std::string          Name(RE::Actor* a_actor) { return a_actor ? std::string(a_actor->GetDisplayFullName()) : std::string("None"); }
		bool                 Toggle(std::string_view a_key) { return Settings::Bool(a_key); }
		float                Rand(float a_max = 1.0f) { return Mind::RandomFloat(0.0f, a_max); }

		template <class... Args>
		void Pap(RE::TESObjectREFR* a_ref, const char* a_function, Args... a_args)
		{
			if (a_ref) {
				Vm::CallNative(a_ref, a_function, Vm::Callback{}, std::move(a_args)...);
			}
		}

		// Debug.Notification + the DOM_Core trace (C 10834)
		void Hud(const std::string& a_msg)
		{
			Notify(a_msg);
			if (Toggle("VerboseMode")) {
				logger::info("DOM_Core: {}", a_msg);
			}
		}

		// DOM_Core.SendNotification (C 7174) without the widget: the HUD line when message level 5 is on
		void Notification(const std::string& a_msg)
		{
			logger::info("family: {}", a_msg);
			if (Toggle("MessageLevel5")) {
				Notify(a_msg);
			}
		}

		// --- factions: DiaryOfMine.esm through the Registry, the game's and other mods' on the actor ---------------
		int  RankOf(RE::Actor* a_actor, RE::TESFaction* a_faction) { return Util::IsContentFaction(a_faction) ? Registry::Rank(a_actor, a_faction) : Util::RawRank(a_actor, a_faction); }
		bool InOf(RE::Actor* a_actor, RE::TESFaction* a_faction) { return Util::IsContentFaction(a_faction) ? Registry::In(a_actor, a_faction) : Util::InFaction(a_actor, a_faction); }
		void SetRankOf(RE::Actor* a_actor, RE::TESFaction* a_faction, int a_rank)
		{
			if (!a_actor || !a_faction) {
				return;
			}
			Util::IsContentFaction(a_faction) ? Registry::SetRank(a_actor, a_faction, a_rank) : Util::SetRawRank(a_actor, a_faction, a_rank);
		}
		void RemoveOf(RE::Actor* a_actor, RE::TESFaction* a_faction)
		{
			if (!a_actor || !a_faction) {
				return;
			}
			Util::IsContentFaction(a_faction) ? Registry::Remove(a_actor, a_faction) : Util::RemoveFromFaction(a_actor, a_faction);
		}

		// a faction of another mod by FormID, soft (missing plugin = nullptr, as DoM's GetModByName checks)
		RE::TESFaction* SoftFaction(std::uint32_t a_id, std::string_view a_plugin)
		{
			auto* data = RE::TESDataHandler::GetSingleton();
			return data && data->LookupModByName(a_plugin) ? data->LookupForm<RE::TESFaction>(a_id, a_plugin) : nullptr;
		}

		// --- relationships (Actor.GetRelationshipRank / HasAssociation / HasParentRelationship / HasFamilyRelationship)
		RE::TESNPC* Base(RE::Actor* a_actor) { return a_actor ? a_actor->GetActorBase() : nullptr; }

		RE::BGSRelationship* Rel(RE::Actor* a_a, RE::Actor* a_b)
		{
			auto* a = Base(a_a);
			auto* b = Base(a_b);
			if (!a || !b) {
				return nullptr;
			}
			auto* rel = RE::BGSRelationship::GetRelationship(a, b);
			return rel ? rel : RE::BGSRelationship::GetRelationship(b, a);
		}

		int RelRank(RE::Actor* a_a, RE::Actor* a_b)  // 4 lover .. -4 archnemesis, 0 without a record
		{
			auto* rel = Rel(a_a, a_b);
			return rel ? 4 - static_cast<int>(rel->level.get()) : 0;
		}

		// Actor.SetRelationshipRank writes the two bases: never on a base shared with other NPCs (owner rule)
		void SetRelRank(RE::Actor* a_a, RE::Actor* a_b, int a_rank)
		{
			auto* base = Base(a_a);
			if (!a_a || !a_b || !base) {
				return;
			}
			const auto* person = Registry::Find(a_a);
			if ((person && person->Is(Registry::kSharedBase)) || (!base->IsUnique() && !base->IsDynamicForm())) {
				logger::info("family: relationship of {} {:08X} not written (base {:08X} is shared with other NPCs)", Name(a_a), a_a->GetFormID(), base->GetFormID());
				return;
			}
			RE::Actor* other = a_b;
			Pap(a_a, "SetRelationshipRank", std::move(other), static_cast<std::int32_t>(std::clamp(a_rank, -4, 4)));
		}

		int HighestRelRank(RE::Actor* a_actor)  // Actor.GetHighestRelationshipRank
		{
			auto* npc = Base(a_actor);
			int   best = 0;
			bool  any = false;
			if (npc && npc->relationships) {
				for (const auto* rel : *npc->relationships) {
					if (rel) {
						const int r = 4 - static_cast<int>(rel->level.get());
						best = any ? std::max(best, r) : r;
						any = true;
					}
				}
			}
			return best;
		}

		RE::BGSAssociationType* Assoc(const char* a_property) { return Forms::PropAs<RE::BGSAssociationType>(kCore, a_property); }

		// Actor.HasAssociation(type, other): a relationship record of that type between the two bases
		bool HasAssoc(RE::Actor* a_actor, RE::BGSAssociationType* a_type, RE::Actor* a_other)
		{
			auto* npc = Base(a_actor);
			auto* other = Base(a_other);
			if (!npc || !a_type || !npc->relationships) {
				return false;
			}
			for (const auto* rel : *npc->relationships) {
				if (rel && rel->assocType == a_type && (rel->npc1 == npc || rel->npc2 == npc) && (!other || rel->npc1 == other || rel->npc2 == other)) {
					return true;
				}
			}
			return false;
		}

		// Actor.HasParentRelationship(other): this actor is the parent (first NPC) of a relationship with the other
		bool IsParentSide(RE::Actor* a_actor, RE::Actor* a_other)
		{
			auto* npc = Base(a_actor);
			auto* other = Base(a_other);
			if (!npc || !other || !npc->relationships) {
				return false;
			}
			for (const auto* rel : *npc->relationships) {
				if (rel && rel->npc1 == npc && rel->npc2 == other) {
					return true;
				}
			}
			return false;
		}

		// Actor.HasFamilyRelationship(other = None)
		bool HasFamilyRel(RE::Actor* a_actor, RE::Actor* a_other)
		{
			auto* npc = Base(a_actor);
			auto* other = Base(a_other);
			if (!npc || !npc->relationships) {
				return false;
			}
			for (const auto* rel : *npc->relationships) {
				if (rel && rel->assocType && rel->assocType->flags.any(RE::BGSAssociationType::FLAGS::kFamily) && (rel->npc1 == npc || rel->npc2 == npc) &&
					(!other || rel->npc1 == other || rel->npc2 == other)) {
					return true;
				}
			}
			return false;
		}

		// the parent / child pairs of C 7631-7776: the association, then which side
		bool AssocSide(RE::Actor* a_a, RE::Actor* a_b, const char* a_property, bool a_parent)
		{
			return HasAssoc(a_a, Assoc(a_property), a_b) && IsParentSide(a_a, a_b) == a_parent;
		}

		bool IsLover(RE::Actor* a, RE::Actor* b) { return HasAssoc(a, Assoc("pCourting"), b) && RelRank(a, b) >= 4; }                            // C 7593
		bool IsCourting(RE::Actor* a, RE::Actor* b) { return HasAssoc(a, Assoc("pCourting"), b) && RelRank(a, b) < 4 && IsParentSide(a, b); }   // C 7602
		bool IsCourted(RE::Actor* a, RE::Actor* b) { return HasAssoc(a, Assoc("pCourting"), b) && RelRank(a, b) < 4 && !IsParentSide(a, b); }   // C 7613
		bool IsSpouse(RE::Actor* a, RE::Actor* b) { return HasAssoc(a, Assoc("pSpouse"), b); }                                                   // C 7624

		int FriendshipType(RE::Actor* a, RE::Actor* b)  // C 7778
		{
			if (!a || !b) {
				return 0;
			}
			if (IsLover(a, b)) {
				return 1;
			}
			if (IsCourting(a, b)) {
				return 21;
			}
			if (IsCourted(a, b)) {
				return 22;
			}
			if (!HasFamilyRel(a, b)) {
				return 0;
			}
			struct Row
			{
				const char* assoc;
				bool        parent;
				bool        sided;
				int         type;
			};
			static constexpr Row rows[] = { { "pSpouse", false, false, 2 }, { "pParent", true, true, 3 }, { "pParent", false, true, 4 }, { "pSibling", false, false, 5 },
				{ "pGrandParent", true, true, 6 }, { "pGrandParent", false, true, 7 }, { "pCousin", false, false, 8 }, { "pUncleAunt", true, true, 9 },
				{ "pUncleAunt", false, true, 10 }, { "pGreatGrandParent", true, true, 11 }, { "pGreatGrandParent", false, true, 12 },
				{ "pGreatAuntUncle", true, true, 13 }, { "pGreatAuntUncle", false, true, 14 }, { "pInLawAuntUncle", true, true, 16 },
				{ "pInLawAuntUncle", false, true, 17 }, { "pInLawParent", true, true, 18 }, { "pInLawParent", false, true, 19 },
				{ "pInLawBrotherSister", false, false, 20 } };
			for (const auto& r : rows) {
				if (r.sided ? AssocSide(a, b, r.assoc, r.parent) : HasAssoc(a, Assoc(r.assoc), b)) {
					return r.type;
				}
			}
			return 15;  // IsFamily: kin of another kind
		}

		bool IsFamilyOrFriend(RE::Actor* a, RE::Actor* b) { return a && b && (RelRank(a, b) >= 3 || HasFamilyRel(a, b)); }  // C 8096

		// --- the slots: DOM_SlaveManager.actorAliases (slave001..128), in DoM's order ---------------------------------
		RE::BGSRefAlias* AliasById(RE::TESQuest* a_quest, std::int32_t a_id)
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

		std::vector<RE::BGSRefAlias*> SlotsOf(const char* a_manager)
		{
			std::vector<RE::BGSRefAlias*> out;
			auto*                         quest = Forms::Home(a_manager);
			for (const auto id : Forms::PropAliasIDs(a_manager, "actorAliases")) {
				out.push_back(AliasById(quest, id));
			}
			return out;
		}

		// the alias a single-alias script property names (DOM_Core.fSlave / fFamily, DOM_SlaveManager.slave_tmp ...)
		RE::BGSRefAlias* PropAlias(const char* a_script, const char* a_property)
		{
			auto*      quest = Forms::PropAs<RE::TESQuest>(a_script, a_property);
			const auto ids = Forms::PropAliasIDs(a_script, a_property);
			return ids.empty() ? nullptr : AliasById(quest, ids.front());
		}

		void ClearAlias(RE::BGSRefAlias* a_alias)  // ReferenceAlias.Clear (queued)
		{
			if (a_alias && a_alias->GetReference()) {
				Vm::CallNative(a_alias, "Clear", Vm::Callback{});
			}
		}

		// actorArray of DOM_SlaveManager: the slaves in slot order (actorCounter = size)
		std::vector<RE::Actor*> Slaves()
		{
			std::vector<RE::Actor*> out;
			for (auto* alias : SlotsOf(kManager)) {
				if (auto* a = alias ? alias->GetActorReference() : nullptr) {
					out.push_back(a);
				}
			}
			return out;
		}

		std::vector<RE::Actor*> Slavers()  // DOM_SlaverManager's aliases, read only (that manager is another port's)
		{
			std::vector<RE::Actor*> out;
			for (auto* alias : SlotsOf("DOM_SlaverManager")) {
				if (auto* a = alias ? alias->GetActorReference() : nullptr) {
					out.push_back(a);
				}
			}
			return out;
		}

		RE::BGSRefAlias* SlotOfActor(RE::Actor* a_actor)  // SM 205 GetActorAlias
		{
			if (!a_actor) {
				return nullptr;
			}
			if (auto* person = Registry::Find(a_actor); person && person->Is(Registry::kCaptive)) {
				if (auto* alias = AliasById(RE::TESForm::LookupByID<RE::TESQuest>(person->aliasQuest), person->aliasID); alias && alias->GetActorReference() == a_actor) {
					return alias;
				}
			}
			for (auto* alias : SlotsOf(kManager)) {
				if (alias && alias->GetActorReference() == a_actor) {
					return alias;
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

		RE::BSTSmartPointer<RE::BSScript::Object> ScriptOf(RE::BGSRefAlias* a_alias, const char* a_class = "DOM_Actor")
		{
			RE::BSTSmartPointer<RE::BSScript::Object> object;
			if (auto* vm = Vm::Get(); vm && a_alias) {
				vm->FindBoundObject(AliasHandle(a_alias), a_class, object);
			}
			return object;
		}

		// a DOM_Actor argument (the alias script object) -> the actor in that alias
		RE::Actor* ScriptActor(C& a_call, std::size_t a_index)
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

		// arguments built from ready Variables (a DOM_Actor script object cannot be packed from C++ types)
		class VarArgs final : public RE::BSScript::IFunctionArguments
		{
		public:
			explicit VarArgs(std::vector<RE::BSScript::Variable> a_vars) : _vars(std::move(a_vars)) {}
			bool operator()(RE::BSScrapArray<RE::BSScript::Variable>& a_dst) const override
			{
				a_dst.resize(static_cast<std::uint32_t>(_vars.size()));
				for (std::uint32_t i = 0; i < _vars.size(); ++i) {
					a_dst[i] = _vars[i];
				}
				return true;
			}

		private:
			std::vector<RE::BSScript::Variable> _vars;
		};

		template <class T>
		RE::BSScript::Variable Var(T a_value)
		{
			RE::BSScript::Variable v;
			v.Pack(std::move(a_value));
			return v;
		}

		RE::BSScript::Variable ScriptVar(RE::Actor* a_actor)  // a DOM_Actor value (None when not a captive)
		{
			RE::BSScript::Variable v;
			if (auto object = ScriptOf(SlotOfActor(a_actor))) {
				v.SetObject(object);
			} else {
				v.SetNone();
			}
			return v;
		}

		// a method of the captive's DOM_Actor (lands in that native's handler on a later frame; nothing waits)
		void ActorCall(RE::Actor* a_actor, const char* a_function, std::vector<RE::BSScript::Variable> a_args = {})
		{
			auto* alias = SlotOfActor(a_actor);
			auto* vm = Vm::Get();
			if (!alias || !vm) {
				return;
			}
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
			vm->DispatchMethodCall(AliasHandle(alias), "DOM_Actor", a_function, new VarArgs(std::move(a_args)), none);
		}

		// a method of one of the quest scripts (fire and forget: the native handler of that script answers later)
		void ScriptCall(const char* a_script, const char* a_function, std::vector<RE::BSScript::Variable> a_args)
		{
			auto* vm = Vm::Get();
			auto* quest = Forms::Home(a_script);
			if (!vm || !quest) {
				logger::info("family: {}.{} cannot be called (no quest)", a_script, a_function);
				return;
			}
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
			vm->DispatchMethodCall(Vm::HandleOf(quest), a_script, a_function, new VarArgs(std::move(a_args)), none);
		}

		// what DOM_Actor.behaviour reads for a captive (the extended DoM states first, then the registry's)
		std::string BehaviourOf(RE::Actor* a_actor)
		{
			if (auto s = ActorAlias::StateName(a_actor); !s.empty()) {
				return s;
			}
			const auto* person = Registry::Find(a_actor);
			switch (person ? person->behaviour : Behaviour::None) {
			case Behaviour::Follow:
				return "follow_player";
			case Behaviour::Wait:
				return "wait";
			case Behaviour::Sandbox:
				return "wait_sandbox";
			case Behaviour::Tied:
				return "tied";
			case Behaviour::Chained:
				return "chained";
			case Behaviour::Restrained:
			case Behaviour::Caged:
				return "restrained";
			case Behaviour::Fleeing:
				return "flee_and_cower";
			case Behaviour::Bagged:
				return "wait_in_bag";
			default:
				return "do_nothing";
			}
		}

		bool IsRestrainedBehaviour(RE::Actor* a_actor)  // DOM_Actor.is_restrained
		{
			const auto* person = Registry::Find(a_actor);
			const auto  b = person ? person->behaviour : Behaviour::None;
			return b == Behaviour::Tied || b == Behaviour::Chained || b == Behaviour::Restrained || b == Behaviour::Caged || b == Behaviour::Bagged ||
			       b == Behaviour::Furniture || Registry::In(a_actor, "DOMActionTied");
		}

		bool IsWorking(RE::Actor* a_actor)  // DOM_Actor.behaviour_working
		{
			const auto* person = Registry::Find(a_actor);
			const auto  b = person ? person->behaviour : Behaviour::None;
			return b == Behaviour::Work || b == Behaviour::Sweep || b == Behaviour::OnDuty || b == Behaviour::Guard;
		}

		// DOM_Actor.canIdleSoft (A 315): may idle and is not held by a scene or a pose
		bool CanIdleSoft(RE::Actor* a_actor)
		{
			return a_actor && !Registry::In(a_actor, "DOMIdleNotAllowed") && !Registry::In(a_actor, "DOMAnimatingFaction") && !Sex::IsActorActive(a_actor) &&
			       !ActorAlias::IsPosing(a_actor);
		}

		bool IsRunner(RE::Actor* a_actor)  // C 10804
		{
			const auto b = BehaviourOf(a_actor);
			return b == "flee_and_cower" || b == "running_away" || ActorAlias::IsRunningAway(a_actor) || Registry::In(a_actor, "DOMActionFleeing");
		}

		bool ShouldFight(RE::Actor* a_actor)
		{
			auto* m = Mind::Find(a_actor);
			return m && m->should_fight_for_player();
		}

		bool ToBeSummoned(RE::Actor* a_actor, bool a_onlyFighters)  // C 10762
		{
			if (!a_actor || IsRestrainedBehaviour(a_actor) || IsWorking(a_actor)) {
				return false;
			}
			const bool posingToo = Toggle("SummonPosingToggle");
			if (a_onlyFighters) {
				return ShouldFight(a_actor) && (posingToo || CanIdleSoft(a_actor));
			}
			if (posingToo || CanIdleSoft(a_actor)) {
				return true;
			}
			return IsRunner(a_actor);
		}

		void MoveTo(RE::Actor* a_actor, RE::Actor* a_target)  // ObjectReference.MoveTo(target)
		{
			if (a_actor && a_target && a_actor != a_target) {
				RE::TESObjectREFR* to = a_target;
				Pap(a_actor, "MoveTo", std::move(to), 0.0f, 0.0f, 0.0f, true);
			}
		}

		// --- skills (DOM_Core 824-1028): the player's live in the player's mind --------------------------------------
		constexpr int kEnforcer = 12, kPersuader = 13, kDepraver = 14, kPredator = 15, kSlaver = 16, kDeceiver = 17;
		float Skill(int a_skill) { return Mind::SkillModifier(Player(), a_skill); }
		void  Train(RE::Actor* a_who, int a_skill, float a_amount) { Mind::TrainSkill(a_who, a_skill, a_amount); }

		// DOM_Core.DOMInfoNPCTrainingAdjust (C 4390, the other half of this port): reached through its own native
		void TrainingAdjust(RE::Actor* a_target, int a_trait, float a_amount, int a_rel)
		{
			RE::TESFaction* none = nullptr;
			ScriptCall(kCore, "DOMInfoNPCTrainingAdjust", { Var(a_target), Var(none), Var(static_cast<std::int32_t>(a_trait)), Var(a_amount), Var(static_cast<std::int32_t>(a_rel)) });
		}

		// --- the nearby lists and the family force greet (C 7866-8686) ------------------------------------------------
		struct Nearby
		{
			std::vector<RE::FormID> slaves, slavesPwF, actors, actorsFamily, followers, allFollowers, family;
			bool                    waitingForFamily{ false }, checkingForFamily{ false };
			RE::FormID              inDialogue{ 0 };  // C 3203 actor_in_dialogue
			int                     payAmount{ 0 };   // C 8318 pay_amount
			RE::FormID              victim{ 0 };      // the last victim the family check saw (SetAsVictim is Interactions')
			// C 8758 distant_friend_time, in game days. DoM's is saved with the game; a static outlived the load, and after
			// loading an earlier save the check waited until the game time passed the later game's (audit 17)
			float                   distantFriendTime{ -10.0f };
		} g;

		RE::FormID g_activeFurniture{ 0 };  // SM 699 currentActiveFurniture

		bool IsSlave(RE::Actor* a_actor)  // DOM_Core.isASlave (C 3622): DoM's slave factions and PAH's
		{
			return a_actor && (Registry::In(a_actor, "DOMPlayerSlaveFaction") || Registry::In(a_actor, "DOMNotPlayerSlaveFaction") || Pah::IsPlayerSlave(a_actor));
		}

		bool MightHaveFamilyOrFriend(RE::Actor* a_actor)  // C 8080
		{
			auto* base = Base(a_actor);
			auto* npc = Forms::Get<RE::BGSKeyword>("ActorTypeNPC");
			return base && base->IsUnique() && npc && a_actor->HasKeyword(npc) && Registry::Rank(a_actor, "DOMActorFamilyHistory") <= 1;
		}

		bool IsToCheckForFamily(RE::Actor* a_actor)  // C 8106
		{
			if (!a_actor || a_actor->IsPlayerRef()) {
				return false;
			}
			auto*       base = Base(a_actor);
			auto*       npc = Forms::Get<RE::BGSKeyword>("ActorTypeNPC");
			const auto* state = a_actor->AsActorState();
			auto*       av = a_actor->AsActorValueOwner();
			if (!base || !base->IsUnique() || !npc || !a_actor->HasKeyword(npc) || a_actor->IsChild() || a_actor->IsGhost() || Forms::IsDeadState(a_actor)) {
				return false;
			}
			if (state && (state->IsUnconscious() || state->GetSitSleepState() == RE::SIT_SLEEP_STATE::kIsSleeping)) {
				return false;
			}
			if (Registry::In(a_actor, "DOMActionTied") || (av && av->GetActorValue(RE::ActorValue::kParalysis) != 0.0f) || IsSlave(a_actor)) {
				return false;
			}
			auto* follower = Forms::Get<RE::TESFaction>("PlayerFollowerFaction");
			return !Registry::In(a_actor, "DOMActorExcludedFaction") && !Registry::In(a_actor, "DOMActorFaction") && !(follower && Util::InFaction(a_actor, follower));
		}

		bool IsFollower(RE::Actor* a_actor)  // C 8156
		{
			if (!a_actor || a_actor->IsPlayerRef() || Registry::In(a_actor, "DOMActorFaction")) {
				return false;
			}
			if (Registry::In(a_actor, "DOMActionFollowing")) {
				return true;
			}
			auto* av = a_actor->AsActorValueOwner();
			if (av && av->GetActorValue(RE::ActorValue::kWaitingForPlayer) == 1.0f) {
				return false;
			}
			if (auto* tweak = SoftFaction(0x032CCB, "AmazingFollowerTweaks.esp"); tweak && Util::RawRank(a_actor, tweak) > 0) {
				return false;
			}
			auto* follower = Forms::Get<RE::TESFaction>("PlayerFollowerFaction");
			return follower && Util::InFaction(a_actor, follower);
		}

		std::vector<RE::Actor*> CellActors()
		{
			std::vector<RE::Actor*> out;
			auto*                   player = Player();
			auto*                   cell = player ? player->GetParentCell() : nullptr;
			if (!cell) {
				return out;
			}
			cell->ForEachReference([&](RE::TESObjectREFR* a_ref) {
				if (auto* a = a_ref ? a_ref->As<RE::Actor>() : nullptr) {
					out.push_back(a);
				}
				return RE::BSContainer::ForEachResult::kContinue;
			});
			return out;
		}

		void AddToFollowers(RE::Actor* a_actor)  // C 7930 (128 entries at most)
		{
			if (a_actor && g.allFollowers.size() < 128 && std::ranges::find(g.allFollowers, a_actor->GetFormID()) == g.allFollowers.end()) {
				g.allFollowers.push_back(a_actor->GetFormID());
			}
		}

		void RemoveFromFollowers(RE::Actor* a_actor)  // C 7910
		{
			if (a_actor) {
				std::erase(g.allFollowers, a_actor->GetFormID());
			}
		}

		RE::Actor* SlaveOfFamily(RE::Actor* a_someone)  // C 8054 ActorHasFamilyNearby
		{
			for (const auto id : g.slavesPwF) {
				if (auto* slave = ById(id); slave && IsFamilyOrFriend(a_someone, slave)) {
					return slave;
				}
			}
			return nullptr;
		}

		RE::Actor* FamilyOfSlave(RE::Actor* a_slave)  // C 8067 SlaveHasFamilyNearby
		{
			for (const auto id : g.actors) {
				if (auto* someone = ById(id); someone && IsFamilyOrFriend(someone, a_slave)) {
					return someone;
				}
			}
			return nullptr;
		}

		void FillNearby()  // C 7969
		{
			if (g.waitingForFamily) {
				return;
			}
			g.waitingForFamily = true;
			g.slaves.clear();
			g.slavesPwF.clear();
			g.followers.clear();
			g.actors.clear();
			g.actorsFamily.clear();
			ClearAlias(PropAlias(kCore, "fSlave"));
			const auto here = CellActors();
			for (auto* a : here) {
				if (Registry::IsCaptive(a)) {  // GetSlave: a slave of the player's pool
					g.slaves.push_back(a->GetFormID());
					if (MightHaveFamilyOrFriend(a)) {
						g.slavesPwF.push_back(a->GetFormID());
					}
				}
			}
			if (!g.slavesPwF.empty()) {
				for (auto* a : here) {
					if (IsToCheckForFamily(a)) {
						if (auto* slave = SlaveOfFamily(a)) {
							g.actorsFamily.push_back(slave->GetFormID());
							g.actors.push_back(a->GetFormID());
						}
					}
				}
			}
			g.waitingForFamily = false;
			for (auto it = g.allFollowers.begin(); it != g.allFollowers.end();) {
				it = IsFollower(ById(*it)) ? std::next(it) : g.allFollowers.erase(it);
			}
			for (auto* a : here) {
				if (IsFollower(a)) {
					g.followers.push_back(a->GetFormID());
					AddToFollowers(a);
				}
			}
		}

		void StopForceGreet(RE::Actor* a_target)  // C 8667
		{
			if (!a_target) {
				return;
			}
			auto* family = PropAlias(kCore, "fFamily");
			if (family && family->GetActorReference() == a_target) {
				ClearAlias(family);
			}
			if (auto* package = Forms::PropAs<RE::TESPackage>(kCore, "DOMFamilyForceGreet")) {
				RE::Actor* actor = a_target;
				Vm::CallStatic("ActorUtil", "RemovePackageOverride", Vm::Callback{}, std::move(actor), std::move(package));
			}
			a_target->EvaluatePackage();
		}

		void ClearForceGreet(RE::Actor* a_target)  // C 8637
		{
			auto* family = PropAlias(kCore, "fFamily");
			auto* held = family ? family->GetActorReference() : nullptr;
			if (a_target && a_target != held) {
				return;  // do not clear: another actor
			}
			if (held) {
				StopForceGreet(held);
			}
		}

		void StartForceGreet(RE::Actor* a_target, RE::Actor* a_slave)  // C 8647
		{
			if (!a_target) {
				return;
			}
			if (!a_slave || !IsSlave(a_slave) || Registry::Rank(a_slave, "DOMActorFamilyHistory") > 1) {
				StopForceGreet(a_target);
				return;
			}
			auto* family = PropAlias(kCore, "fFamily");
			auto* package = Forms::PropAs<RE::TESPackage>(kCore, "DOMFamilyForceGreet");
			if (family) {
				family->ForceRefTo(a_target);
			}
			if (!package || a_target->GetCurrentPackage() == package) {
				return;
			}
			RE::Actor* actor = a_target;
			Vm::CallStatic("ActorUtil", "AddPackageOverride", Vm::Callback{}, std::move(actor), std::move(package), std::int32_t{ 127 }, std::int32_t{ 1 });
			a_target->EvaluatePackage();
			logger::info("family: {} {:08X} comes to talk about {} {:08X}", Name(a_target), a_target->GetFormID(), Name(a_slave), a_slave->GetFormID());
		}

		void CheckForFamilyAround()  // C 8200
		{
			if (g.slavesPwF.empty() || g.actors.empty() || g.actorsFamily.size() != g.actors.size() || g.checkingForFamily) {
				return;
			}
			g.checkingForFamily = true;
			g.family.clear();
			ClearForceGreet(nullptr);
			for (std::size_t i = g.actors.size(); i-- > 0;) {
				auto* someone = ById(g.actors[i]);
				auto* slave = ById(g.actorsFamily[i]);
				if (!someone || !slave) {
					continue;
				}
				if (auto* fslave = PropAlias(kCore, "fSlave")) {
					fslave->ForceRefTo(slave);
				}
				g.family.push_back(someone->GetFormID());
				for (std::size_t k = i; k-- > 0 && g.family.size() < 128;) {
					if (g.actorsFamily[k] == slave->GetFormID()) {
						g.family.push_back(g.actors[k]);
					}
				}
				auto* who = g.family.size() <= 1 ? someone : ById(g.family[static_cast<std::size_t>(Mind::RandomInt(0, static_cast<int>(g.family.size()) - 1))]);
				StartForceGreet(who ? who : someone, slave);
				g.checkingForFamily = false;
				return;
			}
			ClearAlias(PropAlias(kCore, "fSlave"));
			ClearForceGreet(nullptr);
			g.checkingForFamily = false;
		}

		void CheckForceGreetImpl()  // C 8676
		{
			g.inDialogue = 0;
			if (!Toggle("FamilyToggle")) {
				return;
			}
			FillNearby();
			CheckForFamilyAround();
		}

		// --- prices and wealth (DOM_Generator, read here: the generator port is another one) --------------------------
		int GoldOf(RE::Actor* a_actor)  // DOM_Equip.HasGold
		{
			auto* gold = RE::TESForm::LookupByID<RE::TESBoundObject>(0x00000F);
			if (!a_actor || !gold) {
				return 0;
			}
			const auto counts = a_actor->GetInventoryCounts([gold](RE::TESBoundObject& a_item) { return &a_item == gold; });
			const auto it = counts.find(gold);
			return it == counts.end() ? 0 : it->second;
		}

		int Wealth(RE::Actor* a_actor)  // G 9210 GetNPCWealth
		{
			if (!a_actor) {
				return 0;
			}
			Personality::Ensure(a_actor);  // the origin factions (GetJobOfOriginIndex ... for an NPC never met)
			// GetWealthFromJSON (G 9196): the actor's own JSON "wealthlevel" is read by the generator port; here the job
			// table decides (Deviation: an NPC JSON wealth level is not read)
			const int   jobs = Registry::Rank(a_actor, "DOMJobOriginFaction");
			const int   emps = Registry::Rank(a_actor, "DOMEmployerOriginFaction");
			const int   skil = Registry::Rank(a_actor, "DOMTrainerOriginFaction");
			const auto& table = Personality::Data::Bonus("jobwealth");
			float       multiplier = jobs >= 0 && static_cast<std::size_t>(jobs) < table.size() ? table[static_cast<std::size_t>(jobs)] : 20.0f;
			if (emps > 0) {
				multiplier *= 10.0f;
			}
			if (skil > 0) {
				multiplier *= 2.0f;
			}
			if (Registry::In(a_actor, "DOMPlayerSlaverFaction")) {
				multiplier *= 2.0f;
			} else if (Registry::In(a_actor, "DOMNotPlayerSlaverFaction")) {
				multiplier *= 10.0f;
			}
			return static_cast<int>(multiplier * static_cast<float>(Settings::Num("WealthModifier"))) + GoldOf(a_actor);
		}

		// G 9207 RemoveNPCGold. DoM bug, fixed: the function was empty, so a relative who paid a ransom kept the gold.
		void RemoveGold(RE::Actor* a_actor, int a_amount)
		{
			auto*     gold = RE::TESForm::LookupByID<RE::TESBoundObject>(0x00000F);
			const int n = std::min(a_amount, GoldOf(a_actor));
			if (a_actor && gold && n > 0) {
				a_actor->RemoveItem(gold, n, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
			}
		}

		void GiveGold(RE::Actor* a_actor, int a_amount)
		{
			auto* gold = RE::TESForm::LookupByID<RE::TESBoundObject>(0x00000F);
			if (a_actor && gold && a_amount > 0) {
				a_actor->AddObjectToContainer(gold, nullptr, a_amount, nullptr);
			}
		}

		// G 8428 getActorFullPrice (the price of an untrained slave of this body, for buying one from the family)
		int FullPrice(RE::Actor* a_actor)
		{
			auto* av = a_actor ? a_actor->AsActorValueOwner() : nullptr;
			auto* base = Base(a_actor);
			if (!av || !base) {
				return 1000;
			}
			if (a_actor->IsChild()) {
				return 0;
			}
			const float h = av->GetBaseActorValue(RE::ActorValue::kHealth), s = av->GetBaseActorValue(RE::ActorValue::kStamina),
						m = av->GetBaseActorValue(RE::ActorValue::kMagicka);
			float mult = Personality::RaceSexMultiplier(a_actor);
			if (a_actor->HasKeywordString("Vampire")) {
				mult *= 0.3f;
			}
			auto*       race = base->GetRace();
			const char* raceName = race ? race->GetFullName() : "";
			if (raceName && std::string_view(raceName).find("Old People") != std::string_view::npos) {  // IsElder (G 7367)
				mult *= (m > h || m > s) ? 1.8f : 0.5f;
			}
			const float weight = base->weight / 50.0f + 0.5f;
			const float value = (h / 100.0f + s / 100.0f + m / 100.0f) * 100.0f * mult * 22.0f * weight;
			return std::max(static_cast<int>(value), 1000);
		}

		int FeeForRecruiting(RE::Actor* a_target)  // C 1037 GetFeeForRecruiting
		{
			const int rel = RelRank(a_target, Player());
			if (rel >= 4) {
				return 0;
			}
			const int rank = Registry::Rank(a_target, "DOMPotentialSlaverFaction");
			if (rank <= 0) {
				return -1;
			}
			const int amount = rank * 100;
			return rel > 1 ? amount / rel : rel < 0 ? amount * -rel : amount;
		}

		// the relation words of Descriptions.json (stringList femalerelation / malerelation, G 4030 GetFriendshipString)
		std::string RelationWord(RE::Actor* a_of, int a_index)
		{
			static std::vector<std::string> female, male;
			static bool                     read = false;
			if (!read) {
				read = true;
				try {
					std::ifstream in(std::filesystem::current_path() / L"Data" / L"SKSE" / L"Plugins" / L"StorageUtilData" / L"Diary Of Mine" / L"Descriptions.json");
					const auto    doc = nlohmann::json::parse(in, nullptr, false, true);
					const auto    lists = doc.is_object() ? doc.find("stringList") : doc.end();
					if (doc.is_object() && lists != doc.end() && lists->is_object()) {
						for (auto [key, out] : { std::pair{ "femalerelation", &female }, std::pair{ "malerelation", &male } }) {
							const auto it = lists->find(key);
							if (it != lists->end() && it->is_array()) {
								for (const auto& e : *it) {
									out->push_back(e.is_string() ? e.get<std::string>() : std::string{});
								}
							}
						}
					}
				} catch (const std::exception& e) {
					logger::error("family: Descriptions.json could not be read ({})", e.what());
				}
			}
			auto*       base = Base(a_of);
			const auto& list = base && base->GetSex() == RE::SEX::kFemale ? female : male;
			if (a_index < 0 || list.empty()) {
				return "";
			}
			return list[std::min(static_cast<std::size_t>(a_index), list.size() - 1)];
		}

		// G 8076 IsWillingToHaveSexWith: 0 no, 1 yes, 2 yes and rough (the notification says why)
		int WillingToHaveSexWith(RE::Actor* a_target, RE::Actor* a_slave)
		{
			if (!a_target || !a_slave) {
				Notify("ERROR: Could not find NPC to join Sexlab scene");
				return 0;
			}
			const std::string name = Name(a_target);
			auto*             base = Base(a_target);
			const bool        male = !base || base->GetSex() != RE::SEX::kFemale;
			const char*       his = male ? "his" : "her";
			const auto        say = [](const std::string& a_text, int a_answer) {
                Notify(a_text);
                return a_answer;
			};
			if (Pah::IsPlayerSlave(a_target) || Registry::In(a_target, "DOMPlayerSlaveFaction")) {
				return Registry::Rank(a_target, "DOMTrainSubmission") > 70 ? say(name + " obeys like a good slave", 2) : say(name + " doesn't really have a choice", 1);
			}
			if (Registry::Rank(a_target, "DOMLoveDesire") > 0) {
				return say(name + " obeys submissively", 2);
			}
			if (Registry::Rank(a_target, "DOMTrainSubmission") > 70) {
				return say(name + " obeys like a good slave", 1);
			}
			if (Registry::In(a_target, "DOMPotentialSlaverFaction")) {
				return say(name + " accepts with a malicious grin on " + his + " face", 2);
			}
			if (Registry::In(a_target, "DOMPlayerSlaverFaction")) {
				return say(name + " accepts with an evil grin on " + his + " face", 2);
			}
			const auto t = Personality::Ensure(a_target);
			const bool spouse = IsSpouse(a_target, a_slave);
			const bool family = HasFamilyRel(a_target, a_slave);
			if (t[0] > Rand(10.0f) && t[5] < Rand(1000.0f)) {  // honest and close minded
				if (spouse) {
					return say(name + " wants you to free " + his + " spouse first", 0);
				}
				if (family) {
					return say(name + " will not do it with " + his + " " + RelationWord(a_slave, FriendshipType(a_target, a_slave)), 0);
				}
			}
			if (t[0] < Rand(10.0f) && t[5] > Rand(100.0f)) {  // dishonest and open minded
				// DoM bug, fixed: both answers returned 0 (no) after saying yes (G 8159-8165): the willing spouse or kin
				// refused the scene they had just accepted
				if (spouse) {
					return say(name + " will gladly do it with " + his + " spouse", 1);
				}
				if (family) {
					return say(name + " seems very excited to do it with a family member", 1);
				}
			}
			if (IsCourting(a_target, a_slave)) {
				if (Rand(100.0f) > t[9]) {
					return say(name + " appears excited to rape " + his + " love interest", 2);
				}
				if (Rand(100.0f) > t[8]) {
					return say(name + " is excited to have sex with " + his + " love interest", 1);
				}
			}
			if (!spouse) {
				if (family) {
					return say(name + " seems hesitant to do it with a family member", 0);
				}
			} else {
				if (Rand(50.0f) < t[0] && Rand(50.0f) < t[6]) {
					return say(name + " won't do it with " + his + " spouse in public", 0);
				}
				if (Rand(100.0f) > t[9]) {
					return say(name + " appears excited to rape " + his + " spouse in public", 2);
				}
				if (Rand(100.0f) > t[8]) {
					return say(name + " is excited to have sex with " + his + " spouse in public", 1);
				}
				return say(name + " reluctantly accepts to have sex with " + his + " spouse in public", 1);
			}
			// G 8227-8292: kin who are lovers or friends
			if (family && RelRank(a_target, a_slave) > 3) {
				if (Rand(66.0f) < t[0] && Rand(66.0f) < t[6]) {
					return say(name + " won't do it with the love of " + his + " life in public", 0);
				}
				if (Rand(100.0f) > t[9]) {
					return say(name + " appears excited to rape the love of " + his + " life in public", 2);
				}
				if (Rand(100.0f) > t[8]) {
					return say(name + " is excited to have sex with the love of " + his + " life in public", 1);
				}
				return say(name + " reluctantly accepts to have sex with the love of " + his + " life in public", 1);
			}
			if (family && RelRank(a_target, a_slave) > 1) {
				if (Rand(200.0f) < t[0] && Rand(200.0f) < t[6]) {
					return say(name + " won't do it with " + his + " friend in public", 0);
				}
				if (Rand(100.0f) > t[9]) {
					return say(name + " appears excited to rape " + his + " friend in public", 2);
				}
				if (Rand(100.0f) > t[8]) {
					return say(name + " is excited to have sex with " + his + " friend in public", 1);
				}
				return say(name + " reluctantly accepts to have sex with " + his + " friend in public", 1);
			}
			// G 8293-8370: the personality of a stranger
			if (Rand(100.0f) < t[0]) {  // honesty
				if (Rand(100.0f) < t[6]) {  // wilful
					return say(name + " is really too honest for that kind of stuff", 0);
				}
				if (Rand(100.0f) < t[5]) {  // open minded
					if (Rand(100.0f) > t[9]) {
						return say(name + " will make an exception this time", 2);
					}
					if (Rand(100.0f) < t[8]) {
						return say(name + " is too excited to refuse", 1);
					}
				}
				return say(name + " is too honest for that kind of stuff", 0);
			}
			if (Rand(100.0f) < t[5]) {  // open minded
				if (Rand(100.0f) > t[9]) {
					return say(name + " accepts with a pervert grin on " + his + " face", 2);
				}
				if (Rand(100.0f) < t[8]) {
					return say(name + " accepts without hesitation", 1);
				}
				if (Rand(100.0f) < t[6]) {
					const int rank = RelRank(a_target, Player());
					if (rank < 2) {
						return say(name + " is clearly tempted but prefers to abstain", 0);
					}
					return rank < 3 ? say(name + " hesitates but finally accepts", 1) : say(name + " accepts because it's you", 2);
				}
				return say(name + " is easily convinced", 1);
			}
			if (Rand(100.0f) > t[9]) {  // dominant
				return Rand(100.0f) < t[2] ? say(name + " seems a bit too happy about it", 2) : say(name + " seems a bit wary but accepts", 1);
			}
			if (Rand(100.0f) < t[8]) {  // sensual
				if (Rand(100.0f) < t[6]) {
					return RelRank(a_target, Player()) < 3 ? say(name + " has better things to do", 0) : say(name + " would do anything for you", 2);
				}
				return say(name + " could not refuse such an offer", 1);
			}
			return say(name + " doesn't feel like it", 0);
		}

		// --- message boxes: the answer comes back on the VM thread and hops to the main thread --------------------
		void Ask(RE::BGSMessage* a_message, float a_value, std::function<void(int)> a_then)
		{
			if (!a_message) {
				a_then(1);  // no message record: "no"
				return;
			}
			Vm::CallNative(
				a_message, "Show", Vm::OnResult([then = std::move(a_then)](RE::BSScript::Variable a_result) {
					const int button = a_result.IsInt() ? a_result.GetSInt() : 1;
					SKSE::GetTaskInterface()->AddTask([then, button] { then(button); });
				}),
				a_value, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
		}

		void Shock(RE::Actor* a_slave)  // "if !akMind.IsDevoted(): akMind.mood = shock"
		{
			if (auto* m = Mind::Find(a_slave); m && !m->IsDevoted()) {
				m->set_mood("shock");
			}
		}

		// --- the family dialogue (C 8251-8635) -------------------------------------------------------------------------
		void FamilyKeep(RE::Actor* a_target, RE::Actor* a_slave)  // C 8251
		{
			if (!a_target || !a_slave) {
				return;
			}
			StopForceGreet(a_target);
			Pap(a_target, "SendAssaultAlarm");
			Registry::SetRank(a_slave, "DOMActorFamilyHistory", 1);
			if (auto* m = Mind::Find(a_slave)) {
				m->set_should_fight_for_player(false);
				if (!m->IsDevoted()) {
					m->set_mood("shock");
				}
			}
			Train(Player(), kPredator, 0.5f);
			if (RelRank(a_target, Player()) >= 0) {
				SetRelRank(a_target, Player(), -1);
			}
			logger::info("family: {} {:08X} - the player keeps {} {:08X}", Name(a_target), a_target->GetFormID(), Name(a_slave), a_slave->GetFormID());
		}

		void FamilyAccept(RE::Actor* a_target, RE::Actor* a_slave)  // C 8275
		{
			if (!a_target || !a_slave) {
				return;
			}
			StopForceGreet(a_target);
			Registry::SetRank(a_slave, "DOMActorFamilyHistory", 2);
			Shock(a_slave);
			TrainingAdjust(a_target, 0, 20.0f, 4);  // submission
			Train(Player(), kDepraver, 1.0f);
			CheckForceGreetImpl();
		}

		void FamilyFear(RE::Actor* a_target, RE::Actor* a_slave)  // C 8295
		{
			if (!a_target || !a_slave) {
				return;
			}
			StopForceGreet(a_target);
			Registry::SetRank(a_slave, "DOMActorFamilyHistory", 4);
			Shock(a_slave);
			TrainingAdjust(a_target, 1, 20.0f, 0);  // fear
			Train(Player(), kEnforcer, 1.0f);
			if (const int rank = RelRank(a_target, Player()); rank > 0 && rank < 4) {
				SetRelRank(a_target, Player(), -1);
			}
			CheckForceGreetImpl();
		}

		void FamilyRecruitOffer(RE::Actor* a_target, RE::Actor* a_slave)  // C 8320
		{
			if (!a_target || !a_slave) {
				return;
			}
			Personality::Ensure(a_target);  // the potential slaver status
			const int   amount = FeeForRecruiting(a_target) * 5;
			const float fvalue = static_cast<float>(amount) / Skill(kSlaver);
			const int   type = FriendshipType(a_target, a_slave);
			const int   rank = RelRank(a_target, a_slave);
			const auto  scale = [type](float a_value, float a_friends, float a_far, float a_near) {
                return type == 0 ? a_value / a_friends : type > 10 ? a_value / a_far : type > 5 ? a_value / a_near : a_value;
			};
			float value;
			if (rank >= 4 || type == 3) {
				value = scale(16000.0f / Skill(kDepraver), 2.0f, 1.5f, 1.25f);
			} else if (rank >= 3 || type == 4) {
				value = scale(static_cast<float>(static_cast<int>(8000.0f / Skill(kDeceiver))), 3.0f, 2.0f, 1.5f);
			} else if (rank >= 2) {
				value = scale(static_cast<float>(static_cast<int>(4000.0f / Skill(kPredator))), 4.0f, 3.0f, 2.0f);
			} else if (rank >= 1) {
				value = scale(static_cast<float>(static_cast<int>(2000.0f / Skill(kPersuader))), 5.0f, 4.0f, 3.0f);
			} else {
				value = scale(static_cast<float>(static_cast<int>(1000.0f / Skill(kEnforcer))), 5.0f, 4.0f, 3.0f);
			}
			g.payAmount = static_cast<int>(value + fvalue);
			RE::DebugMessageBox(std::format("{} will agree for {} gold to join you as a slaver and help train {}", Name(a_target), g.payAmount, Name(a_slave)).c_str());
		}

		void FamilyRecruit(RE::Actor* a_target, RE::Actor* a_slave)  // C 8389
		{
			if (!a_target || !a_slave) {
				return;
			}
			const RE::FormID target = a_target->GetFormID(), slave = a_slave->GetFormID();
			Ask(Forms::PropAs<RE::BGSMessage>("DOM_Keys", "DOMNPCRecruitMessage"), static_cast<float>(g.payAmount), [target, slave](int a_button) {
				auto* t = ById(target);
				auto* s = ById(slave);
				if (!t || !s) {
					return;
				}
				if (a_button != 0) {
					FamilyKeep(t, s);
					return;
				}
				if (GoldOf(Player()) < g.payAmount) {
					Notification("You don't have enough gold to buy " + Name(t));
					FamilyKeep(t, s);
					return;
				}
				StopForceGreet(t);
				Registry::SetRank(s, "DOMActorFamilyHistory", 6);
				RemoveGold(Player(), g.payAmount);
				Notification(std::format("{} was recruited for {} gold", Name(t), g.payAmount));
				Shock(s);
				int tip = g.payAmount > 100 ? g.payAmount / 10 : g.payAmount > 10 ? 10 : g.payAmount;
				GiveGold(t, tip);
				Train(Player(), kSlaver, 1.0f);
				CheckForceGreetImpl();
				// DOM01.Recruit(akTarget): the slaver manager is another port's - called by name; the new slaver's skills
				// are trained by faction (a mind created later reads them back)
				ScriptCall("DOM_SlaverManager", "Recruit", { Var(t) });
				Train(t, kSlaver, static_cast<float>(Mind::RandomInt(3, 7)));
				Train(t, kDeceiver, static_cast<float>(Mind::RandomInt(3, 7)));
				Train(t, kEnforcer, static_cast<float>(Mind::RandomInt(5, 10)));
				Train(t, kDepraver, static_cast<float>(Mind::RandomInt(5, 10)));
				logger::info("family: {} {:08X} recruited as a slaver for {} gold", Name(t), t->GetFormID(), g.payAmount);
			});
		}

		void FamilyOffer(RE::Actor* a_target, RE::Actor* a_slave)  // C 8452
		{
			if (!a_target || !a_slave) {
				return;
			}
			g.payAmount = static_cast<int>(static_cast<float>(FullPrice(a_slave)) / Skill(kPersuader));
			RE::DebugMessageBox(std::format("{} will agree for {} gold for you to keep {}", Name(a_target), g.payAmount, Name(a_slave)).c_str());
		}

		void FamilyPay(RE::Actor* a_target, RE::Actor* a_slave)  // C 8468
		{
			if (!a_target || !a_slave) {
				return;
			}
			const RE::FormID target = a_target->GetFormID(), slave = a_slave->GetFormID();
			Ask(Forms::PropAs<RE::BGSMessage>(kCore, "DOMFamilyPayMessage"), static_cast<float>(g.payAmount), [target, slave](int a_button) {
				auto* t = ById(target);
				auto* s = ById(slave);
				if (!t || !s) {
					return;
				}
				if (a_button != 0) {
					FamilyKeep(t, s);
					return;
				}
				if (GoldOf(Player()) < g.payAmount) {
					Notification("You don't have enough gold to buy " + Name(s));
					FamilyKeep(t, s);
					return;
				}
				StopForceGreet(t);
				Registry::SetRank(s, "DOMActorFamilyHistory", 3);
				RemoveGold(Player(), g.payAmount);
				Notification(std::format("{} was bought for {} gold", Name(s), g.payAmount));
				Shock(s);
				GiveGold(t, g.payAmount > 100 ? g.payAmount / 10 : g.payAmount > 10 ? 10 : g.payAmount);
				TrainingAdjust(t, 2, 20.0f, 3);  // humiliation
				Train(Player(), kSlaver, 1.0f);
				CheckForceGreetImpl();
				logger::info("family: {} {:08X} sold {} {:08X} to the player for {} gold", Name(t), t->GetFormID(), Name(s), s->GetFormID(), g.payAmount);
			});
		}

		// the ransom a relative pays for a slave (C 8512 / 8538, SM 746). DoM bug, fixed: NPCFamilyRansomOffer and
		// NPCFamilyRansomPay DIVIDED by the player's persuader modifier (a better persuader got less), while
		// DOM_SlaveManager.SlaveFamilyRansom (SM 760) multiplies - the three now multiply.
		int Ransom(RE::Actor* a_target, RE::Actor* a_slave)
		{
			int rank = Registry::Rank(a_slave, "DOMActorFamilyReunited");
			rank = rank <= 0 ? 1 : rank + 1;
			const float fvalue = static_cast<float>(Personality::GetActorPrice(a_slave)) * Skill(kPersuader) / static_cast<float>(rank);
			return std::min(static_cast<int>(fvalue), Wealth(a_target));
		}

		void AdjustRelationship(RE::Actor* a_target, RE::Actor* a_slave, bool a_deal)  // SM 781
		{
			if (!a_target || !a_slave) {
				return;
			}
			auto* player = Player();
			const auto angrier = [player](RE::Actor* a_who) {
				int r = RelRank(a_who, player);
				if (r < 4) {  // loving actors will think it's ok
					r = r >= 0 ? -1 : r > -4 ? r - 1 : r;
					SetRelRank(a_who, player, r);
				}
			};
			if (!a_deal) {
				angrier(a_target);
				return;
			}
			int rank = Registry::Rank(a_slave, "DOMActorFamilyReunited");
			rank = rank <= 0 ? 1 : rank + 1;
			Registry::SetRank(a_slave, "DOMActorFamilyReunited", rank);
			Registry::Remove(a_target, "DOMActorFamilyFaction");
			if (rank > 1) {  // the player tried to sell this slave twice or more
				angrier(a_target);
				angrier(a_slave);
				return;
			}
			if (const int family = RelRank(a_target, a_slave); family > 0) {
				for (auto* who : { a_target, a_slave }) {
					if (const int r = RelRank(who, player); r < 3) {
						SetRelRank(who, player, std::min(r + family, 3));
					}
				}
			}
		}

		void FamilyRansomOffer(RE::Actor* a_target, RE::Actor* a_slave)  // C 8512
		{
			if (a_target && a_slave) {
				RE::DebugMessageBox(std::format("{} could pay {} gold to free {}", Name(a_target), Ransom(a_target, a_slave), Name(a_slave)).c_str());
			}
		}

		// SM 766-768: DOM04.NotifyReleaseRansom(slave), DOMPlayerAlias.HasRansomed(slave), slave.ReleaseOrDelete()
		void ReleaseRansomed(RE::Actor* a_slave, const char* a_why)
		{
			// SM 767 HasRansomed, now and natively (CorePlayer.cpp). The port dispatched it to the player alias on a later
			// frame, when the slave was already released: her slot script no longer named her, and the training of the
			// slavers / slaves around her (P 1001) was skipped
			CorePlayer::HasRansomed(a_slave);
			Captivity::Release(a_slave, a_why, true, true);  // SM 768; its diary note is SM 766 NotifyReleaseRansom
		}

		void FamilyRansomPay(RE::Actor* a_target, RE::Actor* a_slave)  // C 8538
		{
			if (!a_target || !a_slave) {
				return;
			}
			const int        value = Ransom(a_target, a_slave);
			const RE::FormID target = a_target->GetFormID(), slave = a_slave->GetFormID();
			Ask(Forms::PropAs<RE::BGSMessage>(kCore, "DOMFamilyRansomMessage"), static_cast<float>(value), [target, slave, value](int a_button) {
				auto* t = ById(target);
				auto* s = ById(slave);
				if (!t || !s) {
					return;
				}
				if (a_button != 0) {
					AdjustRelationship(t, s, false);
					FamilyKeep(t, s);
					return;
				}
				StopForceGreet(t);
				Registry::SetRank(s, "DOMActorFamilyHistory", 5);
				Notification(std::format("{} was sold for {} gold", Name(s), value));
				GiveGold(Player(), value);
				RemoveGold(t, value);
				TrainingAdjust(t, 4, 20.0f, 2);  // resignation
				AdjustRelationship(t, s, true);
				logger::info("family: {} {:08X} paid {} gold for {} {:08X}", Name(t), t->GetFormID(), value, Name(s), s->GetFormID());
				ReleaseRansomed(s, "ransomed by family");
				CheckForceGreetImpl();
			});
		}

		void FamilyFree(RE::Actor* a_target, RE::Actor* a_slave)  // C 8580
		{
			if (!a_target || !a_slave) {
				return;
			}
			StopForceGreet(a_target);
			Registry::SetRank(a_slave, "DOMActorFamilyHistory", 5);
			TrainingAdjust(a_target, 5, 20.0f, 2);  // respect
			Train(Player(), kPersuader, 1.0f);
			Captivity::Release(a_slave, "freed to family");
			if (const int rank = RelRank(a_target, Player()); rank < 3) {
				SetRelRank(a_target, Player(), rank + 1);
			}
			CheckForceGreetImpl();
		}

		void FamilyForgetIt(RE::Actor* a_target)  // C 8601
		{
			if (!a_target) {
				return;
			}
			StopForceGreet(a_target);
			TrainingAdjust(a_target, 5, 20.0f, 2);  // respect
			Train(Player(), kPersuader, 1.0f);
			if (const int rank = RelRank(a_target, Player()); rank < 3) {
				SetRelRank(a_target, Player(), rank + 1);
			}
			CheckForceGreetImpl();
		}

		void FamilyAbduct(RE::Actor* a_target, RE::Actor* a_slave, bool a_mesmerized)  // C 8618
		{
			if (!a_target || !a_slave) {
				return;
			}
			StopForceGreet(a_target);
			Train(Player(), kDeceiver, 1.0f);
			if (!a_mesmerized) {
				TrainingAdjust(a_target, 3, 20.0f, 1);  // anger
				Capture::Try(a_target);                // DOMKeys.DOMActorAbduction
			} else {
				// DOMKeys.DOMActorEnslave(akTarget, attentionPose): Captivity's handler of that native
				ScriptCall("DOM_Keys", "DOMActorEnslave", { Var(a_target), Var(Settings::Text("AttentionPose")) });
			}
		}

		// --- DOM_SlaveManager.SlaveFamilyCheck / SlaveFamilyRansom (SM 720 / 746) -------------------------------------
		void SlaveFamilyCheck(RE::Actor* a_target)
		{
			if (!a_target) {
				return;
			}
			auto* player = Player();
			for (auto* slave : Slaves()) {
				if (!ActorAlias::Together(slave, player, 2000.0f)) {
					continue;
				}
				if (HasFamilyRel(a_target, slave) || RelRank(a_target, slave) >= 3) {
					const int type = FriendshipType(a_target, slave);
					if (auto* tmp = PropAlias(kManager, "slave_tmp")) {
						tmp->ForceRefTo(slave);
					}
					if (auto* tmp = PropAlias(kManager, "family_tmp")) {
						tmp->ForceRefTo(a_target);
					}
					Registry::SetRank(a_target, "DOMActorFamilyFaction", type);
					logger::info("family: {} {:08X} is the {} of slave {} {:08X} (type {})", Name(a_target), a_target->GetFormID(), RelationWord(a_target, type), Name(slave),
						slave->GetFormID(), type);
					return;
				}
			}
		}

		void SlaveFamilyRansom(RE::Actor* a_target)
		{
			auto* tmp = PropAlias(kManager, "slave_tmp");
			auto* slave = tmp ? tmp->GetActorReference() : nullptr;
			if (!a_target || !slave || !Registry::IsCaptive(slave)) {
				return;
			}
			const int        value = Ransom(a_target, slave);
			const RE::FormID target = a_target->GetFormID(), slaveId = slave->GetFormID();
			Ask(Forms::PropAs<RE::BGSMessage>(kCore, "DOMFamilyRansomMessage"), static_cast<float>(value), [target, slaveId, value](int a_button) {
				auto* t = ById(target);
				auto* s = ById(slaveId);
				if (!t || !s) {
					return;
				}
				if (a_button == 0) {
					GiveGold(Player(), value);
					RemoveGold(t, value);
					AdjustRelationship(t, s, true);
					logger::info("family: {} {:08X} ransomed {} {:08X} for {} gold", Name(t), t->GetFormID(), Name(s), s->GetFormID(), value);
					ReleaseRansomed(s, "ransomed");
				} else {
					AdjustRelationship(t, s, false);
				}
			});
		}

		// --- summons (C 10643-10760) ------------------------------------------------------------------------------------
		void SummonSlaves(RE::Actor* a_target, bool a_onlyFighters)
		{
			int n = 0;
			for (auto* a : Slaves()) {
				if (ToBeSummoned(a, a_onlyFighters)) {
					MoveTo(a, a_target);
					++n;
				}
			}
			if (Toggle("SummonPAHToggle")) {
				ScriptCall("DOM_PAH", "SummonSlaves", { Var(a_target), Var(a_onlyFighters) });
			}
			logger::info("family: {} slave(s) summoned{}", n, a_onlyFighters ? " (fighters)" : "");
		}

		// Deviation: a slaver's DOM_Actor state belongs to the slaver manager port; a slaver is summoned unless it is
		// tied (DOMActionTied), and "fighters only" asks its mind
		void SummonSlavers(RE::Actor* a_target, bool a_onlyFighters)
		{
			for (auto* a : Slavers()) {
				if (!Registry::In(a, "DOMActionTied") && (!a_onlyFighters || ShouldFight(a))) {
					MoveTo(a, a_target);
				}
			}
		}

		void SummonRunners(RE::Actor* a_target)
		{
			for (auto* a : Slaves()) {
				if (IsRunner(a)) {
					MoveTo(a, a_target);
				}
			}
			if (Toggle("SummonPAHToggle")) {
				ScriptCall("DOM_PAH", "SummonRunnerSlaves", { Var(a_target) });
			}
		}

		// C 10697. DoM bug, fixed: a slave following the player was moved to Game.GetPlayer() instead of the summoner.
		void SummonFollowerSlaves(RE::Actor* a_target)
		{
			for (auto* a : Slaves()) {
				const auto b = BehaviourOf(a);
				if (b == "follow_player") {
					MoveTo(a, a_target);
				} else if (b == "follow_trainer") {
					auto* trainer = ActorAlias::Trainer(a);
					if (trainer && BehaviourOf(trainer) == "follow_player") {
						MoveTo(a, a_target);
					}
				}
			}
			if (Toggle("SummonPAHToggle")) {
				ScriptCall("DOM_PAH", "SummonFollowerSlaves", { Var(a_target) });
			}
		}

		void SummonFollowerSlavers(RE::Actor* a_target)  // C 10722 (a following slaver: DOMActionFollowing)
		{
			for (auto* a : Slavers()) {
				if (Registry::In(a, "DOMActionFollowing")) {
					MoveTo(a, a_target);
				}
			}
		}

		void SummonFollowers(RE::Actor* a_target)  // C 10738
		{
			if (g.allFollowers.empty()) {
				FillNearby();
			}
			auto* guard = Forms::Get<RE::TESFaction>("DOMActionGuard");
			for (const auto id : g.allFollowers) {
				if (auto* a = ById(id); a && !(guard && Registry::In(a, guard))) {
					MoveTo(a, a_target);
				}
			}
		}

		// --- factions of a captive (C 9349-9850) ------------------------------------------------------------------------
		std::vector<RE::TESFaction*> g_saveFactions;  // SaveFactions.json formList "FactionsToSaveWhenCloning" (C 9349)

		void ReadSaveFactions()
		{
			g_saveFactions.clear();
			try {
				std::ifstream in(std::filesystem::current_path() / L"Data" / L"SKSE" / L"Plugins" / L"StorageUtilData" / L"Diary Of Mine" / L"SaveFactions.json");
				if (!in) {
					logger::info("family: SaveFactions.json is not there (WriteSaveFactions does not write data files here)");
					return;
				}
				const auto doc = nlohmann::json::parse(in, nullptr, false, true);
				const auto list = doc.is_object() ? doc.find("formList") : doc.end();
				if (!doc.is_object() || list == doc.end() || !list->is_object()) {
					return;
				}
				auto* data = RE::TESDataHandler::GetSingleton();
				for (const auto& [key, entries] : list->items()) {
					if (Lower(key) != "factionstosavewhencloning" || !entries.is_array()) {
						continue;
					}
					for (const auto& e : entries) {
						RE::TESFaction* faction = nullptr;
						if (e.is_string() && data) {  // "0xbaca28|DiaryOfMine.esm"
							const auto text = e.get<std::string>();
							const auto bar = text.find('|');
							if (bar != std::string::npos) {
								try {
									const auto id = static_cast<RE::FormID>(std::stoul(text.substr(0, bar), nullptr, 16));
									faction = data->LookupForm<RE::TESFaction>(id & 0x00FFFFFF, text.substr(bar + 1));
								} catch (const std::exception&) {
								}
							}
						}
						g_saveFactions.push_back(faction);
					}
				}
			} catch (const std::exception& e) {
				logger::error("family: SaveFactions.json could not be read ({})", e.what());
			}
		}

		// SaveFactions1 / SaveFactions2 (C ~9555): ranks of entries 0..127 / 128..255 (DOM_Util.GetFactionRankInt:
		// 0 for a non-member), -999 for a missing faction
		std::vector<std::int32_t> SaveFactions(RE::Actor* a_actor, std::size_t a_from)
		{
			std::vector<std::int32_t> out(128, 0);
			for (std::size_t i = 0; i < 128 && a_from + i < g_saveFactions.size(); ++i) {
				auto* f = g_saveFactions[a_from + i];
				out[i] = !f ? -999 : InOf(a_actor, f) ? RankOf(a_actor, f) : 0;
			}
			return out;
		}

		void RestoreFactions(RE::Actor* a_actor, const std::vector<std::int32_t>& a_one, const std::vector<std::int32_t>& a_two)  // C 9611
		{
			for (std::size_t i = 0; i < g_saveFactions.size() && i < 256; ++i) {
				const auto& src = i < 128 ? a_one : a_two;
				const auto  k = i % 128;
				auto*       f = g_saveFactions[i];
				if (!f || k >= src.size() || src[k] == -999) {
					continue;
				}
				src[k] <= 0 ? RemoveOf(a_actor, f) : SetRankOf(a_actor, f, src[k]);  // DOM_Util.SetFactionRankInt
			}
		}

		int Reaction(RE::TESFaction* a_faction, const RE::TESForm* a_other)  // Faction.GetReaction
		{
			if (!a_faction || !a_other) {
				return 0;
			}
			for (const auto* reaction : a_faction->reactions) {
				if (reaction && reaction->form == a_other) {
					return static_cast<int>(reaction->fightReaction);
				}
			}
			return 0;
		}

		bool IsEnemyFaction(RE::TESFaction* a_faction)  // C 9762
		{
			return a_faction &&
			       (Reaction(a_faction, Forms::Get<RE::TESFaction>("PlayerFaction")) == 1 || Reaction(a_faction, Forms::Get<RE::TESFaction>("CrimeFactionWhiterun")) == 1);
		}

		int RemoveFromEnemyFactions(RE::Actor* a_actor)  // C 9653
		{
			if (!a_actor || a_actor->IsPlayerRef()) {
				return 0;
			}
			std::vector<RE::TESFaction*> factions;
			a_actor->VisitFactions([&](RE::TESFaction* a_faction, std::int8_t a_rank) {
				if (a_faction && a_rank >= 0) {
					factions.push_back(a_faction);
				}
				return false;
			});
			int removed = 0;
			if (auto* enemy = Forms::Get<RE::TESFaction>("WEPlayerEnemy"); enemy && Util::InFaction(a_actor, enemy)) {
				Util::RemoveFromFaction(a_actor, enemy);
				++removed;
			}
			for (auto* f : factions) {
				if (IsEnemyFaction(f)) {
					RemoveOf(a_actor, f);
					++removed;
				}
			}
			return removed;
		}

		void CleanFactions(RE::Actor* a_actor)  // C 9772
		{
			if (!a_actor || a_actor->IsPlayerRef()) {
				return;
			}
			if (Registry::In(a_actor, "DOMBeingCaptured")) {
				if (auto* bard = Forms::Get<RE::TESFaction>("BardAudienceExcludedFaction")) {
					Util::SetRawRank(a_actor, bard, 1);
				}
			}
			// OBIS (soft): out of the faction, and the glowing pearl DoM gives back
			auto* data = RE::TESDataHandler::GetSingleton();
			RE::TESFaction* obis = SoftFaction(0x000FD4, "OBIS SE.esp");
			RE::AlchemyItem* pearl = nullptr;
			if (obis) {
				pearl = data->LookupForm<RE::AlchemyItem>(0x000FA8, "OBIS SE.esp");
			} else {
				obis = SoftFaction(0x01AE24, "Obis.esp");
			}
			if (obis && Util::InFaction(a_actor, obis)) {
				Util::RemoveFromFaction(a_actor, obis);
				if (auto* bound = pearl ? pearl->As<RE::TESBoundObject>() : nullptr) {
					a_actor->AddObjectToContainer(bound, nullptr, 1, nullptr);
				}
			}
			const int removed = RemoveFromEnemyFactions(a_actor);
			// DOMGenerator.RemoveExtraFactions(akRef, cleanExtraFaction): the generator port's native, by name
			ScriptCall("DOM_Generator", "RemoveExtraFactions", { Var(a_actor), Var(Toggle("CleanExtraFaction")) });
			// the slave factions of other mods (soft lookups, as DoM's Initialize found them)
			const std::pair<std::uint32_t, const char*> others[] = { { 0x0EBC66, "HydraSlaveFaction.esp" }, { 0x000D65, "SexSlavesForVanillaBandits.esp" },
				{ 0x000D65, "MoreBanditCamps - SexSlaves.esp" }, { 0x0218F2, "Immersive Wenches.esp" }, { 0x024FCE, "Immersive Wenches.esp" },
				{ 0x031918, "Immersive Wenches.esp" }, { 0x000A12, "Judgment Wenches.esp" }, { 0x000A05, "Judgment Wenches.esp" } };
			for (const auto& [id, plugin] : others) {
				if (auto* f = SoftFaction(id, plugin); f && Util::InFaction(a_actor, f)) {
					Util::RemoveFromFaction(a_actor, f);
				}
			}
			logger::info("family: factions of {} {:08X} cleaned ({} enemy faction(s))", Name(a_actor), a_actor->GetFormID(), removed);
		}

		void SetMoodFaction(RE::Actor* a_actor, std::string_view a_mood)  // C 9803, as written (the mind clears the others)
		{
			struct Row
			{
				std::string_view mood;
				const char*      faction;
				int              rank;
				const char*      second;
				int              secondRank;
			};
			static constexpr Row rows[] = { { "just_captured", "DOMMoodJustCaptured", 1, nullptr, 0 }, { "angry", "DOMMoodAngry", 1, nullptr, 0 },
				{ "defiant", "DOMMoodAngry", 2, nullptr, 0 }, { "jealous", "DOMMoodInlove", 3, "DOMMoodAngry", 3 }, { "afraid", "DOMMoodAfraid", 1, nullptr, 0 },
				{ "terrified", "DOMMoodAfraid", 2, nullptr, 0 }, { "scared", "DOMMoodAfraid", 3, nullptr, 0 }, { "ashamed", "DOMMoodAshamed", 1, nullptr, 0 },
				{ "proud", "DOMMoodAshamed", 2, nullptr, 0 }, { "insecure", "DOMMoodInlove", 4, "DOMMoodAshamed", 3 }, { "sad", "DOMMoodSad", 1, nullptr, 0 },
				{ "depressed", "DOMMoodInlove", 2, "DOMMoodSad", 2 }, { "shock", "DOMMoodShock", 1, nullptr, 0 }, { "broken", "DOMMoodBroken", 1, nullptr, 0 },
				{ "loyal", "DOMMoodLoyal", 1, nullptr, 0 }, { "inlove", "DOMMoodInlove", 1, nullptr, 0 }, { "fine", "DOMMoodHappy", 1, nullptr, 0 },
				{ "happy", "DOMMoodHappy", 2, nullptr, 0 }, { "charmed", "DOMMoodInlove", 0, "DOMMoodHappy", 3 } };
			if (!a_actor) {
				return;
			}
			for (const auto& r : rows) {
				if (r.mood == a_mood) {
					Registry::SetRank(a_actor, r.faction, r.rank);
					if (r.second) {
						Registry::SetRank(a_actor, r.second, r.secondRank);
					}
					return;
				}
			}
			Registry::SetRank(a_actor, "DOMMoodNeutral", 1);
		}

		// DOM_Core.GetActorGender (C 1638, the other half of this port) as CheckGender needs it, then DOM_Sexlab's treat-as
		void CheckGenderOf(RE::Actor* a_actor)  // C 9136 (CoreFamily::CheckGender)
		{
			if (!a_actor) {
				return;
			}
			int sex = Registry::Rank(a_actor, "DOMActorGender");
			if (sex < 0) {
				sex = Sex::GetGender(a_actor);
				Registry::SetRank(a_actor, "DOMActorGender", sex);
			}
			ScriptCall("DOM_Sexlab", sex % 2 == 0 ? "TreatAsMale" : "TreatAsFemale", { Var(a_actor) });
		}

		// C 8846 CloneOrNot (CoreFamily::CloneOrNot): the clean steps of a capture / recruit on the original - no copy is
		// made, so the origin indices (C 8878-8884) and the dead-NPC branch (C 8906) have nothing to carry over
		void CloneOrNotOf(RE::Actor* a)
		{
			if (!a) {
				return;
			}
			CleanFactions(a);  // C 8896
			if (Toggle("CleanCrimeFaction")) {  // C 8897-8903
				if (auto* crime = a->GetCrimeFaction()) {
					RE::TESFaction* none = nullptr;
					Pap(a, "SetCrimeFaction", std::move(none));
					RemoveOf(a, crime);
				}
				Registry::Remove(a, "DOMNoCleanCrimeFaction");
			}
			auto*       base = Base(a);
			const auto* person = Registry::Find(a);
			const bool  shared = !base || (person && person->Is(Registry::kSharedBase)) || (!base->IsUnique() && !base->IsDynamicForm());
			if (!shared && (Toggle("RemoveEssential") || Toggle("SetEssential"))) {  // C 8917-8923
				base->actorData.actorBaseFlags.reset(RE::ACTOR_BASE_DATA::Flag::kInvulnerable);
				if (Toggle("SetEssential")) {
					base->actorData.actorBaseFlags.set(RE::ACTOR_BASE_DATA::Flag::kEssential);
				} else {
					base->actorData.actorBaseFlags.reset(RE::ACTOR_BASE_DATA::Flag::kEssential);
				}
			}
		}

		// --- the slot bookkeeping of DOM_SlaveManager --------------------------------------------------------------------
		void UpdateActorArray(bool a_announce)  // SM 560: index factions (and the HUD line of the pool)
		{
			const auto slots = SlotsOf(kManager);
			int        counter = 0;
			for (std::size_t i = 0; i < slots.size(); ++i) {
				if (auto* a = slots[i] ? slots[i]->GetActorReference() : nullptr) {
					Registry::SetRank(a, "DOMActorIndexFaction", counter);
					Registry::SetRank(a, "DOMAliasIndexFaction", static_cast<int>(i));
					++counter;
				}
			}
			if (a_announce && Toggle("DebugMode")) {
				Notify(std::format("Diary Of Mine - Active slaves: {}/{}", counter, slots.size()));
			}
		}

		// SM 398 AddActor(akRef, last_anim, newActor): the content's and other mods' way to hand an NPC to the pool.
		// Deviation: Captivity::Enslave does the whole capture on the same NPC (the mind's AfterAssign included); an actor
		// added as "not new" (a transfer) skips the cowering of a new captive and follows the player.
		RE::Actor* AddActor(RE::Actor* a_actor, const std::string& a_anim, bool a_new)
		{
			if (!a_actor || a_actor->IsChild() || Registry::IsCaptive(a_actor) || SlotOfActor(a_actor)) {
				return nullptr;
			}
			auto* follower = Forms::Get<RE::TESFaction>("PlayerFollowerFaction");
			auto* current = Forms::Get<RE::TESFaction>("CurrentFollowerFaction");
			if ((follower && Util::InFaction(a_actor, follower)) || (current && Util::RawRank(a_actor, current) >= 0)) {
				return nullptr;
			}
			if (Pah::IsPlayerSlave(a_actor)) {
				ScriptCall("DOM_PAH", "ReleaseSlave", { Var(a_actor) });
			}
			if (Registry::In(a_actor, "DOMPlayerSlaverFaction") || Slavers::IsSlaver(a_actor)) {
				// SM 414 DOM01.GetSlaver / ReleaseSlaverAlias, now, in this frame: the queued Papyrus call ran after the
				// Enslave below and released the fresh captive (her new mind, alias state and slot went with it; review 19.12)
				Slavers::Release(a_actor);
			}
			ScriptCall("DOM_PAH", "ClearCanBeCaptured", { Var(a_actor) });
			if (!Registry::In(a_actor, "DOMActorGender")) {
				CheckGender(a_actor);
			}
			Captivity::Bind(a_actor);
			if (!Captivity::Enslave(a_actor, a_new ? Capture::How::ByForce : Capture::How::Trusting)) {
				return nullptr;
			}
			if (!a_new) {
				if (Mind::Has(a_actor)) {
					Mind::OnInformed(a_actor);
				}
				Captivity::SetBehaviour(a_actor, Behaviour::Follow, "added to the pool");
			} else if (!a_anim.empty()) {
				ActorCall(a_actor, "SetInitialBehaviour", { Var(a_anim) });
			}
			UpdateActorArray(false);
			logger::info("family: {} {:08X} added to the slave pool ({})", Name(a_actor), a_actor->GetFormID(), a_new ? "new" : "transfer");
			return a_actor;
		}

		// C 9913 MoveNPCToDOM: an NPC another mod hands over, as DoM: tied stays tied, else follows
		RE::Actor* MoveNPCToDOM(RE::Actor* a_actor)
		{
			if (!a_actor) {
				return nullptr;
			}
			if (Toggle("DebugMode")) {
				Hud("Transfering " + Name(a_actor) + " to DOM");
			}
			const bool tied = Registry::In(a_actor, "DOMActionTied");
			auto*      slave = AddActor(a_actor, "", false);
			if (!slave) {
				return nullptr;
			}
			if (tied) {
				Captivity::TieUp(slave, "transfer: tied");
			} else {
				Captivity::SetBehaviour(slave, Behaviour::Follow, "transfer: follow");
			}
			if (auto* aygas = RE::TESDataHandler::GetSingleton()->LookupForm<RE::TESQuest>(0x00182B, "PAH_AndYouGetASlave.esp")) {
				Vm::CallMethod(aygas, "aygasCoreScript", "ForceCheckSlavesNearPlayer", Vm::Callback{});
			}
			return slave;
		}

		void ReturnSlot(C& a_call, RE::Actor* a_actor) { a_call.ReturnScript(ScriptOf(SlotOfActor(a_actor))); }

		// --- leash framework (C 10962-11016): the mod events arrive natively ---------------------------------------------
		void LeashPulled(RE::Actor* a_leashed, bool a_ragdoll)
		{
			if (!a_leashed || !Registry::IsCaptive(a_leashed)) {
				return;
			}
			ActorCall(a_leashed, a_ragdoll ? "TripAndFallByLeash" : "PulledByLeash");
			const RE::FormID id = a_leashed->GetFormID();
			RE::Actor*       leashed = a_leashed;
			Vm::CallStatic("LeashFramework", "GetLeashHolder", Vm::OnResult([id](RE::BSScript::Variable a_holder) {
				auto* holder = a_holder.IsObject() ? a_holder.Unpack<RE::Actor*>() : nullptr;
				const RE::FormID hid = holder ? holder->GetFormID() : 0;
				SKSE::GetTaskInterface()->AddTask([id, hid] {
					auto* a = ById(id);
					auto* h = ById(hid);
					if (a && h) {
						ActorCall(a, "EnterFollowTarget", { Var(h) });
						logger::info("family: {} {:08X} pulled by the leash of {} {:08X}", Name(a), id, Name(h), hid);
					}
				});
			}),
				std::move(leashed));
		}

		class LeashSink final : public RE::BSTEventSink<SKSE::ModCallbackEvent>
		{
		public:
			RE::BSEventNotifyControl ProcessEvent(const SKSE::ModCallbackEvent* a_event, RE::BSTEventSource<SKSE::ModCallbackEvent>*) override
			{
				if (!a_event || !a_event->sender) {
					return RE::BSEventNotifyControl::kContinue;
				}
				const std::string_view name = a_event->eventName.c_str() ? a_event->eventName.c_str() : "";
				const bool             pulled = name == "LeashFramework_OnActorPulled";
				if (pulled || name == "LeashFramework_OnActorRagdollPulled") {
					const RE::FormID id = a_event->sender->GetFormID();
					SKSE::GetTaskInterface()->AddTask([id, pulled] { LeashPulled(ById(id), !pulled); });
				}
				return RE::BSEventNotifyControl::kContinue;
			}
		};

		// --- name generator (C 9054): Names\<Gender><Race>.txt (a JSON array), then PAHE's, then by gender only -------
		std::string NameFor(RE::Actor* a_actor)
		{
			if (!a_actor) {
				return "";
			}
			std::string gender;
			if (const int rank = Registry::Rank(a_actor, "DOMActorGender"); rank >= 0) {
				gender = rank % 2 == 0 ? "Male" : "Female";
			} else {
				auto* base = Base(a_actor);
				gender = base && base->GetSex() == RE::SEX::kFemale ? "Female" : "Male";
			}
			auto*             race = a_actor->GetRace();
			const std::string raceName = race && race->GetFullName() ? race->GetFullName() : "";
			const auto        data = std::filesystem::current_path() / L"Data";
			const std::filesystem::path files[] = { data / L"SKSE" / L"Plugins" / L"StorageUtilData" / L"Diary Of Mine" / L"Names" / (gender + raceName + ".txt"),
				data / L"PAHE" / (gender + raceName + ".txt"), data / L"SKSE" / L"Plugins" / L"StorageUtilData" / L"Diary Of Mine" / L"Names" / (gender + ".txt"),
				data / L"PAHE" / (gender + ".txt") };
			for (const auto& file : files) {
				std::error_code ec;
				if (!std::filesystem::exists(file, ec)) {
					continue;
				}
				try {
					std::ifstream in(file);
					const auto    doc = nlohmann::json::parse(in, nullptr, false, true);
					if (doc.is_array() && !doc.empty()) {
						const auto& pick = doc[static_cast<std::size_t>(Mind::RandomInt(0, static_cast<int>(doc.size()) - 1))];
						if (pick.is_string() && !pick.get<std::string>().empty()) {
							return pick.get<std::string>();
						}
					}
				} catch (const std::exception& e) {
					logger::error("family: {} could not be read ({})", file.filename().string(), e.what());
				}
			}
			logger::info("family: no name found for {} {} {}", gender, raceName, Name(a_actor));
			return Name(a_actor);
		}

		// --- DoActorToJoinSexlab (C 10397): an NPC joins the scene of the slave DOM_Core keeps in join slot 1 ----------
		void DoActorToJoinSexlab(RE::Actor* a_target)
		{
			auto* slave = Sex::JoinActor(0);
			if (!a_target || !slave) {
				return;
			}
			const int accept = WillingToHaveSexWith(a_target, slave);
			if (accept < 1) {
				return;
			}
			bool      aggro = false, threesome = false;
			const int rank = Registry::Rank(slave, "DOMSexlabLoadSlave");
			int       scene = 0;
			switch (rank) {
			case 6:  // 4some without the player
			case 5:  // threesome without the player
				scene = 15, aggro = true, threesome = true;
				break;
			case 4:
				scene = 14, aggro = true, threesome = true;
				break;
			case 3:
				scene = 13, aggro = true, threesome = true;
				break;
			case 2:
				scene = 12, aggro = true;
				break;
			case 1:
				scene = 11;
				break;
			default:
				break;
			}
			if (scene) {
				Registry::SetRank(slave, "DOMSexlabLoadSlave", scene);
				if (auto* global = Forms::PropAs<RE::TESGlobal>(kCore, "DOM_SexlabLoadSlave")) {
					global->value = static_cast<float>(scene);
				}
			}
			RE::Actor* target = a_target;
			if (threesome) {
				ActorCall(slave, "StartSexWith3ANP", { Var(target), Var(std::string{}), Var(accept >= 2), Var(std::string{}) });
			} else if (accept >= 2) {
				ActorCall(slave, "StartSexWithNPC", { Var(target), Var(std::string{}), Var(true), Var(std::string{}) });
			} else if (aggro) {
				ActorCall(slave, "StartSexWithNPC", { Var(target), Var(std::string("Missionary")), Var(true), Var(std::string{}) });
			} else {
				ActorCall(slave, "StartSexWithNPC", { Var(target), Var(std::string{}), Var(false), Var(std::string{}) });
			}
			logger::info("family: {} {:08X} joins the scene of {} {:08X} (answer {}, scene rank {})", Name(a_target), a_target->GetFormID(), Name(slave), slave->GetFormID(),
				accept, scene);
		}

		void DoLocationChangeImpl()  // C 10858
		{
			// UnsetAsVictim(currentVictim): Interactions' handler of that native, for the captive that is the victim
			for (auto* a : Slaves()) {
				if (Registry::In(a, "DOMActorIsVictim")) {
					ScriptCall(kCore, "UnsetAsVictim", { ScriptVar(a) });
				}
			}
			// ReCheckFollowFriendships / ReCheckDistantFriendships: ActorAlias checks every captive's friendships about
			// every game hour (FriendshipTick); a location change re-checks the ones near the player at once
			if (Toggle("FriendFollowToggle")) {
				auto* player = Player();
				for (auto* a : Slaves()) {
					if (auto* s = ActorAlias::Find(a); s && ActorAlias::Together(player, a, 2000.0f)) {
						ActorAlias::FriendshipTick(a, *s);
					}
				}
			}
			CheckForceGreetImpl();
		}
	}

	void DoLocationChange() { DoLocationChangeImpl(); }
	void CheckForceGreet() { CheckForceGreetImpl(); }

	void RecleanFactions(RE::Actor* a_actor)  // A 9483-9488, the faction steps of DOM_Actor.CleanFactions
	{
		if (!a_actor || a_actor->IsPlayerRef()) {
			return;
		}
		RE::TESFaction* none = nullptr;
		Pap(a_actor, "SetCrimeFaction", std::move(none));  // A 9483
		const auto save1 = SaveFactions(a_actor, 0);         // A 9484
		const auto save2 = SaveFactions(a_actor, 128);       // A 9485
		CleanFactions(a_actor);                              // A 9486 DOM01.CleanFactions (C 9772)
		// A 9487 RemoveFromAllFactions, on the factions the game holds. The DoM factions live in the Registry here: those
		// the engine reads are mirrored into the game (stripped here too, put back below); the rest exist only in the
		// sheet and are not touched.
		// Deviation: in DoM a DoM faction missing from SaveFactions.json was lost as well; the Registry sheet is the
		// captive's whole state here (behaviour, mood, flags - DoM kept behaviour and mood by hand, A 9481/9495), so it
		// stays.
		std::vector<RE::TESFaction*> all;
		a_actor->VisitFactions([&](RE::TESFaction* a_faction, std::int8_t a_rank) {
			if (a_faction && a_rank >= 0) {
				all.push_back(a_faction);
			}
			return false;
		});
		for (auto* f : all) {
			Forms::RemoveFaction(a_actor, f);
		}
		RestoreFactions(a_actor, save1, save2);  // A 9488
		Registry::Project(a_actor);              // the mirrored DoM factions back into the game
		logger::info("family: {} {:08X} recleaned - {} faction(s) stripped, the saved DoM factions restored", Name(a_actor), a_actor->GetFormID(), all.size());
	}

	void Define()
	{
		const auto Co = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Core", a_fn, std::move(a_handler)); };
		const auto M = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_SlaveManager", a_fn, std::move(a_handler)); };

		// --- family predicates (C 7558-7776) ------------------------------------------------------------------------------
		Co("HasSpouse", [](C& c) { c.Return(HasAssoc(c.Arg<RE::Actor*>(0), Assoc("pSpouse"), nullptr)); });   // C 7558
		Co("HasLover", [](C& c) { c.Return(HasAssoc(c.Arg<RE::Actor*>(0), Assoc("pCourting"), nullptr)); });  // C 7565
		Co("HasFamily", [](C& c) { c.Return(HasFamilyRel(c.Arg<RE::Actor*>(0), nullptr)); });                // C 7572
		Co("IsFamily", [](C& c) {  // C 7579
			auto* o = c.Arg<RE::Actor*>(1);
			c.Return(o && HasFamilyRel(c.Arg<RE::Actor*>(0), o));
		});
		Co("IsFriend", [](C& c) { c.Return(RelRank(c.Arg<RE::Actor*>(0), c.Arg<RE::Actor*>(1)) >= 1); });  // C 7586
		Co("IsLover", [](C& c) { c.Return(IsLover(c.Arg<RE::Actor*>(0), c.Arg<RE::Actor*>(1))); });
		Co("IsCourting", [](C& c) { c.Return(IsCourting(c.Arg<RE::Actor*>(0), c.Arg<RE::Actor*>(1))); });
		Co("IsCourted", [](C& c) { c.Return(IsCourted(c.Arg<RE::Actor*>(0), c.Arg<RE::Actor*>(1))); });
		Co("IsSpouse", [](C& c) { c.Return(IsSpouse(c.Arg<RE::Actor*>(0), c.Arg<RE::Actor*>(1))); });
		Co("IsSibling", [](C& c) { c.Return(HasAssoc(c.Arg<RE::Actor*>(0), Assoc("pSibling"), c.Arg<RE::Actor*>(1))); });           // C 7667
		Co("IsInlawSibling", [](C& c) { c.Return(HasAssoc(c.Arg<RE::Actor*>(0), Assoc("pInLawBrotherSister"), c.Arg<RE::Actor*>(1))); });  // C 7674
		Co("IsCousin", [](C& c) { c.Return(HasAssoc(c.Arg<RE::Actor*>(0), Assoc("pCousin"), c.Arg<RE::Actor*>(1))); });             // C 7681
		struct Sided
		{
			const char* function;
			const char* assoc;
			bool        parent;
		};
		static constexpr Sided sided[] = { { "IsParent", "pParent", true }, { "IsChild", "pParent", false }, { "IsInLawParent", "pInLawParent", true },
			{ "IsInLawChild", "pInLawParent", false }, { "IsGrandParent", "pGrandParent", true }, { "IsGrandChild", "pGrandParent", false },
			{ "IsGreatGrandParent", "pGreatGrandParent", true }, { "IsGreatGrandChild", "pGreatGrandParent", false }, { "IsAuntUncle", "pUncleAunt", true },
			{ "IsNieceNephew", "pUncleAunt", false }, { "IsGreatAuntUncle", "pGreatAuntUncle", true }, { "IsGreatNieceNephew", "pGreatAuntUncle", false },
			{ "IsInLawAuntUncle", "pInLawAuntUncle", true }, { "IsInLawNieceNephew", "pInLawAuntUncle", false } };
		for (const auto& s : sided) {  // C 7631-7776
			Shim::On("DOM_Core", s.function, [s](C& c) { c.Return(AssocSide(c.Arg<RE::Actor*>(0), c.Arg<RE::Actor*>(1), s.assoc, s.parent)); });
		}
		Co("GetFriendshipType", [](C& c) { c.Return(static_cast<std::int32_t>(FriendshipType(c.Arg<RE::Actor*>(0), c.Arg<RE::Actor*>(1)))); });  // C 7778
		Co("isFamilyOrFriend", [](C& c) { c.Return(IsFamilyOrFriend(c.Arg<RE::Actor*>(0), c.Arg<RE::Actor*>(1))); });                             // C 8096
		Co("mightHaveFamilyOrFriend", [](C& c) { c.Return(MightHaveFamilyOrFriend(c.Arg<RE::Actor*>(0))); });                                     // C 8080
		Co("IsToCheckForFamily", [](C& c) { c.Return(IsToCheckForFamily(c.Arg<RE::Actor*>(0))); });                                              // C 8106
		Co("IsFollower", [](C& c) { c.Return(IsFollower(c.Arg<RE::Actor*>(0))); });                                                              // C 8156
		Co("IsWaitingForPlayer", [](C& c) {  // C 8189
			auto* a = c.Arg<RE::Actor*>(0);
			auto* av = a ? a->AsActorValueOwner() : nullptr;
			c.Return(av && av->GetActorValue(RE::ActorValue::kWaitingForPlayer) != 0.0f);
		});

		// --- the nearby lists (C 7866-8070) -------------------------------------------------------------------------------
		const auto actors = [](const std::vector<RE::FormID>& a_ids) {
			std::vector<RE::Actor*> out;
			for (const auto id : a_ids) {
				out.push_back(ById(id));
			}
			return out;
		};
		Shim::On("DOM_Core", "get:nearby_actors", [actors](C& c) { c.Return(actors(g.actors)); });
		Shim::On("DOM_Core", "get:nearby_followers", [actors](C& c) { c.Return(actors(g.followers)); });
		Shim::On("DOM_Core", "get:all_followers", [actors](C& c) { c.Return(actors(g.allFollowers)); });
		Shim::On("DOM_Core", "get:nearby_family", [actors](C& c) { c.Return(actors(g.family)); });
		// the DOM_Actor[] lists: no script of 8.5.6f reads them (only DOM_Core itself did); an array of alias script
		// objects cannot be built from here, so they answer None (an empty array to Papyrus) - the lists live natively
		for (const char* name : { "get:nearby_slaves", "get:nearby_slaves_pwf", "get:nearby_actors_family" }) {
			Shim::On("DOM_Core", name, [](C&) {});
		}
		Co("FillNearbySlavesAndActors", [](C&) { FillNearby(); });
		Co("ActorHasFamilyNearby", [](C& c) { c.ReturnScript(ScriptOf(SlotOfActor(SlaveOfFamily(c.Arg<RE::Actor*>(0))))); });
		Co("SlaveHasFamilyNearby", [](C& c) { c.Return(FamilyOfSlave(ScriptActor(c, 0))); });
		Co("AddToFollowersList", [](C& c) { AddToFollowers(c.Arg<RE::Actor*>(0)); });
		Co("RemoveFromFollowersList", [](C& c) { RemoveFromFollowers(c.Arg<RE::Actor*>(0)); });
		Co("CheckForFamilyAround", [](C&) { CheckForFamilyAround(); });

		// --- the family dialogue (C 8251-8686); the fragments pass the slave as its DOM_Actor ------------------------------
		Co("NPCFamilyKeep", [](C& c) { FamilyKeep(c.Arg<RE::Actor*>(0), ScriptActor(c, 1)); });
		Co("NPCFamilyAccept", [](C& c) { FamilyAccept(c.Arg<RE::Actor*>(0), ScriptActor(c, 1)); });
		Co("NPCFamilyFear", [](C& c) { FamilyFear(c.Arg<RE::Actor*>(0), ScriptActor(c, 1)); });
		Co("NPCFamilyRecruitOffer", [](C& c) { FamilyRecruitOffer(c.Arg<RE::Actor*>(0), ScriptActor(c, 1)); });
		Co("NPCFamilyRecruit", [](C& c) { FamilyRecruit(c.Arg<RE::Actor*>(0), ScriptActor(c, 1)); });
		Co("NPCFamilyOffer", [](C& c) { FamilyOffer(c.Arg<RE::Actor*>(0), ScriptActor(c, 1)); });
		Co("NPCFamilyPay", [](C& c) { FamilyPay(c.Arg<RE::Actor*>(0), ScriptActor(c, 1)); });
		Co("NPCFamilyRansomOffer", [](C& c) { FamilyRansomOffer(c.Arg<RE::Actor*>(0), ScriptActor(c, 1)); });
		Co("NPCFamilyRansomPay", [](C& c) { FamilyRansomPay(c.Arg<RE::Actor*>(0), ScriptActor(c, 1)); });
		Co("NPCFamilyFree", [](C& c) { FamilyFree(c.Arg<RE::Actor*>(0), ScriptActor(c, 1)); });
		Co("NPCFamilyForgetIt", [](C& c) { FamilyForgetIt(c.Arg<RE::Actor*>(0)); });
		Co("NPCFamilyAbduct", [](C& c) { FamilyAbduct(c.Arg<RE::Actor*>(0), ScriptActor(c, 1), c.Arg<bool>(2)); });
		Co("NPCClearForceGreet", [](C& c) { ClearForceGreet(c.Arg<RE::Actor*>(0)); });
		Co("NPCStartForceGreet", [](C& c) { StartForceGreet(c.Arg<RE::Actor*>(0), c.Arg<RE::Actor*>(1)); });
		Co("NPCStopForceGreet", [](C& c) { StopForceGreet(c.Arg<RE::Actor*>(0)); });
		Co("NPCCheckForceGreet", [](C&) { CheckForceGreetImpl(); });
		// C 3205 / 3235: the wrappers loop over the slave managers; extra managers do not exist here
		Co("SlaveFamilyCheck", [](C& c) {
			auto* t = c.Arg<RE::Actor*>(0);
			if (!t) {
				return;
			}
			Personality::Ensure(t);  // GetNPCTraits: fills the potential slaver faction
			if (t->GetFormID() == g.inDialogue) {
				return;  // avoid double checking
			}
			g.inDialogue = t->GetFormID();
			SlaveFamilyCheck(t);
		});
		Co("SlaveFamilyRansom", [](C& c) {
			auto* t = c.Arg<RE::Actor*>(0);
			g.inDialogue = t ? t->GetFormID() : 0;
			SlaveFamilyRansom(t);
		});

		// --- friendships and witnesses (C 8689-8836) ---------------------------------------------------------------------
		Co("ReCheckFollowFriendships", [](C&) {  // C 8689: the captives near the player (ActorAlias's own check, at once)
			if (!Toggle("FriendFollowToggle")) {
				return;
			}
			for (auto* a : Slaves()) {
				if (auto* s = ActorAlias::Find(a); s && ActorAlias::Together(Player(), a, 2000.0f)) {
					ActorAlias::FriendshipTick(a, *s);
				}
			}
		});
		Co("ReCheckDistantFriendships", [](C&) {  // C 8753: every captive, at most once a game day
			const float now = ActorAlias::GameDays();
			if (!Toggle("FriendDistantToggle") || now - g.distantFriendTime < 1.0f) {
				return;
			}
			g.distantFriendTime = now;
			for (auto* a : Slaves()) {
				if (auto* s = ActorAlias::Find(a)) {
					ActorAlias::FriendshipTick(a, *s);
				}
			}
		});
		Co("TrainWitnesses", [](C& c) {  // C 8809: every attentive captive within 2000 units learns from it
			auto*             victim = ScriptActor(c, 0);
			const int         reason = c.Arg<std::int32_t>(1);
			const std::string type = c.Arg<std::string>(2);
			const float       amount = c.Arg<float>(3);
			if (!victim) {
				return;
			}
			const bool publicType = type == "public_humiliation" || type == "to be sacrificed";
			for (auto* other : Slaves()) {
				auto* s = ActorAlias::Find(other);
				if (other == victim || !s || !(s->attentive || publicType) || !ActorAlias::Together(victim, other, 2000.0f)) {
					continue;
				}
				ActorCall(other, "TrainWitness", { ScriptVar(victim), Var(amount), Var(static_cast<std::int32_t>(reason)), Var(type) });
			}
		});

		// --- clones: none are made (the captive stays the same NPC; the clone settings are marked dropped) ---------------
		Co("GetPreviousOccupation", [](C& c) {  // C 8838
			auto* a = c.Arg<RE::Actor*>(0);
			auto* base = Base(a);
			c.Return(std::string(base && base->GetName() && *base->GetName() ? base->GetName() : a ? a->GetDisplayFullName() : ""));
		});
		Co("CloneOrNot", [](C& c) {  // C 8846: the clean steps of a capture, on the original
			auto* a = c.Arg<RE::Actor*>(0);
			if (!a) {
				return;
			}
			CloneOrNotOf(a);
			c.Return(a);
		});
		// C 9171 / 8983: the original itself
		for (const char* name : { "CloneActor", "CloneAndCopyActor" }) {
			Shim::On("DOM_Core", name, [](C& c) { c.Return(c.Arg<RE::Actor*>(0)); });
		}
		Co("ReCloneActor", [](C& c) {  // C 9279 "[Re-clone]": there is no copy to make again
			auto* a = c.Arg<RE::Actor*>(0);
			if (a) {
				Notify(Name(a) + " is the original person, not a copy: nothing to re-clone");
				logger::info("family: ReCloneActor on {} {:08X} - no clones are made by Chains of Dominion", Name(a), a->GetFormID());
			}
		});
		Co("prepareClone", [](C&) {});                          // C 9252: clone only (spells and tattoos of a copy)
		Co("copySexStats", [](C&) {});                          // C 9720: clone only
		Co("copyFactions", [](C&) {});                          // C 9738: clone only
		Co("transferNode", [](C& c) { c.Return(false); });      // C 9990: clone only (SetTransferNodeToggle is dropped)
		Co("cleanActor", [](C& c) {                             // C 9128: RemoveFromAllFactions of a COPY - never of a kept NPC
			auto* a = c.Arg<RE::Actor*>(0);
			logger::info("family: cleanActor on {:08X} refused - it strips every faction of a copy, and no copy exists", a ? a->GetFormID() : 0);
		});
		Co("CheckSameActorBase", [](C& c) {  // C 9686: another slave or slaver of the same base
			auto* a = c.Arg<RE::Actor*>(0);
			auto* base = Base(a);
			bool  same = false;
			for (const auto& list : { Slaves(), Slavers() }) {
				for (auto* o : list) {
					same = same || (o != a && base && Base(o) == base);
				}
			}
			c.Return(same);
		});
		Co("GetValidActorBase", [](C& c) { c.Return(Base(c.Arg<RE::Actor*>(0))); });  // C 9145 (clone only: the actor's base)
		Co("IsSimilarActorBase", [](C& c) {  // C 9155: sex and race (the face presets are not compared)
			auto* a = c.Arg<RE::TESNPC*>(0);
			auto* b = c.Arg<RE::TESNPC*>(1);
			c.Return(a && b && a->GetSex() == b->GetSex() && a->GetRace() == b->GetRace());
		});
		Co("CheckNiOverride", [](C& c) { c.Return(REX::W32::GetModuleHandleW(L"skee64.dll") != nullptr); });  // C 9986
		Co("GetOBodyPreset", [](C& c) {  // C 8929: the preset is not read back natively (StorageUtil of OBody)
			auto* a = c.Arg<RE::Actor*>(0);
			auto* base = Base(a);
			const bool female = base && base->GetSex() == RE::SEX::kFemale;
			c.Return(std::string(!(female ? Toggle("SetOBodyPresetToggleF") : Toggle("SetOBodyPresetToggleM")) ? "Undefined" :
			                     a && !a->HasKeywordString("ActorTypeNPC")                                        ? "creature" :
			                                                                                                         "Unknown Preset"));
		});
		Co("SetOBodyPreset", [](C& c) {  // C 8958
			auto*       a = c.Arg<RE::Actor*>(0);
			const auto  preset = c.Arg<std::string>(1);
			auto*       base = Base(a);
			auto*       data = RE::TESDataHandler::GetSingleton();
			const bool  female = base && base->GetSex() == RE::SEX::kFemale;
			if (!a || preset.empty() || !(female ? Toggle("SetOBodyPresetToggleF") : Toggle("SetOBodyPresetToggleM")) || !a->HasKeywordString("ActorTypeNPC") ||
				!data || !data->LookupModByName("OBody.esp")) {
				return;
			}
			RE::Actor* actor = a;
			Vm::CallStatic("OBodyNative", "ApplyPresetByName", Vm::Callback{}, std::move(actor), std::string(preset));
		});
		Co("NameGenerator", [](C& c) { c.Return(NameFor(c.Arg<RE::Actor*>(0))); });  // C 9054

		// --- factions (C 9349-9850) ------------------------------------------------------------------------------------
		Co("ReadSaveFactions", [](C&) { ReadSaveFactions(); });
		// C 9370: DoM wrote SaveFactions.json when it was missing; the file ships with Diary of Mine, data files are not
		// written by this plugin
		Co("WriteSaveFactions", [](C&) {
			if (g_saveFactions.empty()) {
				logger::info("family: WriteSaveFactions - SaveFactions.json is missing and is not written natively");
			}
		});
		Co("SaveFactions1", [](C& c) { c.Return(SaveFactions(c.Arg<RE::Actor*>(0), 0)); });
		Co("SaveFactions2", [](C& c) { c.Return(SaveFactions(c.Arg<RE::Actor*>(0), 128)); });
		Co("RestoreFactions", [](C& c) { RestoreFactions(c.Arg<RE::Actor*>(0), c.Arg<std::vector<std::int32_t>>(1), c.Arg<std::vector<std::int32_t>>(2)); });
		Co("RemoveFromEnemyFactions", [](C& c) { RemoveFromEnemyFactions(c.Arg<RE::Actor*>(0)); });
		Co("IsEnemyFaction", [](C& c) { c.Return(IsEnemyFaction(c.Arg<RE::TESFaction*>(0))); });
		Co("CleanFactions", [](C& c) { CleanFactions(c.Arg<RE::Actor*>(0)); });
		Co("SetMoodFaction", [](C& c) { SetMoodFaction(c.Arg<RE::Actor*>(0), c.Arg<std::string>(1)); });
		Co("PrintAllFactions", [](C& c) {  // C 10203
			auto* a = c.Arg<RE::Actor*>(0);
			if (!a) {
				return;
			}
			a->VisitFactions([a](RE::TESFaction* a_faction, std::int8_t a_rank) {
				if (a_faction) {
					logger::info("DOM_Core: PrintAllFactions {} {:08X}: {:08X} {} rank {}", Name(a), a->GetFormID(), a_faction->GetFormID(), a_faction->GetFullName(), a_rank);
				}
				return false;
			});
		});
		Co("CheckGender", [](C& c) { CheckGender(c.Arg<RE::Actor*>(0)); });

		// --- moving actors between pools (C 9851-9950) -----------------------------------------------------------------
		Co("MoveActorToDOMx", [](C& c) {  // C 9851: only pool 0 exists (no extra slave managers)
			auto*     a = c.Arg<RE::Actor*>(0);
			const int pool = c.Arg<std::int32_t>(1);
			if (a && pool > 0) {
				Notify("There are no extra slave pools");
				logger::info("family: MoveActorToDOMx {:08X} to pool {} - extra slave managers are not supported", a->GetFormID(), pool);
			}
		});
		Co("MoveActorToPAH", [](C& c) {  // C 9886
			auto* a = c.Arg<RE::Actor*>(0);
			if (a && !Pah::IsPlayerSlave(a)) {
				ScriptCall("DOM_PAH", "MoveActorToPAH", { ScriptVar(a) });
			}
		});
		Co("MoveActorToDOM", [](C& c) {  // C 9899
			auto* a = c.Arg<RE::Actor*>(0);
			if (!a) {
				return;
			}
			if (Pah::IsPlayerSlave(a)) {  // DOMPAH.MoveActorToDOM(PAH.GetSlave(a)): the PAH transfer is not ported (Pah.h)
				Notify("Moving a Paradise Halls slave to Diary of Mine is not ported yet");
				logger::info("family: MoveActorToDOM {:08X} - a PAH slave transfer is not ported", a->GetFormID());
				return;
			}
			MoveNPCToDOM(a);
		});
		Co("MoveNPCToDOM", [](C& c) { ReturnSlot(c, MoveNPCToDOM(c.Arg<RE::Actor*>(0))); });  // C 9913
		Co("AddSlave", [](C& c) { ReturnSlot(c, AddActor(c.Arg<RE::Actor*>(0), "", false)); });  // C 10559
		Co("AddSlaver", [](C& c) {  // C 10563: DOM01 (the slaver manager, another port) - called by name; None now
			ScriptCall("DOM_SlaverManager", "AddActor", { Var(c.Arg<RE::Actor*>(0)), Var(false) });
		});

		// --- orders and states (C 9952-10260) --------------------------------------------------------------------------
		// C 9952 / 9957. DoM bug, fixed: GetActor(akRef).mind was read without a None check (a non-slave errored)
		Co("CommandDoCombat", [](C& c) {
			if (auto* m = Mind::Find(c.Arg<RE::Actor*>(0)); m && Registry::IsCaptive(c.Arg<RE::Actor*>(0))) {
				m->set_should_fight_for_player(true);
			}
		});
		Co("CommandNoLongerDoCombat", [](C& c) {
			if (auto* m = Mind::Find(c.Arg<RE::Actor*>(0)); m && Registry::IsCaptive(c.Arg<RE::Actor*>(0))) {
				m->set_should_fight_for_player(false);
			}
		});
		Co("VictimState", [](C& c) {  // C 9962
			auto*       t = c.Arg<RE::Actor*>(0);
			const auto* state = t ? t->AsActorState() : nullptr;
			std::string out;
			if (!t) {
			} else if (Forms::IsDeadState(t)) {
				out = "Dead";
			} else if (Sex::IsActorActive(t)) {
				out = "Sex";
			} else if (state && state->IsBleedingOut()) {
				out = "Bleedout";
			} else if (state && state->GetSitSleepState() == RE::SIT_SLEEP_STATE::kIsSleeping) {
				out = "Sleeping";
			} else if (t->IsInCombat()) {
				out = "Fighting";
			}
			c.Return(std::move(out));
		});
		// C 9978 DOMGenerator.IsVampire(akTarget, ""): the vanilla Vampire keyword (Deviation: the generator's race lists
		// are another port's)
		Co("isVampire", [](C& c) {
			auto* a = c.Arg<RE::Actor*>(0);
			c.Return(a && a->HasKeywordString("Vampire"));
		});
		Co("GetWeatherType", [](C& c) {  // C 10224: -2 inside, else Weather.GetClassification (-1 none)
			auto* a = c.Arg<RE::Actor*>(0);
			if (!a || (a->GetParentCell() && a->GetParentCell()->IsInteriorCell())) {
				c.Return(std::int32_t{ -2 });
				return;
			}
			auto*        sky = RE::Sky::GetSingleton();
			auto*        weather = sky ? sky->currentWeather : nullptr;
			std::int32_t cls = -1;
			if (weather) {
				const auto f = weather->data.flags;
				cls = f.any(RE::TESWeather::WeatherDataFlag::kPleasant) ? 0 : f.any(RE::TESWeather::WeatherDataFlag::kCloudy) ? 1 :
				      f.any(RE::TESWeather::WeatherDataFlag::kRainy)    ? 2 :
				      f.any(RE::TESWeather::WeatherDataFlag::kSnow)     ? 3 :
				                                                          -1;
			}
			c.Return(cls);
		});
		Co("GetActorToJoin", [](C& c) { c.ReturnScript(ScriptOf(SlotOfActor(ActorAlias::ActorToJoin()))); });  // C 10260
		Co("DoActorToJoinSexlab", [](C& c) { DoActorToJoinSexlab(c.Arg<RE::Actor*>(0)); });

		// --- pose markers and leash points (C 10568-10640) ----------------------------------------------------------------
		Co("ResetPoseMarkers", [](C&) {  // C 10568 (slaves; a slaver's marker is the slaver port's)
			for (auto* a : Slaves()) {
				if (auto* s = ActorAlias::Find(a)) {
					ActorAlias::DeleteRef(s->poseMarker);
					ActorCall(a, "SetPoseMarkerAtPosition");
				}
			}
		});
		// DOM_Actor.leash_point is set by nothing in 8.5.6f (contract 2.5): no DoM slave holds a leash point
		Co("LeashPointInUse", [](C& c) { c.Return(false); });  // C 10615
		Co("IsLeashPointInUse", [](C& c) { c.Return(false); });  // C 10602 (DOM_PAH's check is not ported: "not in use")
		Co("ClearLeashPoint", [](C& c) {                         // C 10627
			if (Pah::Has()) {
				ScriptCall("DOM_PAH", "ClearLeashPoint", { Var(c.Arg<RE::TESObjectREFR*>(0)) });
			}
		});

		// --- summons (C 10643-10827) --------------------------------------------------------------------------------------
		Co("SummonSlaves", [](C& c) { SummonSlaves(c.Arg<RE::Actor*>(0), c.Arg<bool>(1)); });
		Co("SummonSlavers", [](C& c) { SummonSlavers(c.Arg<RE::Actor*>(0), c.Arg<bool>(1)); });
		Co("SummonRunnerSlaves", [](C& c) { SummonRunners(c.Arg<RE::Actor*>(0)); });
		Co("SummonFollowerSlaves", [](C& c) { SummonFollowerSlaves(c.Arg<RE::Actor*>(0)); });
		Co("SummonFollowerSlavers", [](C& c) { SummonFollowerSlavers(c.Arg<RE::Actor*>(0)); });
		Co("SummonFollowers", [](C& c) { SummonFollowers(c.Arg<RE::Actor*>(0)); });
		Co("SummonAllFollowers", [](C& c) {  // C 10755
			auto* t = c.Arg<RE::Actor*>(0);
			SummonFollowers(t);
			SummonFollowerSlavers(t);
			SummonFollowerSlaves(t);
		});
		Co("IsToBeSummoned", [](C& c) { c.Return(ToBeSummoned(ScriptActor(c, 0), c.Arg<bool>(1))); });
		Co("IsARunner", [](C& c) {
			auto* a = ScriptActor(c, 0);
			c.Return(a && IsRunner(a));
		});

		// --- events, logs, registrations (C 10829-11029) ----------------------------------------------------------------
		Co("SendDOMOrder", [](C& c) {  // C 10829: deprecated, forwarded to DOM_SendEvt
			logger::info("DOM_Core: WARNING: You're using a deprecated send event function from DOM_Core you should now use DOM_SendEvt functions");
			ScriptCall("DOM_SendEvt", "SendDOMOrder", { Var(c.Arg<RE::TESForm*>(0)), Var(c.Arg<std::string>(1)), Var(c.Arg<std::string>(2)), Var(c.Arg<bool>(3)) });
		});
		Co("HudNotification", [](C& c) { Hud(c.Arg<std::string>(0)); });
		Co("LogInfo", [](C& c) { logger::info("DOM_Core: {}", c.Arg<std::string>(0)); });
		Co("LogTrace", [](C& c) {
			if (Toggle("VerboseMode")) {
				logger::info("DOM_Core: {}", c.Arg<std::string>(0));
			}
		});
		Co("LogAnim", [](C& c) {
			if (Toggle("VerboseAnim")) {
				logger::info("DOM_Core:Animation: {}", c.Arg<std::string>(0));
			}
		});
		Co("DoLocationChange", [](C&) { DoLocationChangeImpl(); });
		Co("OnLeashPulled", [](C& c) { LeashPulled(c.Arg<RE::Actor*>(3), false); });
		Co("OnLeashRagdollPulled", [](C& c) { LeashPulled(c.Arg<RE::Actor*>(3), true); });
		// the leash framework's mod events reach the native sink installed at data load (Install); CBPC collisions were
		// commented out in 8.5.6f - these registrations have nothing left to do
		for (const char* name : { "RegisterForCollisionEvents", "UnregisterForCollisionEvents", "RegisterForLeashEvents", "UnRegisterForLeashEvents", "RegisterModEvents",
				 "UnregisterModEvents" }) {
			Shim::Quiet("DOM_Core", name);
		}

		// ================================================================================ DOM_SlaveManager (SM)
		M("Initialize", [](C&) { UpdateActorArray(true); });  // SM 41: the slots are Captivity's; the index factions and the HUD line
		Shim::Quiet("DOM_SlaveManager", "RegisterForBootstrap");  // SM 60: mod event plumbing of the Papyrus actors
		M("GetActorCount", [](C& c) { c.Return(static_cast<std::int32_t>(Slaves().size())); });
		M("GetMaxActorCount", [](C& c) { c.Return(static_cast<std::int32_t>(Forms::PropAliasIDs(kManager, "actorAliases").size())); });
		M("ClearAliases", [](C& c) {  // SM 84
			auto* a = c.Arg<RE::Actor*>(0);
			for (const char* prop : { "EssentialRef", "slave_tmp", "family_tmp" }) {
				if (auto* alias = PropAlias(kManager, prop); a && alias && alias->GetReference() == a) {
					ClearAlias(alias);
				}
			}
		});
		M("GetActorByIndex", [](C& c) {  // SM 96
			const auto list = Slaves();
			const int  i = c.Arg<std::int32_t>(0);
			c.ReturnScript(i >= 0 && static_cast<std::size_t>(i) < list.size() ? ScriptOf(SlotOfActor(list[static_cast<std::size_t>(i)])) : nullptr);
		});
		M("GetActorFromBase", [](C& c) {  // SM 140
			auto*      base = c.Arg<RE::TESNPC*>(0);
			RE::Actor* out = nullptr;
			for (auto* a : Slaves()) {
				if (!out && base && Base(a) == base) {
					out = a;
				}
			}
			c.Return(out);
		});
		M("GetActorIndex", [](C& c) {  // SM 164
			auto*        a = c.Arg<RE::Actor*>(0);
			const auto   list = Slaves();
			const auto   it = std::ranges::find(list, a);
			c.Return(static_cast<std::int32_t>(a && it != list.end() ? it - list.begin() : -1));
		});
		M("GetAliasIndex", [](C& c) {  // SM 185
			auto*        a = c.Arg<RE::Actor*>(0);
			const auto   slots = SlotsOf(kManager);
			std::int32_t out = -1;
			for (std::size_t i = 0; a && out < 0 && i < slots.size(); ++i) {
				if (slots[i] && slots[i]->GetActorReference() == a) {
					out = static_cast<std::int32_t>(i);
				}
			}
			c.Return(out);
		});
		// SM 205 / 225. DoM bug, fixed: GetActorAliasForced waited 20 x 1 s in Papyrus for an alias that cannot appear
		// by waiting (the capture is synchronous here) - it answers at once
		for (const char* name : { "GetActorAlias", "GetActorAliasForced" }) {
			Shim::On("DOM_SlaveManager", name, [](C& c) { c.Return(SlotOfActor(c.Arg<RE::Actor*>(0))); });
		}
		M("GetEmptyAliasIndex", [](C& c) {  // SM 250
			const auto   slots = SlotsOf(kManager);
			std::int32_t i = 0;
			while (static_cast<std::size_t>(i) < slots.size() && slots[static_cast<std::size_t>(i)] && slots[static_cast<std::size_t>(i)]->GetReference()) {
				++i;
			}
			c.Return(i);
		});
		M("LockActor", [](C& c) { Captivity::Bind(c.Arg<RE::Actor*>(0)); });  // SM 262 (the originals are kept first)
		M("UnlockActor", [](C& c) { Registry::Remove(c.Arg<RE::Actor*>(0), "DOMBeingCaptured"); });  // SM 289
		M("MakeActorPlayerFriend", [](C& c) {  // SM 277
			auto* a = c.Arg<RE::Actor*>(0);
			if (!a) {
				return;
			}
			if (RelRank(a, Player()) < 0) {
				SetRelRank(a, Player(), 0);
			}
			a->formFlags |= RE::TESObjectREFR::RecordFlags::kIgnoreFriendlyHits;
			Registry::SetRank(a, "DOMActorFaction", std::max(Registry::Rank(a, "DOMActorFaction"), 0));
			if (auto* ally = Forms::Get<RE::TESFaction>("DunPlayerAllyFaction"); ally && !Util::InFaction(a, ally)) {
				Util::SetRawRank(a, ally, 0);
			}
			ScriptCall("DOM_PAH", "SetCanNotBeCaptured", { Var(a) });
		});
		M("AnimActor", [](C& c) {  // SM 298
			const auto anim = c.Arg<std::string>(1);
			if (auto* a = c.Arg<RE::Actor*>(0); a && !anim.empty()) {
				ActorAlias::Anim(a, anim);
			}
		});
		M("AddActor", [](C& c) { ReturnSlot(c, AddActor(c.Arg<RE::Actor*>(0), c.Arg<std::string>(1), c.Arg<bool>(2))); });  // SM 398
		M("ReleaseActor", [](C& c) { Captivity::Release(c.Arg<RE::Actor*>(0), "DOM_SlaveManager.ReleaseActor"); });  // SM 472
		M("ReleaseAlias", [](C& c) {  // SM 485
			auto* alias = c.Arg<RE::BGSRefAlias*>(0);
			Captivity::Release(alias ? alias->GetActorReference() : nullptr, "DOM_SlaveManager.ReleaseAlias");
		});
		M("CheckActorAliases", [](C&) {  // SM 516: the alias scripts' properties come from the plugin; only checked
			int missing = 0;
			for (auto* alias : SlotsOf(kManager)) {
				missing += alias && ScriptOf(alias) ? 0 : 1;
			}
			if (missing > 0) {
				logger::warn("family: {} slave slot(s) have no DOM_Actor script object", missing);
			}
		});
		M("UpdateActorArray", [](C& c) { UpdateActorArray(c.Arg<bool>(0)); });
		M("ReCheck", [](C&) {  // SM 644
			for (auto* a : Slaves()) {
				ActorCall(a, "ReCheck");
			}
		});
		M("SetNewOwner", [](C& c) {  // SM 655. Only "the player gets the slaves back": the other branch is the player as a slave
			auto*        owner = c.Arg<RE::Actor*>(0);
			std::int32_t n = 0;
			if (!owner || !owner->IsPlayerRef()) {
				logger::info("family: SetNewOwner to {:08X} - the player as a slave is not part of this mod", owner ? owner->GetFormID() : 0);
				c.Return(n);
				return;
			}
			for (auto* a : Slaves()) {
				if (auto* m = Mind::Find(a); m && m->actor_owner != owner->GetFormID()) {
					m->SetSlaveOwner(owner);
					if (m->IsDevoted()) {
						ActorAlias::EnterWaitSandbox(a);
					}
					++n;
				}
			}
			c.Return(n);
		});
		M("SetActiveFurniture", [](C& c) {  // SM 700 (the Kimli quest's cross)
			auto* obj = c.Arg<RE::TESObjectREFR*>(0);
			g_activeFurniture = obj ? obj->GetFormID() : 0;
			logger::info("family: active furniture {:08X}", g_activeFurniture);
		});
		M("GetActiveFurniture", [](C& c) { c.Return(g_activeFurniture ? RE::TESForm::LookupByID<RE::TESObjectREFR>(g_activeFurniture) : nullptr); });  // SM 709
		M("SlaveFamilyCheck", [](C& c) { SlaveFamilyCheck(c.Arg<RE::Actor*>(0)); });
		M("SlaveFamilyRansom", [](C& c) { SlaveFamilyRansom(c.Arg<RE::Actor*>(0)); });
		M("SlaveFamilyAdjustRelationShip", [](C& c) { AdjustRelationship(c.Arg<RE::Actor*>(0), c.Arg<RE::Actor*>(1), c.Arg<bool>(2)); });
		M("CheckSlaveNames", [](C&) {  // SM 848
			for (auto* a : Slaves()) {
				if (const char* name = a->GetDisplayFullName(); !name || !*name) {
					ActorCall(a, "ReCheck");
				}
			}
		});
		M("LogInfo", [](C& c) { logger::info("DOM_SlaveManager: {}", c.Arg<std::string>(0)); });
		M("LogTrace", [](C& c) {
			if (Toggle("VerboseMode")) {
				logger::info("DOM_SlaveManager: {}", c.Arg<std::string>(0));
			}
		});
		M("HudNotification", [](C& c) {
			if (Toggle("DebugMode")) {
				Notify(c.Arg<std::string>(0));
			}
		});
	}

	void Install()
	{
		ReadSaveFactions();
		static LeashSink sink;
		if (auto* source = SKSE::GetModCallbackEventSource()) {
			source->AddEventSink(&sink);
		}
		auto*      data = RE::TESDataHandler::GetSingleton();
		const bool leash = data && (data->LookupModByName("Leash.esm") || data->LookupModByName("Leash.esp"));
		logger::info("family: {} faction(s) to save, family alias {}, force greet package {}, leash framework {}", g_saveFactions.size(),
			PropAlias(kCore, "fFamily") != nullptr, Forms::PropAs<RE::TESPackage>(kCore, "DOMFamilyForceGreet") != nullptr, leash);
	}

	void OnGame()
	{
		const auto keep = g.allFollowers;  // all_followers survives a load in DoM; rebuilt from the live followers
		g = Nearby{};
		for (const auto id : keep) {
			if (IsFollower(ById(id))) {
				g.allFollowers.push_back(id);
			}
		}
	}

	void Save(SKSE::SerializationInterface* a_serde)
	{
		if (!a_serde->OpenRecord('CFAM', 1)) {
			return;
		}
		a_serde->WriteRecordData(&g_activeFurniture, sizeof(g_activeFurniture));
	}

	void Load(SKSE::SerializationInterface* a_serde, std::uint32_t a_version, std::uint32_t a_length)
	{
		if (a_version != 1 || a_length < sizeof(RE::FormID)) {
			logger::warn("family: co-save record CFAM v{} ({} bytes) skipped", a_version, a_length);
			return;
		}
		RE::FormID id = 0;
		if (a_serde->ReadRecordData(&id, sizeof(id)) == sizeof(id)) {
			RE::FormID resolved = 0;
			g_activeFurniture = id && a_serde->ResolveFormID(id, resolved) ? resolved : 0;
		}
	}

	void Revert()
	{
		g_activeFurniture = 0;
		g = Nearby{};
	}
}

// DOM_Generator.IsWillingToHaveSexWith (G 8076) for the final port (RestGenerator.cpp)
namespace CoD::CoreFamily
{
	int WillingToHaveSex(RE::Actor* a_target, RE::Actor* a_slave) { return WillingToHaveSexWith(a_target, a_slave); }
	void CheckGender(RE::Actor* a_actor) { CheckGenderOf(a_actor); }
	void CloneOrNot(RE::Actor* a_actor) { CloneOrNotOf(a_actor); }
}
