#include "ActorInternal.h"

#include "Animations.h"
#include "Animator.h"
#include "Api.h"
#include "Captivity.h"
#include "Clothes.h"
#include "Devices.h"
#include "Forms.h"
#include "Settings.h"
#include "Sex.h"

// DOM_Actor's alias state, its two update loops and its engine events (contract: docs-actor-contract.md section 1).
// The DoM state machine (one Papyrus state per behaviour string) is one State per captive here; Captivity's
// SetBehaviour stays the only behaviour setter and calls back into this file through its Extension.
namespace CoD::ActorAlias
{
	namespace
	{
		constexpr std::uint32_t kVersion = 1;

		std::unordered_map<RE::FormID, Slave> g_slaves;
		State                                 g_pending{ State::None };  // the state Enter() is switching to

		using B = Registry::Behaviour;

		constexpr const char* kNames[] = { "", "wait_in_bag", "on_duty", "on_duty_clean", "on_duty_work", "on_duty_restrained", "on_duty_overseer",
			"follow_trainer", "follow_target", "running_away", "pose", "masturbate", "restrained_in_furniture", "pose_in_furniture", "clean_house", "work",
			"guard", "travel", "jail_stand", "jail_sandbox", "jail_restrained", "jail_travel", "punishing", "fetch_trainee", "punish_trainee", "sextraining",
			"fetch_sextrainee", "train_trainee", "orgytraining", "fetch_orgytrainees", "orgy_trainees" };
		static_assert(std::size(kNames) == static_cast<std::size_t>(State::kCount));

		bool IsDuty(State a_state) { return a_state >= State::OnDuty && a_state <= State::OnDutyOverseer; }

		// A 18236 CanResetBehaviour: false in these states (entering the same state again does nothing)
		bool CanReset(State a_state)
		{
			return a_state != State::WaitInBag && a_state != State::RunningAway && a_state != State::RestrainedInFurniture;
		}

		// --- the Captivity extension: DOM_Actor's behaviour setter (A 18171-18230) around Captivity's own states -------
		bool Veto(RE::Actor* a_actor, B a_new)
		{
			auto* s = Find(a_actor);
			// A 18192: on duty, only do_nothing and wait_in_bag are accepted
			if (s && IsDuty(s->state) && a_new != B::None && a_new != B::Bagged && !(a_new == B::OnDuty && IsDuty(g_pending))) {
				return true;
			}
			if (s && IsDuty(s->state) && a_new == B::OnDuty && IsDuty(g_pending)) {
				return true;  // A 18192: another EnterOnDuty* while on duty is refused too (ExitOnDuty first)
			}
			// A 18180-18186: a passed-out slave and one in a SexLab / OStim scene keep their behaviour (release is not a
			// behaviour change: Captivity::Release goes on regardless)
			if (a_new != B::None) {
				if (auto* m = MindOf(a_actor); m && m->IsPassedOut()) {
					return true;
				}
				// A 136 canAnimateSexlab reads DOMSexlab.IsAnimating: a SexLab / OStim scene started by another mod
				// gives no DOMAnimatingFaction, and a slave ran away from the player in the middle of one (16.12)
				// (not SceneBusy: the setter read canAnimateSexlab only - DoM sets behaviours from inside its own animations)
				if (Sex::IsAnimating(a_actor)) {
					return true;
				}
			}
			return false;
		}

		void Leave(RE::Actor* a_actor, B)
		{
			auto* s = Find(a_actor);
			if (!s) {
				return;
			}
			if (s->state != State::None) {
				const auto old = s->state;
				EndState(a_actor, *s, old);
				s->state = State::None;
			}
			// A 18334 SetPrevPoseState: the pose marker goes; the pose is kept for ResumePose
			DeleteRef(s->poseMarker);
			if (!s->quietPose.empty()) {
				s->prevPoseId = s->poseId;
				s->prevQuietPose = s->quietPose;
				s->poseId = 0;
				s->quietPose.clear();
				s->strugglePose.clear();
			}
			s->struggling = false;
		}

		State DefaultFor(B a_behaviour)
		{
			switch (a_behaviour) {
			case B::Pose:
				return State::Pose;
			case B::Work:
				return State::Work;
			case B::Bagged:
				return State::WaitInBag;
			case B::Masturbate:
				return State::Masturbate;
			case B::Sweep:
				return State::CleanHouse;
			case B::Jail:
				return State::JailStand;
			case B::Guard:
				return State::Guard;
			case B::Travel:
				return State::Travel;
			case B::OnDuty:
				return State::OnDuty;
			case B::FollowOther:
				return State::FollowTarget;
			case B::RunAway:
				return State::RunningAway;
			case B::Furniture:
				return State::RestrainedInFurniture;
			case B::Training:
				return State::Punishing;
			default:
				return State::None;
			}
		}

