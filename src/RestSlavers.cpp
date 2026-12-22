#include "ActorInternal.h"
#include "RestInternal.h"

#include "Api.h"
#include "Capture.h"
#include "Captivity.h"
#include "CoreFamily.h"
#include "CoreLib.h"
#include "CorePlayer.h"
#include "Diary.h"
#include "Forms.h"
#include "Mind.h"
#include "Pah.h"
#include "Personality.h"
#include "Settings.h"
#include "Util.h"
#include "Vm.h"

// DOM_SlaverManager 8.5.6f (SM <line>): the roster of recruited slavers ("thugs") in the slaver aliases of DOM01
// (DOM_SlaverManager.actorAliases / targetAliases). The roster is read from the aliases themselves (the game saves
// who is in them). Recruiting keeps the same NPC (this port never clones; CloneOrNot's clean steps run on the
// original). DoM's DOM_Faction ranks go through the registry like the rest of the port (Registry.h: only the factions
// the engine reads are mirrored into the game).
// A slaver slot carries the same DOM_Actor and DOM_Mind scripts as a slave slot, and DoM runs the same machinery on
// it, gated by mind.is_slave / is_slaver where it differs. So does the port: a recruited slaver is a DoM actor
// (Registry::kSlaver, its slot and target alias on the registry person) with
//  - a mind (Mind::OnRecruited = DOM_Mind.AfterAssign(isSlave = false), SM 390): personality, moods, friendship,
//    should_fight_for_player (DOMThugOrderFight / NotFight), saved in 'MIND' as every mind;
//  - an alias state and the behaviour setter (ActorAlias::IsDomActor, Captivity::SetBehaviour): follow / wait /
//    wait and keep busy (DOMThugOrderFollow / Wait, the group orders), guard (DOMThugOrderGuard), camp and travel
//    (DOMThugSetCamp, DOMThugGotoCamp*, SetTravelMode; with Home Sweet Home NG: guarding its camp and escorting the
//    trainees into it, A 6198-6233 in ActorBehaviours.cpp), punishing its trainees (DOMThugSlavePunish), sex-training them
//    (DOMThugSlaveSex), and the trainer functions (load / list / gather / secure / restrain / unload trainees);
//  - the exits: dismissal (DOMThugRelease -> A 1296 ReleaseOrDelete), SM 401 ReleaseActor (keys, DOM_Core), death
//    (A 1892), a slot emptied by anything else (TickSlavers), a slaver an older build recruited (OnGameSlavers adopts
//    it with newActor = false).
// What DoM gives a slave only stays off for a slaver through DoM's own gates: escape and calls for help (M 7192
// ChanceRunAway: !is_slave), slave training moods (is_slave branches of DOM_Mind), the slave topics (A 1694), clothes
// and slave-only panel actions (Captivity / Clothes keep Registry::IsCaptive).
// Also here: the fragment scripts with natives of DOMFarmhands.esp (the Creation Club farm), SBCDOMEnslave
// (DOMSBC.esp), the recruit perk.
namespace CoD::Rest::Detail
{
	using namespace CoD::ActorAlias;

	namespace
	{
		constexpr const char* kManager = "DOM_SlaverManager";

		RE::BGSRefAlias* AliasById(RE::TESQuest* a_quest, std::int32_t a_id)
		{
			if (!a_quest || a_id < 0) {
				return nullptr;
			}
			for (auto* alias : a_quest->aliases) {
				if (alias && static_cast<std::int32_t>(alias->aliasID) == a_id && alias->GetVMTypeID() == RE::BGSRefAlias::VMTYPEID) {
					return static_cast<RE::BGSRefAlias*>(alias);
				}
			}
			return nullptr;
		}

		struct Roster
		{
			RE::TESQuest*             quest{ nullptr };
			std::vector<std::int32_t> slots, targets;
		};
		const Roster& Slots()
		{
			static Roster r;
			if (!r.quest) {
				r.quest = Forms::Home(kManager);
				r.slots = Forms::PropAliasIDs(kManager, "actorAliases");
				r.targets = Forms::PropAliasIDs(kManager, "targetAliases");
			}
			return r;
		}

		int SlotOf(RE::Actor* a_actor)  // SM 167 GetAliasIndex
		{
			const auto& r = Slots();
			for (std::size_t i = 0; a_actor && i < r.slots.size(); ++i) {
				if (auto* alias = AliasById(r.quest, r.slots[i]); alias && alias->GetActorReference() == a_actor) {
					return static_cast<int>(i);
				}
			}
			return -1;
		}

		RE::BSTSmartPointer<RE::BSScript::Object> SlotScript(int a_slot)
		{
			RE::BSTSmartPointer<RE::BSScript::Object> object;
			const auto&                               r = Slots();
			auto*                                     vm = Vm::Get();
			auto*                                     alias = a_slot >= 0 && a_slot < static_cast<int>(r.slots.size()) ? AliasById(r.quest, r.slots[static_cast<std::size_t>(a_slot)]) : nullptr;
			if (vm && alias) {
				if (auto* policy = vm->GetObjectHandlePolicy()) {
					vm->FindBoundObject(policy->GetHandleForObject(RE::BGSRefAlias::VMTYPEID, alias), "DOM_Actor", object);
				}
			}
			return object;
		}

		RE::TESFaction* Fac(std::string_view a_editorID) { return Forms::Get<RE::TESFaction>(a_editorID); }
		RE::TESFaction* ManagerFac(std::string_view a_property) { return Forms::PropAs<RE::TESFaction>(kManager, a_property); }

		// a vanilla / other mod's faction: written on the actor itself (AddToFaction: rank 0, kept if already a member)
		void AddRaw(RE::Actor* a_actor, RE::TESFaction* a_faction)
		{
			if (a_faction && !Forms::InFaction(a_actor, a_faction)) {
				Forms::SetFaction(a_actor, a_faction, 0);
			}
		}
		void RemoveRaw(RE::Actor* a_actor, RE::TESFaction* a_faction)
		{
			if (a_faction) {
				Forms::RemoveFaction(a_actor, a_faction);
			}
		}
		// a DoM faction: through the registry (AddToFaction: rank 0, kept if already a member)
		void AddDom(RE::Actor* a_actor, RE::TESFaction* a_faction)
		{
			if (a_faction && !Registry::In(a_actor, a_faction)) {
				Registry::SetRank(a_actor, a_faction, 0);
			}
		}

		// the own-base test of a capture (Captivity::Enslave, CAPTIVITY-SYSTEM 2.2): a spawn's temporary base or a unique
		// NPC; a base shared with other NPCs is never written to (Actor.SetRelationshipRank writes the two BASES)
		bool OwnBase(RE::Actor* a_actor)
		{
			auto* base = a_actor ? a_actor->GetActorBase() : nullptr;
			return base && (base->IsDynamicForm() || base->IsUnique());
		}

