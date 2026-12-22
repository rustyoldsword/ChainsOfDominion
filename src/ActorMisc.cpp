#include "ActorInternal.h"

#include "Animator.h"
#include "Captivity.h"
#include "Devices.h"
#include "Forms.h"
#include "Mind.h"
#include "Settings.h"
#include "Sex.h"

// The small pieces of DOM_Actor (A <line>) and DOM_Interactor (I <line>) the content and the other natives still
// reach: property accessors backed by the sheet, the plain idles, the notifications, tie-up entry points with a pose,
// sacrifice, the state hooks DoM's own loops called, and DOM_Interactor's queries for an actor that may or may not be
// a captive. Contract: docs-actor-contract.md 9-10.
namespace CoD::ActorAlias
{
	namespace
	{
		using C = Shim::Call;
		using B = Registry::Behaviour;

		RE::Actor* Self(C& c)
		{
			auto* actor = c.SelfActor();
			return IsCaptive(actor) ? actor : nullptr;
		}

		// the sheet flags behind DOM_Actor's bool properties (A 3960-4660): the getter reads the faction, the setter is
		// SetBoolFaction as DoM's setter
		struct Flag
		{
			const char* prop;
			const char* faction;
		};
		constexpr Flag kFlags[] = { { "has_armor", "DOMHasArmor" }, { "has_body_armor", "DOMHasBodyArmor" }, { "has_shield", "DOMHasShield" },
			{ "has_weapon", "DOMHasWeapon" }, { "has_jewelry", "DOMHasJewelry" }, { "is_restrained", "DOMHasRestrains" }, { "is_leashed", "DOMIsLeashed" } };

		// the DoM behaviour strings Captivity owns (the others are ActorAlias' State names)
		constexpr std::pair<const char*, B> kCore[] = { { "do_nothing", B::None }, { "wait", B::Wait }, { "wait_sandbox", B::Sandbox }, { "follow_player", B::Follow },
			{ "flee_and_cower", B::Fleeing }, { "tied", B::Tied }, { "chained", B::Chained }, { "restrained", B::Restrained } };

		// A 18171 the behaviour setter, by name
		void SetBehaviourByName(RE::Actor* a_actor, const std::string& a_name)
		{
			for (const auto& [name, b] : kCore) {
				if (a_name == name) {
					Captivity::SetBehaviour(a_actor, b, "behaviour set by name");
					return;
				}
			}
			for (int i = 1; i < static_cast<int>(State::kCount); ++i) {
				if (a_name == Name(static_cast<State>(i))) {
					Enter(a_actor, static_cast<State>(i), "behaviour set by name");
					return;
				}
			}
			logger::info("actor alias: {} behaviour '{}' unknown here (bathing / sex / bag)", ActorName(a_actor), a_name);
		}

		std::string BehaviourName(RE::Actor* a_actor)
		{
			const auto st = StateName(a_actor);
			if (!st.empty()) {
				return st;
			}
			const auto* person = Registry::Find(a_actor);
			for (const auto& [name, b] : kCore) {
				if (person && person->behaviour == b) {
					return name;
				}
			}
			return "do_nothing";
		}

		// A 6719 EnterRestrainedBehaviour (tie up, chained, restrained with a pose): the pose of the order, Captivity's state
		void EnterHeld(C& c, RE::Actor* a_actor, B a_behaviour)
		{
			auto* person = Registry::Find(a_actor);
			if (!person || IsOnDuty(a_actor)) {
				return;
			}
			const auto pose = c.Arg<std::string>(2);
			if (a_behaviour == B::Tied) {
				if (!pose.empty()) {
					person->pose = pose;
				}
				Captivity::TieUp(a_actor, "order: tie up");
				return;
			}
			person->pose = pose.empty() ? PoseFor(a_actor, a_behaviour == B::Chained ? "DOMTiedUpChained" : "DOMTiedUpPost", a_behaviour == B::Chained ? "DOMTiedUpChained" : "DOMTiedUpPost",
												  "IdleHandsBehindBack", "IdleHandsBehindBack")
			                            : pose;
			Captivity::SetBehaviour(a_actor, a_behaviour, a_behaviour == B::Chained ? "order: chained" : "order: restrained");
		}