		bool EnterHook(RE::Actor* a_actor, B a_behaviour)
		{
			State state = g_pending != State::None && Coarse(g_pending) == a_behaviour ? g_pending : DefaultFor(a_behaviour);
			if (state == State::None) {
				return false;  // Caged and the rest: Captivity's do_nothing
			}
			auto& s = Ensure(a_actor);
			s.state = state;
			StartState(a_actor, s, state);
			return true;
		}

		bool HeldHook(RE::Actor* a_actor, B a_behaviour)
		{
			if (a_behaviour == B::Pose || a_behaviour == B::Masturbate || a_behaviour == B::Furniture || a_behaviour == B::Bagged) {
				return true;
			}
			const auto* s = Find(a_actor);
			const State st = g_pending != State::None ? g_pending : (s ? s->state : State::None);
			return (a_behaviour == B::Jail && st == State::JailRestrained) || (a_behaviour == B::OnDuty && st == State::OnDutyRestrained);
		}

		// ---------------------------------------------------------------------------------------------- co-save
		void WriteString(SKSE::SerializationInterface* a_serde, const std::string& a_text)
		{
			const auto n = static_cast<std::uint32_t>(a_text.size());
			a_serde->WriteRecordData(n);
			if (n) {
				a_serde->WriteRecordData(a_text.data(), n);
			}
		}

		bool ReadString(SKSE::SerializationInterface* a_serde, std::string& a_text)
		{
			std::uint32_t n = 0;
			if (!a_serde->ReadRecordData(n) || n > 4096) {
				return false;
			}
			a_text.resize(n);
			return n == 0 || a_serde->ReadRecordData(a_text.data(), n) == n;
		}

		struct Writer
		{
			SKSE::SerializationInterface* serde;
			void operator()(std::string& a_v) const { WriteString(serde, a_v); }
			template <class T>
			void operator()(T& a_v) const
			{
				serde->WriteRecordData(a_v);
			}
		};

		struct Reader
		{
			SKSE::SerializationInterface* serde;
			bool*                         ok;
			void operator()(std::string& a_v) const { *ok = *ok && ReadString(serde, a_v); }
			template <class T>
			void operator()(T& a_v) const
			{
				*ok = *ok && serde->ReadRecordData(a_v);
			}
		};

		// every saved field of a Slave, one order for save and load ('ACTR' v1)
		template <class F>
		void Fields(Slave& s, F&& f)
		{
			auto state = static_cast<std::uint8_t>(s.state);
			f(state);
			s.state = static_cast<State>(state < static_cast<std::uint8_t>(State::kCount) ? state : 0);
			f(s.poseId), f(s.nextPoseId), f(s.prevPoseId), f(s.quietPose), f(s.strugglePose), f(s.prevQuietPose);
			f(s.poseMarker), f(s.furniture), f(s.timerForPose), f(s.poseRegistered);
			f(s.workplace), f(s.workOre), f(s.oldWorkplace), f(s.oldJail), f(s.timerForWork), f(s.holdWeaponsSaved);
			f(s.camp), f(s.campName), f(s.onDutyString);
			f(s.trainer), f(s.target), f(s.trainee), f(s.whipped), f(s.isTrainer);
			f(s.branded), f(s.marked), f(s.myRival), f(s.meRival), f(s.bag);
			for (std::size_t i = 0; i < s.friends.size(); ++i) {
				f(s.friends[i]), f(s.friendX[i]), f(s.friendT[i]);
			}
		}

		RE::FormID Resolve(SKSE::SerializationInterface* a_serde, RE::FormID a_id)
		{
			RE::FormID out = 0;
			return a_id && a_serde->ResolveFormID(a_id, out) ? out : 0;
		}