		void MakePlayerFriend(RE::Actor* a_actor)  // SM 244 MakeActorPlayerFriend
		{
			auto* player = Player();
			if (!a_actor || !player) {
				return;
			}
			// Deviation: on a shared base the relationship is not written (owner rule, as Mind::SetRelationshipRankPlayer):
			// SM 245 would make every NPC of that base the player's acquaintance
			if (OwnBase(a_actor) && RelationshipRank(a_actor, player) < 0) {  // SM 245
				RE::Actor* p = player;
				Pap(a_actor, "SetRelationshipRank", std::move(p), std::int32_t{ 0 });
			}
			Pap(a_actor, "IgnoreFriendlyHits", true);            // SM 248
			AddDom(a_actor, ManagerFac("DOMActorFaction"));      // SM 249
			AddRaw(a_actor, ManagerFac("DunPlayerAllyFaction"));  // SM 250
			Pah::SetCanNotBeCaptured(a_actor);                   // SM 253
		}

		bool Refused(RE::Actor* a_actor)  // SM 259-293: who cannot be recruited
		{
			auto* being = ManagerFac("DOMBeingCaptured");
			if (!a_actor || Registry::Rank(a_actor, being) == 1) {  // SM 259: already being captured
				return true;
			}
			const auto dom = [a_actor](RE::TESFaction* f) { return f && Registry::In(a_actor, f); };
			const auto raw = [a_actor](RE::TESFaction* f) { return f && Forms::InFaction(a_actor, f); };
			auto*      current = ManagerFac("CurrentFollowerFaction");
			const bool refused = dom(ManagerFac("DOMActorExcludedFaction")) || dom(Forms::PropAs<RE::TESFaction>("DOM_Core", "DOMActorInTransfer")) ||  // SM 262 / 266
			                     raw(ManagerFac("PlayerFollowerFaction")) || (current && Forms::FactionRank(a_actor, current).value_or(-1) >= 0) ||    // SM 270 / 274
			                     dom(ManagerFac("DOMActorFaction")) || Pah::IsPlayerSlave(a_actor) ||                                                  // SM 278 / 282
			                     CoreLib::IsHshHouseSlave(a_actor) ||                                                                                  // SM 286
			                     raw(Forms::PropAs<RE::TESFaction>("DOM_Core", "AygasSlaveTypeFaction"));                                              // SM 290
			// DoM bug in the port, fixed for SM 286: DOM_Core.HshHouseSlaveFaction is a Hidden property DoM fills at run time
			// from PAH_HomeSweetHome.esp (C 1485); the plugin's property table has no value for it, so the test was never
			// true and an HSH house slave could be recruited. (SM 290 AygasSlaveTypeFaction has the same flaw - not HSH.)
			if (refused && being) {
				Registry::Remove(a_actor, being);
			}
			return refused;
		}

		// SM 490 UpdateActorArray: the index factions of every slaver (DOMActorIndexFaction = place in the roster,
		// DOMAliasIndexFaction = its slot) and DoM's debug line
		void UpdateActorArray(RE::Actor* a_leaving = nullptr)
		{
			const auto& r = Slots();
			int         counter = 0;
			for (std::size_t i = 0; i < r.slots.size(); ++i) {
				auto* alias = AliasById(r.quest, r.slots[i]);
				if (auto* a = alias ? alias->GetActorReference() : nullptr; a && a != a_leaving) {
					Registry::SetRank(a, "DOMActorIndexFaction", counter);              // SM 530
					Registry::SetRank(a, "DOMAliasIndexFaction", static_cast<int>(i));  // SM 531
					++counter;
				}
			}
			if (Settings::Bool("DebugMode")) {  // SM 562 HudNotification (debug mode only, SM 613)
				CoD::Notify(std::format("Diary Of Mine - Active slavers: {}/{}", counter, r.slots.size()));
			}
		}

		// DOM_Actor.SetCrimeFaction (A 9397), from AfterAssign (A 671): the crime faction is taken and remembered on the
		// sheet (DoM's origCrimeFaction; 0 = the DOMPlayerEnemyFaction placeholder, A 9403), as Captivity::Enslave does
		void SetCrimeFaction(RE::Actor* a_actor)
		{
			auto* placeholder = Forms::Get<RE::TESFaction>("DOMPlayerEnemyFaction");
			auto* crime = a_actor->GetCrimeFaction();
			auto& person = Registry::Ensure(a_actor);
			if (!crime || crime == placeholder) {  // A 9402-9405
				person.crimeFaction = 0;
				Registry::Remove(a_actor, "DOMNoCleanCrimeFaction");
			} else {  // A 9406-9408
				person.crimeFaction = crime->GetFormID();
				Registry::SetRank(a_actor, "DOMNoCleanCrimeFaction", 1);
				Forms::RemoveFaction(a_actor, crime);
			}
			AddRaw(a_actor, ManagerFac("DunPlayerAllyFaction"));  // A 9410
			RE::TESFaction* none = nullptr;
			Pap(a_actor, "SetCrimeFaction", std::move(none));  // A 9411
		}