		bool Tied(RE::Actor* a_actor) { return Registry::Rank(a_actor, "DOMActionTied") > 0; }
	}

	void DefineMisc()
	{
		const auto A = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Actor", a_fn, std::move(a_handler)); };

		// --- properties ---
		for (const auto& f : kFlags) {
			Shim::On("DOM_Actor", std::string("get:") + f.prop, [f](C& c) { c.Return(Registry::In(c.SelfActor(), f.faction)); });
			Shim::On("DOM_Actor", std::string("set:") + f.prop, [f](C& c) {
				if (auto* a = Self(c)) {
					c.Arg<bool>(0) ? Registry::SetRank(a, f.faction, 1) : Registry::Remove(a, f.faction);
				}
			});
		}
		A("get:behaviour", [](C& c) { c.Return(BehaviourName(c.SelfActor())); });
		A("set:behaviour", [](C& c) { if (auto* a = Self(c)) { SetBehaviourByName(a, c.Arg<std::string>(0)); } });
		A("get:canMove", [](C& c) { c.Return(CanMove(c.SelfActor())); });
		A("set:canMove", [](C& c) { if (auto* a = Self(c)) { SetRestrainedState(a, !c.Arg<bool>(0)); } });
		A("get:canIdle", [](C& c) { c.Return(CanIdle(c.SelfActor())); });          // A 246-306 (R1: was the flag alone)
		A("get:canIdleSoft", [](C& c) { c.Return(CanIdleSoft(c.SelfActor())); });  // A 315
		A("set:canIdle", [](C& c) {
			if (auto* a = Self(c)) {
				c.Arg<bool>(0) ? Registry::Remove(a, "DOMIdleNotAllowed") : Registry::SetRank(a, "DOMIdleNotAllowed", 1);
			}
		});
		A("get:canAnimate", [](C& c) { c.Return(CanAnimate(c.SelfActor())); });  // A 149, the shared getter
		A("get:canAnimateLocal", [](C& c) { c.Return(!Animator::Busy(c.SelfActor())); });
		A("get:canAnimateGlobal", [](C& c) { c.Return(true); });
		for (const char* name : { "set:canAnimate", "set:canAnimateLocal", "set:canAnimateGlobal", "set:behaviour_working", "set:reset_on_behaviour_change",
				 "set:is_initializing", "set:is_moving", "set:is_in_city", "set:is_in_dungeon", "set:equip_inventory_busy" }) {
			Shim::On("DOM_Actor", name, [](C&) {});  // computed here from the state: DoM's cached values have nothing to hold
		}
		A("get:canRunAway", [](C& c) { c.Return(CanRunAway(c.SelfActor())); });
		A("get:behaviour_working", [](C& c) {
			const auto st = StateOf(c.SelfActor());
			c.Return(st == State::Work || st == State::CleanHouse || st == State::Guard || st == State::Travel || IsOnDuty(c.SelfActor()) ||
					 st == State::FollowTrainer || st == State::FollowTarget || st == State::Punishing);
		});
		A("get:reset_on_behaviour_change", [](C& c) { c.Return(true); });
		A("get:is_initializing", [](C& c) { c.Return(false); });
		A("get:equip_inventory_busy", [](C& c) { c.Return(false); });
		A("get:is_moving", [](C& c) { auto* m = MindOf(c.SelfActor()); c.Return(m && m->aa_is_moving()); });
		A("get:is_in_city", [](C& c) { auto* m = MindOf(c.SelfActor()); c.Return(m && m->aa_is_in_city()); });
		A("get:is_in_dungeon", [](C& c) { auto* m = MindOf(c.SelfActor()); c.Return(m && m->aa_is_in_dungeon()); });
		A("get:has_gold", [](C& c) { auto* a = c.SelfActor(); c.Return(a && a->GetGoldAmount() > 0); });

		// --- queries ---
		A("IsTied", [](C& c) { c.Return(Tied(c.SelfActor())); });
		A("IsTiedCanKneel", [](C& c) {  // A 13640: a kneeling tie-up pose
			const auto* person = Registry::Find(c.SelfActor());
			c.Return(person && person->behaviour == B::Tied && (person->pose.find("ZapWriPose") != std::string::npos || person->pose.find("ZapWriStruggle") != std::string::npos));
		});
		A("IsFollowingPlayer", [](C& c) { c.Return(Registry::Rank(c.SelfActor(), "DOMActionFollowing") == 1); });
		A("IsInTraining", [](C& c) {
			const auto st = StateOf(c.SelfActor());
			c.Return(st == State::Punishing || st == State::FetchTrainee || st == State::PunishTrainee);
		});
		A("IsLeashed", [](C& c) { auto* a = c.SelfActor(); c.Return(a && (Registry::In(a, "DOMIsLeashed") || Devices::WornLeash(a))); });
		A("CanResetBehaviour", [](C& c) {
			const auto st = StateOf(c.SelfActor());
			c.Return(st != State::WaitInBag && st != State::RunningAway && st != State::RestrainedInFurniture);
		});
		// A 90 canAnimate && canAnimateLocal: the shared CanAnimate holds both (3D, not mounted - A 162, missing in this copy -
		// no SexLab / OStim scene, no DoM or local animation)
		A("CanAnimateActor", [](C& c) { c.Return(CanAnimate(c.SelfActor())); });

		// --- the state hooks DoM's own loops called (now the main ticker's) ---
		A("OnBehaviourUpdate", [](C& c) { if (auto* a = Self(c)) { UpdateState(a, Ensure(a)); } });
		A("OnBehaviourUpdateGameTime", [](C& c) { if (auto* a = Self(c)) { UpdateStateGameTime(a, Ensure(a)); } });
		// DoM bug, fixed: RestartBehaviour / SpecialReset re-ran StartBehaviour without EndBehaviour, so one-shot effects
		// (bondage counters, kinks, the "InBag" event) came twice (A 12036 / 11970); the state is re-applied instead
		for (const char* name : { "OnBehaviourLoad", "OnBehaviourCellLoad", "OnBehaviourLocationChange", "ResumeBehaviour", "RestartBehaviour" }) {
			Shim::On("DOM_Actor", name, [](C& c) { if (auto* a = Self(c)) { LoadState(a, Ensure(a)); a->EvaluatePackage(); } });
		}
		A("SpecialReset", [](C& c) {  // A 11970 (the Disable / Enable blink is left out)
			if (auto* a = Self(c)) {
				Calm(a);
				ResetPose(a);
				LoadState(a, Ensure(a));
				a->Update3DModel();
				a->EvaluatePackage();
			}
		});
		A("UpdateIsMovingOnTick", [](C& c) { if (auto* a = Self(c)) { MovingTick(a, Ensure(a)); } });
		A("HandleRegenOnUpdate", [](C& c) { if (auto* m = MindOf(Self(c))) { m->RegenHealth(Setting("ActorRegenAmount")); } });
		A("HandleDialogueOnActivate", [](C& c) {  // A 12099
			if (auto* a = Self(c)) {
				Pap(a, "SetAlpha", 1.0f, false);
				if (a->IsInCombat()) {
					Forms::StopCombatAlarm(a);
					a->StopCombat();
				}
			}
		});
		// Interactions' native OnHit (Interactions.cpp) does the health, alarm and hostility tests of the hit
		for (const char* name : { "HandleHealthOnHit", "HandleAlarmOnHit", "HitIsHostile", "OnHitUpdate" }) {
			Shim::Quiet("DOM_Actor", name);
		}
		A("OpenInventory", [](C& c) { if (auto* a = Self(c)) { Captivity::OpenInventory(a); } });
		A("QueueNiNodeUpdate", [](C& c) { if (auto* a = Self(c)) { a->Update3DModel(); } });
		A("SetLookAtTarget", [](C& c) {  // A 7109
			if (auto* a = Self(c)) {
				const auto* s = Find(a);
				for (auto id : { s ? s->trainer : 0, s ? s->trainee : 0, s ? s->target : 0 }) {
					if (auto* other = ActorOf(id)) {
						RE::TESObjectREFR* at = other;
						Pap(a, "SetLookAt", std::move(at), false);
						return;
					}
				}
				Pap(a, "ClearLookAt");
			}
		});

		// --- tie-up entry points with a pose (A 6824-6905) ---
		A("EnterTieUp", [](C& c) { if (auto* a = Self(c)) { EnterHeld(c, a, B::Tied); } });
		A("EnterChained", [](C& c) { if (auto* a = Self(c)) { EnterHeld(c, a, B::Chained); } });
		A("EnterRestrained", [](C& c) { if (auto* a = Self(c)) { EnterHeld(c, a, B::Restrained); } });
		A("ExitTieUp", [](C& c) { if (auto* a = Self(c)) { Captivity::Untie(a, "order: untie"); } });
		A("ExitTieUpIfTied", [](C& c) {
			if (auto* a = Self(c); a && !IsOnDuty(a) && (Tied(a) || Registry::In(a, "DOMHasRestrains"))) {
				Captivity::Untie(a, "untied for an order");
			}
		});

		// --- the plain idles (A 7838-9011) ---
		A("Anim_IdleByString", [](C& c) { if (auto* a = Self(c); a && CanIdle(a)) { Anim(a, c.Arg<std::string>(0)); } });  // A 7864
		A("Anim_LocalByString", [](C& c) { AnimLocal(Self(c), c.Arg<std::string>(0)); });  // A 7838
		A("Anim_ForcedByString", [](C& c) { if (auto* a = Self(c)) { Anim(a, c.Arg<std::string>(0)); } });
		// A 7855: canAnimate && canAnimateLocal (behaviour_is_busy has no counterpart here)
		A("Anim_PoseByString", [](C& c) { if (auto* a = Self(c); a && CanAnimate(a)) { Calm(a); Anim(a, c.Arg<std::string>(0)); } });
		A("Anim_EndReset", [](C& c) { if (auto* a = Self(c)) { ResetPose(a); } });
		A("Anim_IdleStop", [](C& c) { if (auto* m = MindOf(Self(c))) { m->aa_PlayIdle("IdleStop_Loose"); } });
		A("Anim_Cower", [](C& c) { if (auto* m = MindOf(Self(c))) { m->aa_Anim_Cower(); } });
		A("Anim_Cries", [](C& c) { if (auto* m = MindOf(Self(c))) { m->aa_Anim_Cries(); } });
		A("Anim_CrossArms", [](C& c) { if (auto* m = MindOf(Self(c))) { m->aa_Anim_CrossArms(); } });
		A("Anim_LookDown", [](C& c) { if (auto* m = MindOf(Self(c))) { m->aa_Anim_LookDown(); } });
		A("Anim_Nervous", [](C& c) { if (auto* m = MindOf(Self(c))) { m->aa_Anim_Nervous(); } });
		A("Anim_WarmArms", [](C& c) { auto* m = MindOf(Self(c)); c.Return(m && m->aa_Anim_WarmArms()); });
		A("Anim_AggressiveGesture", [](C& c) { if (auto* m = MindOf(Self(c))) { m->aa_Anim_AggressiveGesture(); } });
		A("Anim_WipeBrow", [](C& c) { if (auto* m = MindOf(Self(c)); m && m->aa_canIdle()) { m->aa_PlayIdle("IdleWipeBrow"); } });
		A("Anim_OnFour", [](C& c) { if (auto* a = Self(c); a && CanIdle(a)) { Anim(a, "DOMWalkOnFour"); } });  // A 8337
		A("Anim_Attack", [](C& c) { if (auto* a = Self(c); a && CanMove(a)) { Anim(a, "attackStart"); } });
		A("Anim_BleedOutStart", [](C& c) { if (auto* a = Self(c); a && a->Is3DLoaded()) { Calm(a); Anim(a, "BleedOutStart"); } });
		A("Anim_BleedOutStop", [](C& c) { if (auto* m = MindOf(Self(c))) { Calm(m->akRef); m->aa_PlayIdle("BleedOutStop"); } });
		A("Anim_Brand", [](C& c) { if (auto* a = Self(c); a && c.Arg<RE::Actor*>(0)) { Animator::Play(a, c.Arg<RE::Actor*>(0), "DOMBranding", false); } });
		A("Anim_VictimTieUpEnter", [](C& c) { if (auto* a = Self(c)) { Anim(a, "DOMTieUpEnter"); } });
		A("Anim_VictimTieUpExit", [](C& c) { if (auto* a = Self(c); a && CanIdle(a)) { Anim(a, "DOMTieUpExit"); } });  // A 8672
		// A 8688 (the canIdle test was lost in the port)
		A("Anim_AggressorTyingUp", [](C& c) { if (auto* a = Self(c); a && CanIdle(a)) { Anim(a, PoseFor(a, "DOMIdleTieUp", "DOMIdleTieUp", "IdleLockpick", "IdleLockpick")); } });
		A("Anim_AggressorByString", [](C& c) {
			if (auto* abuser = c.Arg<RE::Actor*>(0); abuser && (!abuser->IsPlayerRef() || Toggle("DoAnimPlayerTieup"))) {
				Calm(abuser);
				Anim(abuser, c.Arg<std::string>(1));
			}
		});
		A("Anim_AggressorReset", [](C& c) {
			if (auto* abuser = c.Arg<RE::Actor*>(0); abuser && (!abuser->IsPlayerRef() || Toggle("DoAnimPlayerTieup"))) {
				Anim(abuser, "IdleForceDefaultState");
			}
		});

		// --- notifications (A 22135-22251): the mind's message levels ---
		A("SendNotification", [](C& c) { if (auto* m = MindOf(Self(c))) { m->SendNotification(c.Arg<std::string>(0)); } });
		A("SendNotificationAbuse", [](C& c) { if (auto* m = MindOf(Self(c))) { m->SendNotificationAbuse(c.Arg<std::string>(0)); } });
		A("SendNotificationAction", [](C& c) { if (auto* m = MindOf(Self(c))) { m->SendNotificationAction(c.Arg<std::string>(0)); } });
		A("SendNotificationEmotion", [](C& c) { if (auto* m = MindOf(Self(c))) { m->SendNotificationEmotion(c.Arg<std::string>(0)); } });
		A("SendNotificationFriends", [](C& c) { if (auto* m = MindOf(Self(c))) { m->SendNotificationFriends(c.Arg<std::string>(0)); } });
		A("SendNotificationOrder", [](C& c) { if (auto* m = MindOf(Self(c))) { m->SendNotificationOrder(c.Arg<std::string>(0)); } });
		A("SendNotificationMaster", [](C& c) { if (auto* m = MindOf(Self(c))) { m->SendNotificationMaster(c.Arg<std::string>(0), c.Arg<std::string>(1)); } });
		A("SendNotificationEmotionMaster", [](C& c) { if (auto* m = MindOf(Self(c))) { m->SendNotificationMaster(c.Arg<std::string>(0), c.Arg<std::string>(1)); } });
		A("SendNotificationOrderMaster", [](C& c) { if (auto* m = MindOf(Self(c))) { m->SendNotificationOrderMaster(c.Arg<std::string>(0), c.Arg<std::string>(1)); } });

		// --- sacrifice (A 3860 / 3876) ---
		A("PrepareForSacrifice", [](C& c) {
			auto* a = Self(c);
			auto* m = MindOf(a);
			if (!m) {
				return;
			}
			m->DamageHealth();
			const int rank = Registry::Rank(a, "DOMToBeSacrificed");
			Registry::SetRank(a, "DOMToBeSacrificed", 2);
			if (rank < 1) {
				m->TrainFear(20.0f);
				m->TrainSubmission(10.0f);
				m->TrainRespect(10.0f);
				m->MakeAngryFor(40.0f);
			} else {
				m->MakeAngryFor(20.0f);
			}
		});
		A("UnprepareForSacrifice", [](C& c) {
			if (auto* m = MindOf(Self(c))) {
				m->RestoreHealth();
				Registry::SetRank(m->akRef, "DOMToBeSacrificed", 1);
			}
		});

		// --- DOM_Interactor: the queries for an actor that may or may not be a captive (I 154-1150) ---
		const auto I = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Interactor", a_fn, std::move(a_handler)); };
		const auto female = [](RE::Actor* a) {
			const auto* base = a ? a->GetActorBase() : nullptr;
			return base && base->GetSex() == RE::SEX::kFemale;
		};
		I("GetActorObjective", [female](C& c) { c.Return(std::string(female(c.Arg<RE::Actor*>(0)) ? "her" : "him")); });
		I("GetActorPossessive", [female](C& c) { c.Return(std::string(female(c.Arg<RE::Actor*>(0)) ? "her" : "his")); });
		I("GetActorPronoun", [female](C& c) { c.Return(std::string(female(c.Arg<RE::Actor*>(0)) ? "she" : "he")); });
		I("GetActorName", [](C& c) { c.Return(ActorName(c.Arg<RE::Actor*>(0))); });
		I("GetActorGoodName", [female](C& c) {
			auto* m = MindOf(c.Arg<RE::Actor*>(0));
			c.Return(std::string((m ? m->actorSex % 2 == 1 : female(c.Arg<RE::Actor*>(0))) ? "girl" : "boy"));
		});
		I("GetActorBadName", [female](C& c) {
			auto* m = MindOf(c.Arg<RE::Actor*>(0));
			c.Return(std::string((m ? m->actorSex % 2 == 1 : female(c.Arg<RE::Actor*>(0))) ? "bitch" : "bastard"));
		});
		I("GetBehaviour", [](C& c) {  // I 391
			auto* a = c.Arg<RE::Actor*>(0);
			if (!a || a->IsPlayerRef()) {
				c.Return(std::string{});
			} else if (IsCaptive(a)) {
				c.Return(BehaviourName(a));
			} else {
				c.Return(std::string(Tied(a) ? "tied" : ""));
			}
		});
		I("SetBehaviour", [](C& c) {  // I 404
			auto* a = c.Arg<RE::Actor*>(0);
			const auto beh = c.Arg<std::string>(3);
			if (!a || beh.empty()) {
				return;
			}
			if (IsCaptive(a)) {
				SetBehaviourByName(a, beh);
			} else if (beh == "tied") {
				Captivity::TieStranger(a, false);
			}
		});
		// DoM bug, fixed: a caught runaway stayed out of the player-ally / prisoner factions the call for help took away
		// (TurnOnCrime), so she stayed hostile and could not be talked to; the crime faction is turned off on capture
		I("CheckRunningAway", [](C& c) { CatchRunaway(c.Arg<RE::Actor*>(0)); });
		I("ActorIsInCity", [](C& c) {
			auto* a = c.Arg<RE::Actor*>(0);
			auto* loc = a ? a->GetCurrentLocation() : nullptr;
			auto* city = Forms::Get<RE::BGSKeyword>("LocTypeCity");
			auto* town = Forms::Get<RE::BGSKeyword>("LocTypeTown");
			c.Return(loc && ((city && loc->HasKeyword(city)) || (town && loc->HasKeyword(town))));
		});
		I("HasTraining", [](C& c) { auto* a = c.Arg<RE::Actor*>(0); c.Return(Registry::In(a, "DOMTrainSubmission") && Registry::In(a, "DOMTrainFear")); });
		I("IsDevotedNPC", [](C& c) {  // I 969
			auto* a = c.Arg<RE::Actor*>(0);
			auto* by = c.Arg<RE::Actor*>(1);
			auto* x = a ? a->GetActorBase() : nullptr;
			auto* y = by ? by->GetActorBase() : nullptr;
			auto* rel = x && y ? RE::BGSRelationship::GetRelationship(x, y) : nullptr;
			c.Return((rel && 4 - static_cast<int>(rel->level.get()) >= 4) || Registry::In(a, "DOMMoodInlove") || Registry::In(a, "DOMMoodLoyal"));
		});
		I("IsDevoted", [](C& c) {
			auto* a = c.Arg<RE::Actor*>(0);
			auto* m = MindOf(a);
			c.Return(m ? m->IsDevoted() : (Registry::In(a, "DOMMoodInlove") || Registry::In(a, "DOMMoodLoyal")));
		});
		I("IsScaredToObeyNPC", [](C& c) {  // I 1017
			auto* a = c.Arg<RE::Actor*>(0);
			c.Return(static_cast<float>(Registry::Rank(a, "DOMTrainFear")) >= Mind::RandomFloat() * 10.0f + 65.0f || Registry::In(a, "DOMMoodAfraid"));
		});
		I("IsBrokenNPC", [](C& c) {  // I 982
			auto* a = c.Arg<RE::Actor*>(0);
			c.Return(Registry::In(a, "DOMMoodInlove") || Registry::In(a, "DOMMoodLoyal") ||
					 static_cast<float>(Registry::Rank(a, "DOMTrainSubmission")) >= Mind::RandomFloat() * 10.0f + 85.0f || Registry::In(a, "DOMMoodBroken") ||
					 Registry::In(a, "DOMMoodShock") || Registry::Rank(a, "DOMMoodAfraid") == 2);
		});
		I("TrainNb", [](C& c) {  // I 210
			auto* a = c.Arg<RE::Actor*>(0);
			auto* f = c.Arg<RE::TESFaction*>(1);
			if (a && f) {
				const int rank = Registry::Rank(a, f);
				if (rank < 127) {
					Registry::SetRank(a, f, std::max(rank, 0) + 1);
				}
			}
		});
		I("SendAnimation", [](C& c) {  // I 154
			auto* a = c.Arg<RE::Actor*>(0);
			const auto pose = c.Arg<std::string>(1);
			if (a && !pose.empty()) {
				Calm(a);
				if (pose == "IdleHandsBehindBack") {
					Anim(a, "IdleForceDefaultState");
				}
				Anim(a, pose);
			}
		});
		I("PlayIdleReset", [](C& c) { if (auto* a = c.Arg<RE::Actor*>(0)) { IsCaptive(a) ? ResetPose(a) : Anim(a, "IdleForceDefaultState"); } });
		I("CheckActorForAnimation", [](C& c) { if (auto* a = c.Arg<RE::Actor*>(0)) { Calm(a); } });
		// I 2379: a slave answers with her alias' CanAnimateActor (the shared CanAnimate, mount included); anyone else is
		// only refused in a scene (DoM read its DOMAnimatingFaction alone; SexLab / OStim and no 3D refuse too here)
		I("CanAnimateActor", [](C& c) {
			auto* a = c.Arg<RE::Actor*>(0);
			c.Return(a && (IsCaptive(a) ? CanAnimate(a) : a->Is3DLoaded() && !SceneBusy(a)));
		});
		I("HudNotification", [](C& c) { CoD::Notify(c.Arg<std::string>(0)); });
		I("SendNotificationOrder", [](C& c) {
			auto* m = MindOf(c.Arg<RE::Actor*>(0));
			m ? m->SendNotificationOrder(c.Arg<std::string>(2)) : CoD::Notify(c.Arg<std::string>(2));
		});
		for (const char* name : { "Initialize", "LogInfo", "LogTrace" }) {
			Shim::Quiet("DOM_Interactor", name);  // the AFT factions are read where they are needed; logs go to the plugin log
		}
	}
}