		void TickOne(RE::Actor* a_actor, Slave& a_slave)
		{
			// the latent Wait()s of DoM: what comes after them, in order, when its time is due
			const double now = Now();
			for (std::size_t i = 0; i < a_slave.later.size();) {
				if (a_slave.later[i].first <= now) {
					auto then = std::move(a_slave.later[i].second);
					a_slave.later.erase(a_slave.later.begin() + static_cast<std::ptrdiff_t>(i));
					then(a_actor);
					if (!Find(a_actor)) {
						return;  // released by what ran
					}
				} else {
					++i;
				}
			}
			if (!a_actor->Is3DLoaded()) {
				a_slave.loaded3D = false;
				return;
			}
			if (!a_slave.loaded3D) {
				// 3D just came back (game load, cell load): the engine kept neither the furniture seat nor the pose
				a_slave.loaded3D = true;
				LoadState(a_actor, a_slave);
			}
			// A 1668 OnUpdate, every DOM01.actorUpdateTimer seconds (default 3)
			if (now >= a_slave.nextUpdate) {
				a_slave.nextUpdate = now + std::max(0.5, static_cast<double>(Setting("ActorUpdateTimer")));
				auto* m = MindOf(a_actor);
				if (m && !m->is_player_actor()) {
					// DoM bug, fixed: DoM ran the dialogue timers, regeneration, weather and spontaneous topics only when
					// `!mind.is_player_slave` (A 1694) - a captive of the player never spoke and her timers never ran
					// down; the guard meant the player actor
					if (a_slave.dialogueBlocked > 0) {
						--a_slave.dialogueBlocked;
					}
					if (a_slave.weatherBlocked > 0) {
						--a_slave.weatherBlocked;
					}
					// A 3884 HandleRegenOnUpdate
					const int ticks = static_cast<int>(Setting("ActorRegenTicks"));
					if (ticks > 0 && ++a_slave.regenTicks >= ticks) {
						a_slave.regenTicks = 0;
						m->RegenHealth(Setting("ActorRegenAmount"));
					}
					CommentTick(a_actor, a_slave);
				}
				MovingTick(a_actor, a_slave);
				UpdateState(a_actor, a_slave);
				if (!Find(a_actor)) {
					return;
				}
			}
			// A 1715 OnUpdateGameTime: RandomFloat(0.04, 0.1) + MOD_Modesty * 0.01 game hours
			const float days = GameDays();
			if (days >= a_slave.nextGameUpdate) {
				auto* m = MindOf(a_actor);
				const float hours = Mind::RandomFloat(0.04f, 0.1f) + (m ? m->MOD_Modesty() * 0.01f : 0.0f);
				a_slave.nextGameUpdate = days + hours / 24.0f;
				UpdateStateGameTime(a_actor, a_slave);
				if (!Find(a_actor)) {
					return;
				}
				// A 685 / 10934: CheckFriendship after the assignment and then about every game hour (DOM_Core.ReCheck*Friendships)
				if (days >= a_slave.nextFriendCheck) {
					a_slave.nextFriendCheck = days + 1.0f / 24.0f;
					FriendshipTick(a_actor, a_slave);
				}
			}
		}