		// DOM_Actor.AfterAssign(isSlave = false, newActor, playerOwned = true) (A 596), the steps a slaver gets: SetProperties
		// (A 901-984), the PAH / transfer factions out (A 664-665), SetCrimeFaction (A 671), not a teammate, combat
		// stopped, no package override (A 673-676).
		// The mind's part (SM 390 DOM_Mind.AfterAssign) is Mind::OnRecruited, in Adopt below.
		// Deviation: SetFactionOwner(PlayerFaction), the ZaZ gag-talk faction, DOMPAH.CleanFactions / ClearFactions and
		// the NoModesty keyword are not done - the captive path (Captivity::Enslave) does not do them either.
		void AfterAssign(RE::Actor* a_actor)
		{
			Pap(a_actor, "IgnoreFriendlyHits", true);        // A 913
			Pap(a_actor, "SetNotShowOnStealthMeter", true);  // A 915
			AddRaw(a_actor, ManagerFac("DunPlayerAllyFaction"));  // A 916
			for (const char* name : { "MarriageExcludedFaction", "PlayerFollowerFaction", "CurrentFollowerFaction", "CurrentHireling", "PotentialFollowerFaction",
					 "MQ201PartyGuestUnhappy" }) {  // A 917-922
				RemoveRaw(a_actor, Forms::Get<RE::TESFaction>(name));
			}
			Registry::Remove(a_actor, "DOMActorExcludedFaction");   // A 923
			Registry::Remove(a_actor, "DOMActorExcludedDialogue");  // A 924
			for (const char* name : { "BardAudienceExcludedFaction", "WINeverFillAliasesFaction" }) {  // A 927-928
				AddRaw(a_actor, Forms::Get<RE::TESFaction>(name));
			}
			Pah::SetCanNotBeCaptured(a_actor);               // A 929
			AddDom(a_actor, ManagerFac("DOMActorFaction"));  // A 932
			// A 970-975: a slaver of the player
			AddDom(a_actor, Forms::Get<RE::TESFaction>("DOMPlayerSlaverFaction"));
			Registry::Remove(a_actor, "DOMPlayerSlaveFaction");
			Registry::Remove(a_actor, "DOMNotPlayerSlaveFaction");
			Registry::Remove(a_actor, "DOMNotPlayerSlaverFaction");
			Registry::Remove(a_actor, "DOMActorInTransfer");  // A 665
			RemoveRaw(a_actor, CoreLib::HshKnockedOutFaction());  // A 666-668: Home Sweet Home's knocked-out mark (None without HSH)
			SetCrimeFaction(a_actor);                         // A 671
			a_actor->GetActorRuntimeData().boolBits.reset(RE::Actor::BOOL_BITS::kPlayerTeammate);  // A 674 SetPlayerTeammate(false)
			Forms::StopCombatAlarm(a_actor);                                                        // A 675
			RE::Actor* actor = a_actor;
			Vm::CallStatic("ActorUtil", "ClearPackageOverride", Vm::Callback{}, std::move(actor));  // A 676
		}

		void ClearAliasNow(RE::BGSRefAlias* a_alias)  // ReferenceAlias.Clear
		{
			auto* vm = Vm::Get();
			auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
			if (a_alias && vm && policy) {
				RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
				vm->DispatchMethodCall(policy->GetHandleForObject(RE::BGSRefAlias::VMTYPEID, a_alias), "ReferenceAlias", "Clear", RE::MakeFunctionArguments(), none);
			}
		}

		// the DoM actor side of a recruited slaver (SM 383-390): the registry person knows its slot and target alias (the
		// behaviour setter forces the follow / travel target there, as for a slave slot), the mind (DOM_Mind.AfterAssign
		// with isSlave = false; SetPersonality's generated part as for a capture) and the alias state. a_newActor: SM 387
		// newActor - false for a slaver an older build recruited (no "just recruited" start, its sheet is kept).
		void Adopt(RE::Actor* a_actor, int a_slot, bool a_newActor)
		{
			const auto& r = Slots();
			auto&       person = Registry::Ensure(a_actor);
			person.flags |= Registry::kSlaver;
			// the mind writes the relationship to the player (M 1368 / SetRelationshipToPlayer): never on a shared base
			if (!OwnBase(a_actor)) {
				person.flags |= Registry::kSharedBase;
			}
			person.aliasQuest = r.quest ? r.quest->GetFormID() : 0;
			person.aliasID = r.slots[static_cast<std::size_t>(a_slot)];
			person.targetAliasID = static_cast<std::size_t>(a_slot) < r.targets.size() ? r.targets[static_cast<std::size_t>(a_slot)] : -1;
			ActorAlias::Ensure(a_actor);
			if (!Mind::Has(a_actor)) {
				const auto profile = Personality::OnCaptured(a_actor);  // M 1083-1177: traits, base traits, training, virginity, kinks
				Mind::OnRecruited(a_actor, a_newActor, profile);
			}
		}

		// A 1461 SetInitialBehaviour(""): SetBehaviourByFaction (A 1594: the DOMAction* rank it still carries), else a
		// slaver follows the player (A 1473 behaviour = "follow_player")
		void InitialBehaviour(RE::Actor* a_actor, bool a_byFaction)
		{
			using B = Registry::Behaviour;
			B behaviour = B::Follow;
			if (a_byFaction) {
				const int waiting = Registry::Rank(a_actor, "DOMActionWaiting");
				if (!Registry::In(a_actor, "DOMActionFollowing") && (waiting == 1 || waiting == 2)) {
					behaviour = waiting == 1 ? B::Wait : B::Sandbox;
				}
			}
			Captivity::SetBehaviour(a_actor, behaviour, a_byFaction ? "slaver: behaviour from its ranks" : "slaver: follows the player");
		}