		// --- the alias events of DOM_Actor (A 451-3770) ---------------------------------------------------------------
		void DefineEvents()
		{
			using C = Shim::Call;
			const auto A = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Actor", a_fn, std::move(a_handler)); };
			const auto self = [](C& c) -> RE::Actor* {
				auto* actor = c.SelfActor();
				return IsCaptive(actor) ? actor : nullptr;
			};
			// A 462 OnLoad: the state's OnBehaviourLoad, the game-time loop in 0.05 game hours
			A("OnLoad", [self](C& c) {
				if (auto* a = self(c)) {
					auto& s = Ensure(a);
					LoadState(a, s);
					s.nextGameUpdate = GameDays() + 0.05f / 24.0f;
				}
			});
			// A 1977 OnCellLoad: the equip pass (DOM_Equip.cellEquipToggle), then OnBehaviourCellLoad
			A("OnCellLoad", [self](C& c) {
				if (auto* a = self(c)) {
					if (Toggle("CellEquipToggle")) {
						Clothes::EquipNow(a, false, "cell load");
					}
					LoadState(a, Ensure(a));
				}
			});
			// A 1988 OnLocationChange: the equip pass (locationEquipToggle), OnBehaviourLocationChange. The shame arousal
			// of a naked slave entering a city is the sex layer's (not here).
			A("OnLocationChange", [self](C& c) {
				if (auto* a = self(c)) {
					if (Toggle("LocationEquipToggle")) {
						Clothes::EquipNow(a, false, "location change");
					}
					LoadState(a, Ensure(a));
				}
			});
			// A 1878 OnActivate + 12099 HandleDialogueOnActivate: a fighting slave the player activates stops fighting
			// and talks
			A("OnActivate", [self](C& c) {
				auto* a = self(c);
				auto* by = c.Arg<RE::TESObjectREFR*>(0);
				if (!a || !by || !by->IsPlayerRef()) {
					return;
				}
				Pap(a, "SetAlpha", 1.0f, false);
				if (a->IsInCombat()) {
					a->StopAlarmOnActor();
					a->StopCombat();
					RE::TESObjectREFR* player = RE::PlayerCharacter::GetSingleton();
					Pap(a, "Activate", std::move(player), true);
				}
			});
			// A 3742 OnSit: a ZaZ device furniture = restrained in it; a favour furniture = posing in it
			A("OnSit", [self](C& c) {
				auto* a = self(c);
				auto* furniture = c.Arg<RE::TESObjectREFR*>(0);
				if (!a || !furniture) {
					return;  // DoM bug, fixed: DoM logged akFurniture's name before the None check (A 3744)
				}
				auto& s = Ensure(a);
				s.sitting = true;
				s.nextFurniture = furniture->GetFormID();
				if (Devices::HasFurnitureKeyword(furniture->GetBaseObject())) {
					if (s.state != State::RestrainedInFurniture) {
						Enter(a, State::RestrainedInFurniture, "sat in a device");  // A 6930
					} else {
						a->EvaluatePackage();
					}
					if (a->IsDoingFavor()) {
						Pap(a, "SetDoingFavor", false);
					}
				} else if (a->IsDoingFavor()) {
					if (s.state != State::PoseInFurniture) {
						Enter(a, State::PoseInFurniture, "sat down for a favour");  // A 6943
					} else {
						a->EvaluatePackage();
					}
					Pap(a, "SetDoingFavor", false);
				}
			});
			A("OnGetUp", [self](C& c) {  // A 3761
				if (auto* a = self(c)) {
					auto& s = Ensure(a);
					s.sitting = false;
					auto* furniture = c.Arg<RE::TESObjectREFR*>(0);
					s.nextFurniture = furniture ? furniture->GetFormID() : 0;
				}
			});
			A("OnVampireFeed", [self](C& c) {  // A 1909
				auto* a = self(c);
				auto* m = MindOf(a);
				if (m && c.Arg<RE::Actor*>(0)) {
					m->TrainForVampireFeed(c.Arg<RE::Actor*>(0));
				}
			});
			A("OnVampirismStateChanged", [self](C& c) {  // A 1901
				if (auto* a = self(c)) {
					Notify(a, ActorName(a) + (c.Arg<bool>(0) ? " is now a vampire" : " was cured from vampirism"));
				}
			});
			// A 2009 / 2012 OnAnimationEvent / OnGainLOS: the tied and furniture states (registered while they run)
			A("OnAnimationEvent", [self](C& c) {
				if (auto* a = self(c)) {
					LoadState(a, Ensure(a));
				}
			});
			A("OnGainLOS", [self](C& c) {
				auto* a = self(c);
				auto* viewer = c.Arg<RE::Actor*>(0);
				auto* m = MindOf(a);
				auto* s = Find(a);
				if (!a || !m || !s || viewer == a) {
					return;
				}
				// A 19919 (tied, chained, restrained, furniture, jail restrained): she shivers when her owner comes in sight
				if (Mind::RandomFloat() * 100.0f < m->fear_training() && Mind::RandomFloat() < m->MOD_Fearfulness()) {
					m->SendNotificationMaster(m->name + " shivers as ", " is in sight");
					m->TrainFear(0.5f);
					s->struggling = false;
					AnimPose(a, *s);
				}
			});
			// handled natively elsewhere, on purpose:
			//  - OnUpdate / OnUpdateGameTime: the main ticker runs both loops (Tick); nothing registers the Papyrus updates
			//  - OnBootstrap / AfterAssign / BeforeClear: Captivity's capture and release do the assignment natively
			//  - OnEnterBleedout (A 17909) only set bleedout_active, read by the Anim_BleedOut* idles below
			//  - OnGrab (A 1888) only logged; OnActorAction (A 3768) only unregistered itself (nothing registers it)
			//  - DOMWhistle (A 2063): its registration is never made (RegisterForWhistleEvents is native and empty); DoM
			//    bug as well: it compared "DOMWhistle_wait" with the registered "DOM<id>_Whistle_wait" and never matched
			//  - OnLeashed / OnUnLeashed / OnLeashEffect / OnLeashPointChanged: DoM's legacy leash point (has_leash /
			//    leash_point) is set by nothing in 8.5.6f (contract 2.5); the LeashFramework leash is DOM_Keys'
			for (const char* name : { "OnUpdate", "OnUpdateGameTime", "OnBootstrap", "AfterAssign", "BeforeClear", "OnEnterBleedout", "OnGrab", "OnActorAction",
					 "DOMWhistle", "OnLeashed", "OnUnLeashed", "OnLeashEffect", "OnLeashPointChanged" }) {
				Shim::Quiet("DOM_Actor", name);
			}
		}
	}

	// =================================================================================================== shared pieces
	const char* Name(State a_state)
	{
		const auto i = static_cast<std::size_t>(a_state);
		return i < std::size(kNames) ? kNames[i] : "";
	}

	Registry::Behaviour Coarse(State a_state)
	{
		switch (a_state) {
		case State::WaitInBag:
			return B::Bagged;
		case State::OnDuty:
		case State::OnDutyClean:
		case State::OnDutyWork:
		case State::OnDutyRestrained:
		case State::OnDutyOverseer:
			return B::OnDuty;
		case State::FollowTrainer:
		case State::FollowTarget:
			return B::FollowOther;
		case State::RunningAway:
			return B::RunAway;
		case State::Pose:
		case State::PoseInFurniture:
			return B::Pose;
		case State::Masturbate:
			return B::Masturbate;
		case State::RestrainedInFurniture:
			return B::Furniture;
		case State::CleanHouse:
			return B::Sweep;
		case State::Work:
			return B::Work;
		case State::Guard:
			return B::Guard;
		case State::Travel:
			return B::Travel;
		case State::JailStand:
		case State::JailSandbox:
		case State::JailRestrained:
		case State::JailTravel:
			return B::Jail;
		case State::Punishing:
		case State::FetchTrainee:
		case State::PunishTrainee:
		case State::SexTraining:
		case State::FetchSexTrainee:
		case State::TrainTrainee:
		case State::OrgyTraining:
		case State::FetchOrgyTrainees:
		case State::OrgyTrainees:
			return B::Training;
		default:
			return B::None;
		}
	}

	bool HeldState(State a_state)
	{
		return a_state == State::WaitInBag || a_state == State::OnDutyRestrained || a_state == State::RestrainedInFurniture ||
		       a_state == State::PoseInFurniture || a_state == State::JailRestrained;
	}

	Slave* Find(RE::FormID a_id)
	{
		const auto it = g_slaves.find(a_id);
		return it == g_slaves.end() ? nullptr : &it->second;
	}
	Slave* Find(RE::Actor* a_actor) { return a_actor ? Find(a_actor->GetFormID()) : nullptr; }
	Slave& Ensure(RE::Actor* a_actor) { return g_slaves[a_actor->GetFormID()]; }
	State  StateOf(RE::Actor* a_actor)
	{
		const auto* s = Find(a_actor);
		return s ? s->state : State::None;
	}
	Mind::Mind* MindOf(RE::Actor* a_actor) { return a_actor ? Mind::Find(a_actor) : nullptr; }
	RE::Actor*  ActorOf(RE::FormID a_id) { return a_id ? RE::TESForm::LookupByID<RE::Actor>(a_id) : nullptr; }
	double      Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
	float       GameDays()
	{
		auto* calendar = RE::Calendar::GetSingleton();
		return calendar ? calendar->GetCurrentGameTime() : 0.0f;
	}
	void Later(RE::Actor* a_actor, float a_seconds, std::function<void(RE::Actor*)> a_then)
	{
		if (a_actor && IsCaptive(a_actor)) {
			Ensure(a_actor).later.emplace_back(Now() + a_seconds, std::move(a_then));
		}
	}

	bool IsCaptive(RE::Actor* a_actor) { return Registry::IsCaptive(a_actor) && !Forms::IsDeadState(a_actor); }
	bool InState(RE::Actor* a_actor, State a_state) { return StateOf(a_actor) == a_state; }

	bool Enter(RE::Actor* a_actor, State a_state, const char* a_why)
	{
		if (!IsCaptive(a_actor) || a_state == State::None) {
			return false;
		}
		auto& s = Ensure(a_actor);
		if (s.state == a_state && !CanReset(a_state)) {
			return false;
		}
		g_pending = a_state;
		Captivity::SetBehaviour(a_actor, Coarse(a_state), a_why);
		g_pending = State::None;
		auto* now = Find(a_actor);
		return now && now->state == a_state;
	}

	void Anim(RE::Actor* a_actor, std::string_view a_event)
	{
		if (a_actor && !a_event.empty() && Animations::Allowed(a_actor, a_event) && Captivity::AnimationAllowed(a_actor, a_event)) {
			a_actor->NotifyAnimationGraph(RE::BSFixedString(a_event));
		}
	}