		// SM 441 DoClear -> M 1234 / A 1198 BeforeClear, everything but the slot itself: what every exit of a slaver takes
		// back (dismissal, SM 401 ReleaseActor, death, a slot emptied by another script). a_dismissed: A 1296
		// ReleaseOrDelete ran first (the mood it leaves with, the "Released" event, the follower status, the hug).
		// Only for a slaver that is no captive: an actor captured in the same frame keeps her new slave state (review 19.12).
		// Returns whether it stays a potential follower (A 1325 / 1332).
		bool Unassign(RE::Actor* a_actor, bool a_dismissed)
		{
			if (!a_actor || !Registry::IsSlaver(a_actor) || Registry::IsCaptive(a_actor)) {
				return false;
			}
			const bool dead = Forms::IsDeadState(a_actor);
			auto*      m = MindOf(a_actor);
			// A 1323-1333: a devoted slaver, or one okay with the player, stays a potential follower and hugs the player
			// (hugWhenFreedToggle) - read before SetMoodReleased changes the mood
			const bool friendly = a_dismissed && !dead && m && (m->IsDevoted() || m->IsOkayWithPlayer());
			// SM 421-433: off the PAH slave cart, out of DOM_Core's actor-to-join and the sex join slots; with SM 441
			// DoClear -> BeforeClear A 1219 UnloadAllTrainees: the slaver's trainees go back to their owner; A 1221
			// SeparateFromTrainer. SM 440 (DOM_SlaverLoadSlave = 0) is left to ReleaseLinks' ResetActorToJoin: zeroing it
			// here for any slaver turned "report to your new trainer" off while another trainer was still loading (review
			// 19.12)
			ActorAlias::ReleaseLinks(a_actor);
			if (!dead) {
				// A 1300 / 1224 behaviour = "do_nothing": the state it was in ends (guard, travel, punishing ... take their
				// ranks and markers back); A 1298 ExitCuffed and the restraint orders' items (a tied / jailed slaver);
				// A 1301 CalmActorFast
				Captivity::SetBehaviour(a_actor, Registry::Behaviour::None, a_dismissed ? "slaver dismissed" : "slaver released");
				Captivity::TakeOffRestraints(a_actor);
				ActorAlias::Calm(a_actor);
			} else {
				Captivity::EndBehaviourOnDeath(a_actor);  // A 1228 behaviour = "dead": the state's ranks go, nothing starts
			}
			if (a_dismissed && !dead) {
				Diary::NotifyRelease(a_actor);  // A 1313 / 1320 / 1340 DOM04.NotifyRelease (D 1637: a slave's only - nothing for a slaver)
				Api::OnReleased(a_actor);       // A 1314 / 1322 / 1336 SendExternalEventSSB("Released")
			}
			// SM 441 akActor.DoClear (A 1275): mind.BeforeClear (M 1234: DOMHistoryFaction 3 / 4, the AI values back; a
			// dead slaver's mind is dropped), then DOM_Actor.BeforeClear (A 1198)
			Mind::OnSlaverReleased(a_actor, a_dismissed);
			if (Registry::Rank(a_actor, "DOMHistoryFaction") == 3) {
				Pah::SetHasBeenPlayerSlave(a_actor, 1);  // M 1270 DOMPAH.SetHasBeenPlayerSlaveFaction
			}
			Diary::OnReleased(a_actor, dead);  // A 1241 DOM04.CloseDiary
			// A 1161-1194 ClearFactions (DOMPAH.ClearFactions: not ported, see AfterAssign); the behaviour ranks went with
			// the behaviour above. DOMShouldHoldWeapons / DOMShouldWearArmor: the port's stand-ins for the mind's
			// __should_* = true of a slaver (MindCore SetPersonality), not left on a free NPC
			for (const char* name : { "DOMActorFaction", "DOMPlayerSlaveFaction", "DOMPlayerSlaverFaction", "DOMNotPlayerSlaveFaction", "DOMNotPlayerSlaverFaction",
					 "DOMSlaveManagerFaction", "DOMActorExcludedFaction", "DOMActorExcludedDialogue", "DOMBeingCaptured", "DOMTobeComfortedFaction", "DOMFailedToFight",
					 "DOMFailedToPose", "DOMActionWaiting", "DOMActionFollowing", "DOMActionTied", "DOMActionFleeing", "DOMIsNaked", "DOMIsLeashed", "DOMHasArmor",
					 "DOMHasBodyArmor", "DOMHasShield", "DOMHasWeapon", "DOMHasJewelry", "DOMIdleNotAllowed", "DOMHasRestrains", "DOMShouldHoldWeapons",
					 "DOMShouldWearArmor" }) {
				Registry::Remove(a_actor, name);
			}
			Pah::ClearCanNotBeCaptured(a_actor);                                           // A 1177
			RemoveRaw(a_actor, Forms::Get<RE::TESFaction>("BardAudienceExcludedFaction"));  // A 1257
			if (friendly) {
				// A 1286 SetPlayerPotentialFollower (A 1325 / 1332)
				AddRaw(a_actor, Forms::PropAs<RE::TESFaction>("DOM_Core", "DunPlayerAllyFaction"));
				AddRaw(a_actor, Forms::PropAs<RE::TESFaction>("DOM_Core", "PotentialFollowerFaction"));
				if (auto* f = Forms::PropAs<RE::TESFaction>("DOM_Core", "CurrentFollowerFaction")) {
					Forms::SetFaction(a_actor, f, -1);
				}
				if (Settings::Bool("HugWhenFreedToggle")) {
					Rest::Hug(a_actor, Player());  // A 1327 / 1334 Anim_GetPlayerHug, while it is still a DoM actor
				}
			}
			// the DoM actor state goes (A 1198 BeforeClear: friends, rivals, markers, the camp)
			ActorAlias::Forget(a_actor);
			if (auto* person = Registry::Find(a_actor)) {
				person->flags &= ~static_cast<std::uint32_t>(Registry::kSlaver);
				person->behaviour = Registry::Behaviour::None;
				person->aliasQuest = 0;
				person->aliasID = person->targetAliasID = -1;
			}
			return friendly;
		}

		// a slaver whose slot no longer holds it (its alias cleared by something else, an older save): its DoM actor
		// state goes as SM 441 DoClear would have taken it (Unassign: behaviour, ranks, mind, alias state)
		void Retire(RE::FormID a_id, const char* a_why)
		{
			auto* actor = ActorOf(a_id);
			if (actor) {
				Unassign(actor, false);
			}
			if (auto* person = Registry::Find(a_id); person && person->Is(Registry::kSlaver)) {  // the form is gone, or a captive now
				person->flags &= ~static_cast<std::uint32_t>(Registry::kSlaver);
				if (!person->Is(Registry::kCaptive)) {  // a captive's behaviour and slot are hers: kept
					person->behaviour = Registry::Behaviour::None;
					person->aliasQuest = 0;
					person->aliasID = person->targetAliasID = -1;
				}
			}
			logger::info("slavers: {:08X} is no longer in a slaver slot ({}) - its slaver state is dropped", a_id, a_why);
		}