	void Calm(RE::Actor* a_actor)  // U 216 CalmActorFast
	{
		if (a_actor) {
			a_actor->StopAlarmOnActor();
			if (a_actor->IsInCombat()) {
				a_actor->StopCombat();
			}
			// U 225 SheatheWeapon: a subdued runaway kept her weapon drawn (16.12)
			if (const auto* state = a_actor->AsActorState(); state && state->IsWeaponDrawn()) {
				a_actor->DrawWeaponMagicHands(false);
			}
		}
	}

	void SetRestrainedState(RE::Actor* a_actor, bool a_restrained)
	{
		if (!a_actor) {
			return;
		}
		const auto* state = a_actor->AsActorState();
		const auto  life = state ? state->GetLifeState() : RE::ACTOR_LIFE_STATE::kDead;
		if (a_restrained) {
			if (life == RE::ACTOR_LIFE_STATE::kAlive) {
				a_actor->SetLifeState(RE::ACTOR_LIFE_STATE::kRestrained);
			}
			a_actor->GetActorRuntimeData().boolFlags.set(RE::Actor::BOOL_FLAGS::kMovementBlocked);
		} else {
			if (life == RE::ACTOR_LIFE_STATE::kRestrained) {
				a_actor->SetLifeState(RE::ACTOR_LIFE_STATE::kAlive);
			}
			a_actor->GetActorRuntimeData().boolFlags.reset(RE::Actor::BOOL_FLAGS::kMovementBlocked);
		}
	}

	void Notify(RE::Actor* a_actor, const std::string& a_text)
	{
		if (auto* m = MindOf(a_actor)) {
			m->SendNotification(a_text);  // the mind's message levels (DOM_Actor.SendNotification A 22135)
		} else {
			CoD::Notify(a_text);
		}
	}

	void Event(RE::Actor* a_actor, std::string_view a_sig, std::string_view a_event, std::vector<std::string> a_strings)
	{
		std::vector<Api::Arg> args;
		for (auto& text : a_strings) {
			args.push_back(Api::Arg::Of(std::move(text)));
		}
		Api::ActorEvent(a_actor, a_sig, a_event, std::move(args));
	}

	RE::TESObjectREFR* PlaceMarker(RE::TESObjectREFR* a_at)
	{
		auto* base = Forms::PropAs<RE::TESBoundObject>("DOM_Core", "XMarkerForm");
		if (!base) {
			base = RE::TESForm::LookupByID<RE::TESBoundObject>(0x3B);  // DOM_Core ~1382: Skyrim.esm XMarker
		}
		if (!a_at || !base) {
			return nullptr;
		}
		auto marker = a_at->PlaceObjectAtMe(base, false);
		return marker ? marker.get() : nullptr;
	}

	void DeleteRef(RE::FormID& a_ref)
	{
		if (auto* ref = a_ref ? RE::TESForm::LookupByID<RE::TESObjectREFR>(a_ref) : nullptr) {
			ref->Disable();
			ref->SetDelete(true);
		}
		a_ref = 0;
	}

	RE::Actor* Owner(RE::Actor*) { return RE::PlayerCharacter::GetSingleton(); }  // the player owns every captive here

	RE::Actor* CurrentTrainer(RE::Actor* a_actor)  // A 11044
	{
		const auto* s = Find(a_actor);
		if (auto* trainer = s ? ActorOf(s->trainer) : nullptr; trainer && IsCaptive(trainer)) {
			return trainer;
		}
		return Owner(a_actor);
	}

	bool Together(RE::TESObjectREFR* a_a, RE::TESObjectREFR* a_b, float a_distance)  // U 11
	{
		if (!a_a || !a_b) {
			return false;
		}
		auto* cellA = a_a->GetParentCell();
		auto* cellB = a_b->GetParentCell();
		const bool interior = cellA && cellA->IsInteriorCell();
		if (interior ? cellA != cellB : a_a->GetWorldspace() != a_b->GetWorldspace()) {
			return false;
		}
		return a_a->GetPosition().GetDistance(a_b->GetPosition()) < a_distance;
	}

	std::string ActorName(RE::Actor* a_actor)
	{
		if (auto* m = MindOf(a_actor)) {
			return m->getName();
		}
		return a_actor ? a_actor->GetDisplayFullName() : "";
	}

	void ForceTarget(RE::Actor* a_actor, RE::TESObjectREFR* a_ref)
	{
		const auto* person = Registry::Find(a_actor);
		auto*       quest = person ? RE::TESForm::LookupByID<RE::TESQuest>(person->aliasQuest) : nullptr;
		if (!quest || person->targetAliasID < 0) {
			return;
		}
		// ReferenceAlias.Clear has no C++ entry: an emptied target is the slave herself (the Travel / Follow branches
		// of the alias package then have nowhere to go, as with an empty alias)
		quest->ForceRefIntoAlias(static_cast<std::uint32_t>(person->targetAliasID), a_ref ? a_ref : a_actor);
	}

	float Setting(std::string_view a_key) { return static_cast<float>(Settings::Num(a_key)); }
	bool  Toggle(std::string_view a_key) { return Settings::Bool(a_key); }

	// ======================================================================================================= public
	std::string StateName(RE::Actor* a_actor)
	{
		const auto st = StateOf(a_actor);
		return st == State::None ? std::string{} : std::string(Name(st));
	}

	bool SceneBusy(RE::Actor* a_actor)
	{
		return a_actor && (Registry::In(a_actor, "DOMAnimatingFaction") || Sex::IsAnimating(a_actor) || Animator::Busy(a_actor));
	}

	bool CanAnimate(RE::Actor* a_actor)
	{
		return a_actor && a_actor->Is3DLoaded() && !a_actor->IsOnMount() && !SceneBusy(a_actor);
	}

	// A 170-205 canMove getter: not held, not in any scene (canAnimateLocal / canAnimateSexlab - the SexLab half was
	// lost in the port, 16.12), not sleeping at any stage (GetSleepState != 0), not mounted, not passed out
	bool CanMove(RE::Actor* a_actor)
	{
		if (!a_actor) {
			return false;
		}
		const auto* person = Registry::Find(a_actor);
		if (person) {
			using Bh = Registry::Behaviour;
			const auto b = person->behaviour;
			if (b == Bh::Tied || b == Bh::Chained || b == Bh::Restrained || b == Bh::Fleeing || b == Bh::Caged || b == Bh::Bagged) {
				return false;
			}
		}
		if (HeldState(StateOf(a_actor)) || SceneBusy(a_actor) || a_actor->IsOnMount()) {
			return false;
		}
		if (auto* m = MindOf(a_actor); m && m->IsPassedOut()) {
			return false;
		}
		const auto* state = a_actor->AsActorState();
		return !(state && state->GetSitSleepState() >= RE::SIT_SLEEP_STATE::kWantToSleep);
	}

	bool IsOnDuty(RE::Actor* a_actor) { return IsDuty(StateOf(a_actor)); }
	bool IsPosing(RE::Actor* a_actor)
	{
		const auto st = StateOf(a_actor);
		return st == State::Pose || st == State::PoseInFurniture;
	}
	bool IsRunningAway(RE::Actor* a_actor) { return InState(a_actor, State::RunningAway); }
	bool IsStruggling(RE::Actor* a_actor)
	{
		const auto* s = Find(a_actor);
		return s && s->struggling;
	}
	bool IsTrainer(RE::Actor* a_actor)
	{
		const auto* s = Find(a_actor);
		return s && s->isTrainer;
	}
	RE::Actor* Trainer(RE::Actor* a_actor)
	{
		const auto* s = Find(a_actor);
		return s ? ActorOf(s->trainer) : nullptr;
	}
	RE::Actor* MyRival(RE::Actor* a_actor)
	{
		const auto* s = Find(a_actor);
		return s ? ActorOf(s->myRival) : nullptr;
	}

	void UnregisterPose(RE::Actor* a_actor)  // A 7175
	{
		if (auto* s = Find(a_actor)) {
			s->timerForPose = GameDays();
			s->poseRegistered = false;
		}
	}

	void Forget(RE::Actor* a_actor)
	{
		if (auto* s = Find(a_actor)) {
			DeleteRef(s->poseMarker);
			DeleteRef(s->camp);
			ClearFriends(a_actor, *s);
			g_slaves.erase(a_actor->GetFormID());
		}
	}

	void Define()
	{
		Captivity::SetExtension({ &Veto, &Leave, &EnterHook, &HeldHook, &CombatStatus });
		DefineEvents();
		DefineBehaviours();
		DefineEscapes();
		DefineComments();
		DefineExtras();
		DefineMisc();
		DefineTraining();
	}