		bool AddSlaver(RE::Actor* a_actor)  // SM 329 AddActor
		{
			if (!a_actor || a_actor->IsChild()) {  // SM 330
				return false;
			}
			auto* current = ManagerFac("CurrentFollowerFaction");
			auto* pf = ManagerFac("PlayerFollowerFaction");
			if ((pf && Forms::InFaction(a_actor, pf)) || (current && Forms::FactionRank(a_actor, current).value_or(-1) >= 0)) {  // SM 333
				if (Settings::Bool("DebugMode")) {  // SM 334 HudNotification: debug mode only (SM 613)
					CoD::Notify("You can not recruit a follower");
				}
				logger::info("slavers: {} {:08X} is a follower and cannot be recruited", a_actor->GetDisplayFullName(), a_actor->GetFormID());
				return false;
			}
			if (SlotOf(a_actor) >= 0) {  // SM 339-343: already at your service
				return false;
			}
			const auto& r = Slots();
			int         slot = -1;
			for (std::size_t i = 0; i < r.slots.size(); ++i) {  // SM 345 GetEmptyAliasIndex
				if (auto* alias = AliasById(r.quest, r.slots[i]); alias && !alias->GetActorReference()) {
					slot = static_cast<int>(i);
					break;
				}
			}
			if (slot < 0 || !r.quest) {  // SM 346-348 (a trace only)
				logger::info("slavers: the maximum number of slavers is reached - {} {:08X} not recruited", a_actor->GetDisplayFullName(), a_actor->GetFormID());
				return false;
			}
			if (Pah::IsPlayerSlave(a_actor)) {  // SM 353-356: a PAH slave is promoted to slaver - PAH lets her go first
				Pah::ReleaseSlave(a_actor);
			}
			if (Registry::IsCaptive(a_actor)) {  // SM 359-363: a DoM slave is promoted to slaver - first set free
				Captivity::Release(a_actor, "promoted to slaver");
			}
			// SM 366-368: dialogue blocked until ready (given back by ResetDialogue at the end, SM 397)
			Pap(a_actor, "AllowPCDialogue", false);
			Pap(a_actor, "ClearLookAt");
			Pap(a_actor, "AllowBleedoutDialogue", false);
			Pah::ClearCanBeCaptured(a_actor);                              // SM 371
			Registry::SetRank(a_actor, ManagerFac("DOMActorFaction"), 1);  // SM 372
			Registry::Remove(a_actor, ManagerFac("DOMBeingCaptured"));     // SM 373
			if (!Registry::In(a_actor, ManagerFac("DOMActorGender"))) {    // SM 376-378
				CoreFamily::CheckGender(a_actor);
			}
			r.quest->ForceRefIntoAlias(static_cast<std::uint32_t>(r.slots[static_cast<std::size_t>(slot)]), a_actor);  // SM 383
			if (static_cast<std::size_t>(slot) < r.targets.size()) {  // SM 385 akActor.target
				r.quest->ForceRefIntoAlias(static_cast<std::uint32_t>(r.targets[static_cast<std::size_t>(slot)]), Player());
			}
			AfterAssign(a_actor);  // SM 387 akActor.AfterAssign(false, newActor, true)
			// SM 388-390: the slot and the target on the registry person, the mind (DOM_Mind.AfterAssign(false, newActor,
			// true)). DoM's newActor is AddActor's parameter: Recruit passes true (SM 320), a promoted slave false (K 6317 /
			// DOMThugSlaveHire); the mind's mood start is the same for both (M 629-638: fine), so a new mind is "new" here.
			Adopt(a_actor, slot, true);
			InitialBehaviour(a_actor, false);  // SM 391 SetInitialBehaviour(""): a new slaver follows the player
			UpdateActorArray();  // SM 393
			// SM 397 akActor.ResetDialogue() (A 12089-12096): the dialogue blocked above is given back. The port left the
			// recruited slaver mute for good (audit 18.12 row 2)
			Pap(a_actor, "ClearLookAt");
			a_actor->AllowPCDialogue(true);
			a_actor->AllowBleedoutDialogue(true);
			logger::info("slavers: {} {:08X} recruited into slaver slot {} (follows the player)", a_actor->GetDisplayFullName(), a_actor->GetFormID(), slot);
			return true;
		}

		// SM 401 ReleaseActor / 414 ReleaseAlias. a_dismissed: through A 1296 ReleaseOrDelete (DOMThugRelease), which first
		// takes the slaver out of its behaviour, calms it and sets the mood it leaves with (A 1303-1336)
		void ReleaseSlaver(RE::Actor* a_actor, bool a_dismissed)
		{
			const int slot = SlotOf(a_actor);
			if (slot < 0) {
				if (a_actor && Registry::IsSlaver(a_actor)) {
					Retire(a_actor->GetFormID(), "released without a slot");
				}
				return;
			}
			const auto& r = Slots();
			const bool  dead = Forms::IsDeadState(a_actor);
			// a second release inside the async alias-clear window (the slot still shows her, kSlaver is gone), or a
			// slaver captured in the same frame: only the slot is cleared, nothing of the person is touched (review 19.12)
			const bool assigned = Registry::IsSlaver(a_actor) && !Registry::IsCaptive(a_actor);
			const bool friendly = assigned && Unassign(a_actor, a_dismissed);
			if (static_cast<std::size_t>(slot) < r.targets.size()) {  // A 1236 target.Clear()
				ClearAliasNow(AliasById(r.quest, r.targets[static_cast<std::size_t>(slot)]));
			}
			ClearAliasNow(AliasById(r.quest, r.slots[static_cast<std::size_t>(slot)]));  // A 1282 Clear()
			UpdateActorArray(a_actor);  // SM 443 (the Clear above lands on a later frame: she is skipped here)
			if (!assigned) {
				logger::info("slavers: {} {:08X} slaver slot {} cleared (no slaver state to take back)", a_actor->GetDisplayFullName(), a_actor->GetFormID(), slot);
				return;
			}
			logger::info("slavers: {} {:08X} {} from slaver slot {}{}", a_actor->GetDisplayFullName(), a_actor->GetFormID(), a_dismissed ? "dismissed" : "released",
				slot, dead ? " (dead)" : friendly ? " - stays a potential follower" : "");
		}

		// the owning quest's script of a dialogue fragment (self.GetOwningQuest() as <class>)
		RE::TESQuest* OwningQuest(C& c)
		{
			auto* info = c.Self<RE::TESTopicInfo*>();
			return info && info->parentTopic ? info->parentTopic->ownerQuest : nullptr;
		}

		RE::Actor* FarmAlias(RE::TESQuest* a_quest, const char* a_property)  // myScript.Alias_<x>.GetActorRef()
		{
			auto* v = a_quest ? Vm::Property(a_quest, "ccvsvsse004_farmmodmanagerscript", a_property) : nullptr;
			auto* alias = v ? v->Unpack<RE::BGSRefAlias*>() : nullptr;
			return alias ? alias->GetActorReference() : nullptr;
		}

		void Farm(RE::TESQuest* a_quest, const char* a_function, RE::Actor* a_actor, bool a_flag)
		{
			if (a_quest) {
				Vm::CallMethod(a_quest, "ccvsvsse004_farmmodmanagerscript", a_function, Vm::Callback{}, a_actor, a_flag);
			}
		}

		// SBCDOMEnslave Finalize (SBC 41): the SBC captive becomes a DoM slave
		void SbcFinalize(RE::Actor* a_target)
		{
			auto* player = Player();
			if (!a_target || !player) {
				return;
			}
			if (auto* sbc = Forms::Prop("SBCDOMEnslave", "SBCMain")) {
				Vm::CallMethod(sbc, "SBC_Library", "SBCCaptiveFollowPlayer", Vm::Callback{}, a_target, false);
			}
			CoD::Notify("Enslaving to DOM");
			if (auto* worn = a_target->GetWornArmor(static_cast<RE::BGSBipedObjectForm::BipedObjectSlot>(0x8000))) {  // slot 45: the SBC cuffs
				a_target->RemoveItem(worn, 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
			}
			if (auto* cuffs = Forms::PropAs<RE::TESBoundObject>("SBCDOMEnslave", "SBC_cuffsSetPadded_Black01")) {
				player->AddObjectToContainer(cuffs, nullptr, 1, nullptr);
			}
			if (Registry::IsCaptive(a_target)) {  // as every other Bind caller: Bind on a captive would freeze her for good
				logger::info("slavers: SBC captive {} {:08X} is already a captive", a_target->GetDisplayFullName(), a_target->GetFormID());
				return;
			}
			Captivity::Bind(a_target);
			if (!Captivity::Enslave(a_target, Capture::How::Unconscious)) {  // DOM02.Capture(akTarget, "")
				logger::info("slavers: SBC captive {} {:08X} could not be enslaved", a_target->GetDisplayFullName(), a_target->GetFormID());
				return;
			}
			if (auto* m = MindOf(a_target)) {
				m->TrainRespect(20.0f);  // respect boost of a tied-up capture
			}
		}

		void SbcEnslave(RE::Actor* a_target)  // SBC 23 SBCtoDOMEnslave
		{
			auto* player = Player();
			auto* filled = Forms::PropAs<RE::TESBoundObject>("SBCDOMEnslave", "SoulGemBlackFilled");
			auto* empty = Forms::PropAs<RE::TESBoundObject>("SBCDOMEnslave", "SoulGemBlack");
			auto* msg = Forms::PropAs<RE::BGSMessage>("SBCDOMEnslave", "SBC_DOMOptionsMSG");
			auto* being = Forms::PropAs<RE::TESFaction>("SBCDOMEnslave", "DOMBeingCaptured");
			if (!a_target || !player || (being && Forms::InFaction(a_target, being))) {
				return;
			}
			const auto count = [player](RE::TESBoundObject* o) {
				if (!o) {
					return 0;
				}
				const auto counts = player->GetInventoryCounts([o](RE::TESBoundObject& x) { return &x == o; });
				const auto it = counts.find(o);
				return it == counts.end() ? 0 : it->second;
			};
			// Deviation: DoM also accepted Azura's Black Star, after a test that spawned a bandit to trap its soul
			// (CheckBlackStarEmpty, SBC 63) - and asked "GetItemCount(DA01SoulGemBlackStar) >= 0", true without the
			// Black Star (DoM bug, fixed: it ran the spawning test for every player). Here a filled black soul gem pays.
			if (count(filled) <= 0) {
				RE::DebugMessageBox("You lack a Black Soul to power the transition.");
				return;
			}
			const auto id = a_target->GetFormID();
			const auto confirm = [id, filled, empty](RE::BSScript::Variable a_button) {
				auto* t = ActorOf(id);
				auto* p = Player();
				if (!t || !p || (a_button.IsInt() && a_button.GetSInt() == 1)) {
					return;
				}
				p->RemoveItem(filled, 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
				if (empty) {
					p->AddObjectToContainer(empty, nullptr, 1, nullptr);
				}
				SbcFinalize(t);
			};
			if (msg) {
				Vm::CallNative(msg, "Show", Vm::OnResult(confirm), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
			} else {
				RE::BSScript::Variable yes;
				yes.SetSInt(0);
				confirm(yes);
			}
		}
	}

	void InstallSlavers()
	{
		const auto& r = Slots();
		logger::info("slavers: {} slaver slot(s) in {}", r.slots.size(), r.quest ? r.quest->GetFormEditorID() : "(no DOM_SlaverManager quest)");
	}

	void OnGameSlavers()
	{
		auto* player = Player();
		auto* perk = Forms::PropAs<RE::BGSPerk>("DOM_Core", "DOMRecruitPerk");
		if (player && perk) {  // DOM_Core.RegisterPerks 2710
			const bool want = Settings::Bool("HasRecruitPerk");
			if (want && !player->HasPerk(perk)) {
				player->AddPerk(perk);
				logger::info("player: perk DOMRecruitPerk added");
			} else if (!want && player->HasPerk(perk)) {
				player->RemovePerk(perk);
			}
		}
		// the slavers of the loaded save (the co-save is read before this): a slaver an older build recruited has no
		// mind, no alias state and no kSlaver yet - it gets them now (newActor = false: its sheet and ranks are kept, its
		// follow / wait ranks become its behaviour, A 1594 SetBehaviourByFaction). A kSlaver whose slot is empty retires.
		const auto& r = Slots();
		int         adopted = 0, kept = 0;
		for (std::size_t i = 0; i < r.slots.size(); ++i) {
			auto* alias = AliasById(r.quest, r.slots[i]);
			auto* a = alias ? alias->GetActorReference() : nullptr;
			if (!a) {
				continue;
			}
			if (Registry::IsSlaver(a) && Mind::Has(a)) {
				++kept;
				continue;
			}
			if (Forms::IsDeadState(a)) {
				// a slaver that died under an older build: its death event is long gone (A 1892 OnDeath -> ReleaseAlias).
				// It is released now, its trainees going back to their owner; the flag first, so the release takes its
				// ranks back too (review 19.12)
				if (!Registry::IsCaptive(a)) {
					Registry::Ensure(a).flags |= Registry::kSlaver;
				}
				logger::info("slavers: {} {:08X} in slot {} is dead - released", a->GetDisplayFullName(), a->GetFormID(), i);
				ReleaseSlaver(a, false);
				continue;
			}
			const bool fresh = !Registry::IsSlaver(a);
			Adopt(a, static_cast<int>(i), false);
			if (fresh) {
				InitialBehaviour(a, true);
			}
			++adopted;
			logger::info("slavers: {} {:08X} in slot {} given its DoM actor state (a slaver from an older build)", a->GetDisplayFullName(), a->GetFormID(), i);
		}
		for (const auto id : Registry::SlaverIDs()) {
			if (SlotOf(ActorOf(id)) < 0) {
				Retire(id, "not in a slot after the load");
			}
		}
		if (adopted || kept) {
			logger::info("slavers: {} slaver(s) with a mind after the load, {} adopted", kept + adopted, adopted);
		}
	}

	// every ~2 s: the exits DoM's events gave - a dead slaver still in its slot is released (A 1892 OnDeath, when the
	// death event was missed), a slaver whose slot was emptied by another script retires
	void TickSlavers()
	{
		static auto last = std::chrono::steady_clock::now();
		const auto  now = std::chrono::steady_clock::now();
		if (now - last < std::chrono::seconds(2)) {
			return;
		}
		last = now;
		for (const auto id : Registry::SlaverIDs()) {
			auto* a = ActorOf(id);
			if (!a) {
				continue;  // the form is gone: Registry::OnPostLoad drops the person at the next load
			}
			if (SlotOf(a) < 0) {
				Retire(id, "its slot was emptied");
			} else if (Forms::IsDeadState(a)) {
				CoD::Notify(std::string(a->GetDisplayFullName()) + " is dead");  // A 1893
				ReleaseSlaver(a, false);
			}
		}
	}

	void DefineSlavers()
	{
		const auto S = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_SlaverManager", a_fn, std::move(a_handler)); };
		S("Recruit", [](C& c) { c.ReturnScript(SlotScript(SlotOf(Slavers::Recruit(c.Arg<RE::Actor*>(0))))); });
		S("AddActor", [](C& c) {
			auto* a = c.Arg<RE::Actor*>(0);
			c.ReturnScript(Slavers::Add(a) ? SlotScript(SlotOf(a)) : nullptr);
		});
		S("ReleaseActor", [](C& c) { Slavers::Release(c.Arg<RE::Actor*>(0)); });
		S("ReleaseAlias", [](C& c) {
			if (auto* alias = c.Arg<RE::BGSRefAlias*>(0)) {
				Slavers::Release(alias->GetActorReference());
			}
		});
		S("GetActor", [](C& c) { c.ReturnScript(SlotScript(SlotOf(c.Arg<RE::Actor*>(0)))); });
		S("GetActorByIndex", [](C& c) {
			const auto all = Slavers::All();
			const int  i = c.Arg<std::int32_t>(0);
			c.ReturnScript(i >= 0 && i < static_cast<int>(all.size()) ? SlotScript(SlotOf(all[static_cast<std::size_t>(i)])) : nullptr);
		});
		S("GetActorCount", [](C& c) { c.Return(static_cast<std::int32_t>(Slavers::All().size())); });
		S("GetMaxActorCount", [](C& c) { c.Return(static_cast<std::int32_t>(Slots().slots.size())); });
		S("GetActorIndex", [](C& c) {
			const auto all = Slavers::All();
			const auto it = std::ranges::find(all, c.Arg<RE::Actor*>(0));
			c.Return(it == all.end() ? std::int32_t{ -1 } : static_cast<std::int32_t>(it - all.begin()));
		});
		S("GetAliasIndex", [](C& c) { c.Return(static_cast<std::int32_t>(SlotOf(c.Arg<RE::Actor*>(0)))); });
		const auto alias = [](C& c) {
			const int   slot = SlotOf(c.Arg<RE::Actor*>(0));
			const auto& r = Slots();
			c.Return(slot >= 0 ? AliasById(r.quest, r.slots[static_cast<std::size_t>(slot)]) : static_cast<RE::BGSRefAlias*>(nullptr));
		};
		S("GetActorAlias", alias);
		S("GetActorAliasForced", alias);
		S("GetEmptyAliasIndex", [](C& c) {  // SM 232: the first free slot, or the slot count when all are taken
			const auto& r = Slots();
			std::int32_t i = 0;
			for (; i < static_cast<std::int32_t>(r.slots.size()); ++i) {
				if (auto* a = AliasById(r.quest, r.slots[static_cast<std::size_t>(i)]); a && !a->GetActorReference()) {
					break;
				}
			}
			c.Return(i);
		});
		S("GetActorFromBase", [](C& c) {  // SM 121
			auto* base = c.Arg<RE::TESNPC*>(0);
			RE::Actor* found = nullptr;
			for (auto* a : Slavers::All()) {
				if (base && a->GetActorBase() == base) {
					found = a;
				}
			}
			c.Return(found);
		});
		S("MakeActorPlayerFriend", [](C& c) { MakePlayerFriend(c.Arg<RE::Actor*>(0)); });
		S("ClearAliases", [](C& c) {  // SM 72: the essential alias lets go of the actor
			auto* a = c.Arg<RE::Actor*>(0);
			const auto ids = Forms::PropAliasIDs(kManager, "EssentialRef");
			if (auto* essential = ids.empty() ? nullptr : AliasById(Slots().quest, ids.front()); essential && a && essential->GetActorReference() == a) {
				ClearAliasNow(essential);
			}
		});
		S("CheckSlaversNewOwner", [](C& c) {  // SM 577: a new owner who is not the player - DoM's slavers wait (sandbox)
			auto* owner = c.Arg<RE::Actor*>(0);
			const auto all = Slavers::All();
			std::int32_t n = 0;
			for (auto* a : all) {
				const auto* person = Registry::Find(a);
				if (!MindOf(a)) {  // SM 589: akActor.mind != None
					continue;
				}
				// SM 578: only the player as the owner returns early - any other owner, None included, sends them to wait
				if (!(owner && owner->IsPlayerRef()) && person && person->behaviour == Registry::Behaviour::Follow && StateOf(a) == ActorAlias::State::None) {
					Captivity::SetBehaviour(a, Registry::Behaviour::Sandbox, "new owner: the slaver waits");  // SM 590 EnterWaitSandbox
				}
				++n;
			}
			// SM 578: the player is the owner again - the actor count, nothing to do
			c.Return(owner && owner->IsPlayerRef() ? static_cast<std::int32_t>(all.size()) : n);
		});
		S("HudNotification", [](C& c) {  // SM 613: debug mode only
			if (Settings::Bool("DebugMode")) {
				CoD::Notify(c.Arg<std::string>(0));
			}
		});
		S("LogInfo", [](C& c) { logger::info("slavers: {}", c.Arg<std::string>(0)); });  // SM 603
		S("LogTrace", [](C&) {});                                                         // SM 607 (verbose mode)
		// the roster's own bookkeeping (the actor array, the script pointers, the bootstrap events): the roster is read
		// from the aliases each time here (SM 30 Initialize, 446 CheckActorAliases, 566 ReCheck, 48 RegisterForBootstrap);
		// SM 490 UpdateActorArray's index factions are written by AddSlaver / ReleaseSlaver
		for (const char* fn : { "Initialize", "CheckActorAliases", "UpdateActorArray", "ReCheck", "RegisterForBootstrap" }) {
			Shim::Quiet("DOM_SlaverManager", fn);
		}

		// --- DOMFarmhands.esp (the Creation Club farm): its dialogue fragments with natives ---
		const auto recruit = [](C& c, int a_kind) {
			auto* t = c.Arg<RE::Actor*>(0) ? c.Arg<RE::Actor*>(0) : c.Arg<RE::TESObjectREFR*>(0) ? c.Arg<RE::TESObjectREFR*>(0)->As<RE::Actor>() : nullptr;
			auto* quest = OwningQuest(c);
			if (!t) {
				return;
			}
			if (IsCaptive(t)) {
				if (a_kind == 0) {
					OnDutyOrder(t, 1, "will be working in the plantation", "plantation farmhand", 5);
				} else if (a_kind == 1) {
					OnDutyOrder(t, 1, "will be working in the plantation", "plantation slave", 5);
					if (auto* overseer = FarmAlias(quest, "Alias_Overseer"); overseer && IsCaptive(overseer)) {
						TrainerOf(t, overseer);  // DOM_AssignTrainee
					}
				} else {
					OnDutyOrder(t, 2, "has been promoted to overseer of the plantation", "plantation overseer", 0);
					for (const char* fh : { "Alias_Farmhand1", "Alias_Farmhand2" }) {  // DOM_AssignTrainer
						if (auto* f = FarmAlias(quest, fh); f && IsCaptive(f)) {
							TrainerOf(f, t);
						}
					}
				}
			}
			if (a_kind == 2) {
				if (quest) {
					Vm::CallMethod(quest, "ccvsvsse004_farmmodmanagerscript", "HireOverseer", Vm::Callback{}, t);
				}
			} else {
				Farm(quest, "HireFarmhand", t, a_kind == 1);
			}
		};
		Shim::On("DOMFarmHandsRecruit", "Fragment_0", [recruit](C& c) { recruit(c, 0); });
		Shim::On("DOMFarmHandsRecruit", "DOM_Recruit", [recruit](C& c) { recruit(c, 0); });
		Shim::On("DOMFarmHandsRecruitSlave", "Fragment_0", [recruit](C& c) { recruit(c, 1); });
		Shim::On("DOMFarmHandsRecruitSlave", "DOM_Recruit", [recruit](C& c) { recruit(c, 1); });
		Shim::On("DOMFarmHandRecruitOverseer", "Fragment_0", [recruit](C& c) { recruit(c, 2); });
		Shim::On("DOMFarmHandRecruitOverseer", "DOM_Recruit", [recruit](C& c) { recruit(c, 2); });
		// the assign helpers are steps of DOM_Recruit above (the trainer / trainee link)
		Shim::Quiet("DOMFarmHandsRecruitSlave", "DOM_AssignTrainee");
		Shim::Quiet("DOMFarmHandRecruitOverseer", "DOM_AssignTrainer");
		const auto dismiss = [](C& c, int a_which) {  // 1 / 2 farmhand, 0 overseer
			auto* t = c.Arg<RE::Actor*>(0) ? c.Arg<RE::Actor*>(0) : c.Arg<RE::TESObjectREFR*>(0) ? c.Arg<RE::TESObjectREFR*>(0)->As<RE::Actor>() : nullptr;
			if (auto* quest = OwningQuest(c)) {
				a_which == 0 ? (void)Vm::CallMethod(quest, "ccvsvsse004_farmmodmanagerscript", "DismissOverseer", Vm::Callback{}) :
							   (void)Vm::CallMethod(quest, "ccvsvsse004_farmmodmanagerscript", "DismissFarmhand", Vm::Callback{}, static_cast<std::int32_t>(a_which), true);
			}
			if (IsCaptive(t)) {
				Captivity::SetBehaviour(t, Registry::Behaviour::Follow, "farm: dismissed");  // akActor.EnterFollow()
			}
		};
		Shim::On("DOMFarmhandsDismiss", "Fragment_0", [dismiss](C& c) { dismiss(c, 1); });
		Shim::On("DOMFarmhandsDismiss", "DOM_Dismiss", [dismiss](C& c) { dismiss(c, 1); });
		Shim::On("DOMFarmHand2Dismiss", "Fragment_0", [dismiss](C& c) { dismiss(c, 2); });
		Shim::On("DOMFarmHand2Dismiss", "DOM_Dismiss", [dismiss](C& c) { dismiss(c, 2); });
		Shim::On("DOMFarmHandsDismissOverseer", "Fragment_0", [dismiss](C& c) { dismiss(c, 0); });
		Shim::On("DOMFarmHandsDismissOverseer", "DOM_Dismiss", [dismiss](C& c) { dismiss(c, 0); });

		// --- DOMSBC.esp: an SBC captive becomes a DoM slave (SBCDOMEnslave) ---
		const auto sbc = [](C& c) {
			auto* t = c.Arg<RE::Actor*>(0) ? c.Arg<RE::Actor*>(0) : c.Arg<RE::TESObjectREFR*>(0) ? c.Arg<RE::TESObjectREFR*>(0)->As<RE::Actor>() : nullptr;
			SbcEnslave(t);
		};
		Shim::On("SBCDOMEnslave", "Fragment_2", sbc);
		Shim::On("SBCDOMEnslave", "SBCtoDOMEnslave", sbc);
		Shim::On("SBCDOMEnslave", "Finalize", [](C& c) { SbcFinalize(c.Arg<RE::Actor*>(0)); });
		Shim::On("SBCDOMEnslave", "CheckBlackStarEmpty", [](C& c) { c.Return(true); });  // see SbcEnslave: the Black Star is not used
	}
}

namespace CoD::Slavers
{
	bool IsSlaver(RE::Actor* a_actor) { return Rest::Detail::SlotOf(a_actor) >= 0; }

	RE::Actor* Recruit(RE::Actor* a_actor)  // SM 256
	{
		if (!a_actor || Rest::Detail::Refused(a_actor)) {  // SM 259-293
			return nullptr;
		}
		Rest::Detail::MakePlayerFriend(a_actor);  // SM 295
		CoreFamily::CloneOrNot(a_actor);          // SM 297: no copy - its clean steps on the original
		Registry::SetRank(a_actor, "DOMNoCleanCrimeFaction", 1);  // SM 317 (AfterAssign's SetCrimeFaction decides again)
		if (!Add(a_actor)) {  // SM 320
			// DoM bug, fixed: DoM trained the slaver skill (SM 322) even when nobody was recruited
			return nullptr;
		}
		if (auto* player = RE::PlayerCharacter::GetSingleton()) {
			Mind::TrainSkill(player, 16, 0.5f);  // SM 322 DOM01.TrainSkillSlaver
		}
		CorePlayer::HasRecruited(a_actor);  // SM 323 DOMPlayerAlias.HasRecruited (P 910)
		return a_actor;
	}

	bool Add(RE::Actor* a_actor) { return Rest::Detail::AddSlaver(a_actor); }

	void Release(RE::Actor* a_actor) { Rest::Detail::ReleaseSlaver(a_actor, false); }
	void Dismiss(RE::Actor* a_actor) { Rest::Detail::ReleaseSlaver(a_actor, true); }

	RE::BSTSmartPointer<RE::BSScript::Object> Script(RE::Actor* a_actor) { return Rest::Detail::SlotScript(Rest::Detail::SlotOf(a_actor)); }

	std::vector<RE::Actor*> All()
	{
		std::vector<RE::Actor*> out;
		const auto&             r = Rest::Detail::Slots();
		for (const auto id : r.slots) {
			if (auto* alias = Rest::Detail::AliasById(r.quest, id); alias && alias->GetActorReference()) {
				out.push_back(alias->GetActorReference());
			}
		}
		return out;
	}
}