	void Install()
	{
		int missing = 0;
		for (const char* name : { "DOMActionPosing", "DOMActionMasturbating", "DOMActionSweeping", "DOMActionWorking", "DOMWorkMode", "DOMActionJailed",
				 "DOMJailMode", "DOMActionGuard", "DOMActionTravel", "DOMActionOnDuty", "DOMActionInContainer", "DOMActionPunishing", "DOMFailedToPose",
				 "DOMPlayerEnemyFaction", "DOMSlaveHasTrainer", "DOMSlaverHasCamp" }) {
			if (!Forms::Find(name)) {
				++missing;
			}
		}
		logger::info("actor alias: {} DoM states native (pose, masturbate, furniture, sweep, work, guard, travel, jail, on duty, follow trainer / target, "
					 "running away, trainer), {} required form(s) missing",
			static_cast<int>(State::kCount) - 1, missing);
	}

	void OnGame()
	{
		for (auto& [id, s] : g_slaves) {
			s.later.clear();
			s.nextUpdate = 0.0;
			s.nextGameUpdate = 0.0f;
			s.nextFriendCheck = 0.0f;
			s.loaded3D = false;
		}
	}

	void Tick()
	{
		static double lastSecond = 0.0;
		if (const double now = Now(); now - lastSecond >= 1.0) {
			lastSecond = now;
			DialogueTick();
		}
		for (const auto id : Registry::Captives()) {
			auto* actor = ActorOf(id);
			if (!actor || Forms::IsDeadState(actor)) {
				continue;
			}
			auto& s = g_slaves[id];
			TickOne(actor, s);
		}
		// captives that were released or died: their alias state goes (A 1198 BeforeClear: ClearFriends, markers)
		for (auto it = g_slaves.begin(); it != g_slaves.end();) {
			auto* actor = ActorOf(it->first);
			if (!actor || !Registry::IsCaptive(actor) || Forms::IsDeadState(actor)) {
				DeleteRef(it->second.poseMarker);
				DeleteRef(it->second.camp);
				if (actor) {
					ClearFriends(actor, it->second);
				}
				it = g_slaves.erase(it);
			} else {
				++it;
			}
		}
	}

	void Save(SKSE::SerializationInterface* a_serde)
	{
		if (!a_serde->OpenRecord('ACTR', kVersion)) {
			logger::error("actor alias: the co-save record could not be opened");
			return;
		}
		const auto n = static_cast<std::uint32_t>(g_slaves.size());
		a_serde->WriteRecordData(n);
		for (auto& [id, s] : g_slaves) {
			a_serde->WriteRecordData(id);
			Fields(s, Writer{ a_serde });
			const auto count = static_cast<std::uint32_t>(s.trainees.size());
			a_serde->WriteRecordData(count);
			for (auto t : s.trainees) {
				a_serde->WriteRecordData(t);
			}
		}
	}

	void Load(SKSE::SerializationInterface* a_serde, std::uint32_t a_version, std::uint32_t)
	{
		g_slaves.clear();
		if (a_version != kVersion) {
			logger::warn("actor alias: co-save record version {} skipped (this build reads {})", a_version, kVersion);
			return;
		}
		std::uint32_t n = 0;
		if (!a_serde->ReadRecordData(n) || n > 4096) {
			return;
		}
		for (std::uint32_t i = 0; i < n; ++i) {
			RE::FormID id = 0;
			Slave      s;
			bool       ok = a_serde->ReadRecordData(id) == sizeof(id);
			Fields(s, Reader{ a_serde, &ok });
			std::uint32_t count = 0;
			ok = ok && a_serde->ReadRecordData(count) && count <= 128;
			for (std::uint32_t k = 0; ok && k < count; ++k) {
				RE::FormID t = 0;
				ok = a_serde->ReadRecordData(t) == sizeof(t);
				if (const auto r = Resolve(a_serde, t)) {
					s.trainees.push_back(r);
				}
			}
			if (!ok) {
				logger::error("actor alias: co-save record cut short at entry {} of {} - the rest is dropped", i, n);
				return;
			}
			for (RE::FormID* ref : { &s.poseMarker, &s.furniture, &s.workplace, &s.workOre, &s.oldWorkplace, &s.oldJail, &s.camp, &s.trainer, &s.target,
					 &s.trainee, &s.whipped, &s.myRival, &s.meRival, &s.bag }) {
				*ref = Resolve(a_serde, *ref);
			}
			for (auto& f : s.friends) {
				f = Resolve(a_serde, f);
			}
			if (const auto r = Resolve(a_serde, id)) {
				g_slaves[r] = std::move(s);
			}
		}
		logger::info("actor alias: {} captive state(s) loaded", g_slaves.size());
	}

	void Revert() { g_slaves.clear(); }
}
