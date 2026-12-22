#pragma once

// Shared between the ActorAlias files (ActorState.cpp, ActorBehaviours.cpp, ActorEscapes.cpp, ActorComments.cpp,
// ActorExtras.cpp). Not for other modules: they use ActorAlias.h.
#include "ActorAlias.h"
#include "Animations.h"
#include "MindState.h"
#include "Shim.h"

namespace CoD::ActorAlias
{
	// DOM_Actor's behaviour strings that Captivity does not own (the ones it owns keep None here)
	enum class State : std::uint8_t
	{
		None = 0,
		WaitInBag,
		OnDuty,
		OnDutyClean,
		OnDutyWork,
		OnDutyRestrained,
		OnDutyOverseer,
		FollowTrainer,
		FollowTarget,
		RunningAway,
		Pose,
		Masturbate,
		RestrainedInFurniture,
		PoseInFurniture,
		CleanHouse,
		Work,
		Guard,
		Travel,
		JailStand,
		JailSandbox,
		JailRestrained,
		JailTravel,
		Punishing,
		FetchTrainee,
		PunishTrainee,
		SexTraining,        // the trainer's sex and orgy training (A 20817-21310, ActorTraining.cpp)
		FetchSexTrainee,
		TrainTrainee,
		OrgyTraining,
		FetchOrgyTrainees,
		OrgyTrainees,
		kCount
	};
	const char*         Name(State a_state);       // the DoM behaviour string
	Registry::Behaviour Coarse(State a_state);     // the registry's behaviour for it
	bool                HeldState(State a_state);  // canMove = false in StartBehaviour

	// what DOM_Actor kept in script variables for one captive (A 7140-7160 pose fields, 11980 trainees, 12086 dialogue
	// timers, 10280 friends ...). Persisted fields are saved in 'ACTR' v1; the rest is runtime.
	struct Slave
	{
		State state{ State::None };
		// pose (A 7140): the live pose and the one StartPose copies in
		int         poseId{ 0 }, nextPoseId{ 0 }, prevPoseId{ 0 };
		std::string quietPose, strugglePose, nextQuietPose, nextStrugglePose, prevQuietPose;
		RE::FormID  poseMarker{ 0 }, furniture{ 0 }, nextFurniture{ 0 };
		float       timerForPose{ 0.0f };
		bool        poseRegistered{ false };
		// work (A 21892)
		RE::FormID  workplace{ 0 }, workOre{ 0 }, oldWorkplace{ 0 }, oldJail{ 0 };
		int         timerForWork{ 0 };
		bool        holdWeaponsSaved{ false };
		// camp, duty
		RE::FormID  camp{ 0 };
		std::string campName, onDutyString;
		// trainer / trainees (A 11980)
		RE::FormID              trainer{ 0 }, target{ 0 }, trainee{ 0 }, whipped{ 0 };
		std::vector<RE::FormID> trainees;
		bool                    isTrainer{ false };
		// marks (A 15350)
		bool        branded{ false }, marked{ false };
		// friends and rivals (A 10280)
		std::array<RE::FormID, 16> friends{};
		std::array<float, 16>      friendX{};
		std::array<std::int32_t, 16> friendT{};
		RE::FormID                 myRival{ 0 }, meRival{ 0 };
		RE::FormID                 bag{ 0 };  // the sack she is in (DOM_BurlapSack), a placed reference
		// the second and third trainee of an orgy (A actor_trainee2 / 3): runtime only - after a load the orgy picks again
		RE::FormID trainee2{ 0 }, trainee3{ 0 };

		// runtime only
		bool   struggling{ false }, idling{ false }, attentive{ false }, sitting{ false };
		int    dialogueBlocked{ 0 }, weatherBlocked{ 0 }, lastWeather{ -3 }, ticksSinceHelp{ 0 }, cycle{ 0 }, wait{ 0 }, regenTicks{ 0 };
		float  lastX{ 0.0f }, lastY{ 0.0f };
		double nextUpdate{ 0.0 };      // real seconds (steady clock) of the next OnUpdate
		float  nextGameUpdate{ 0.0f }; // game days of the next OnUpdateGameTime
		float  nextFriendCheck{ 0.0f }; // game days of the next CheckFriendship
		bool   loaded3D{ false };       // her 3D was there at the last tick (the state is re-applied when it comes back)
		// a Home Sweet Home call DoM made inside EnterGuardCamp / EnterDropTraineesAndComeBack (A 6198-6233) whose answer
		// is awaited: its token (0 = none; every behaviour change and new travel order drops it, ActorState.cpp Leave /
		// EnterHook) and when the last step was asked (game days: a paused game does not run the timeout out)
		std::uint32_t hshToken{ 0 };
		float         hshSince{ 0.0f };
		std::vector<std::pair<double, std::function<void(RE::Actor*)>>> later;  // the latent Wait()s of DoM, in order
	};

	Slave*     Find(RE::Actor* a_actor);
	Slave*     Find(RE::FormID a_id);
	Slave&     Ensure(RE::Actor* a_actor);  // DoM actors only (captives and recruited slavers)
	State      StateOf(RE::Actor* a_actor);
	Mind::Mind* MindOf(RE::Actor* a_actor);
	RE::Actor* ActorOf(RE::FormID a_id);
	double     Now();                      // real seconds
	float      GameDays();                 // Utility.GetCurrentGameTime
	void       Later(RE::Actor* a_actor, float a_seconds, std::function<void(RE::Actor*)> a_then);  // Utility.Wait, then

	// --- the behaviour setter (A 18171) for an extended state; false = refused ---------------------------------------
	bool Enter(RE::Actor* a_actor, State a_state, const char* a_why);
	bool InState(RE::Actor* a_actor, State a_state);
	bool IsCaptive(RE::Actor* a_actor);
	// a living DOM_Actor of the player: a captive or a recruited slaver (Registry::kSlaver). DoM's DOM_Actor / DOM_Mind
	// scripts sit on the slave slots and on the slaver slots alike; the behaviour setter, the update loops and the orders
	// the thug dialogue and the keys give a slaver take this test. Slave-only parts keep IsCaptive or the mind's own
	// is_slave / is_player_slave gates, where DoM has them.
	bool IsDomActor(RE::Actor* a_actor);

	// --- helpers DoM's DOM_Util / engine calls ---------------------------------------------------------------------
	void Anim(RE::Actor* a_actor, std::string_view a_event);  // Debug.SendAnimationEvent (Amputee veto respected)
	void Calm(RE::Actor* a_actor);                            // DOM_Util.CalmActorFast
	void SetRestrainedState(RE::Actor* a_actor, bool a_restrained);  // canMove setter (A 206)
	void Notify(RE::Actor* a_actor, const std::string& a_text);      // SendNotification* (Mind's levels when a mind exists)
	void Event(RE::Actor* a_actor, std::string_view a_sig, std::string_view a_event, std::vector<std::string> a_strings = {});
	RE::TESObjectREFR* PlaceMarker(RE::TESObjectREFR* a_at);   // PlaceAtMe(XMarkerForm) enabled
	void               DeleteRef(RE::FormID& a_ref);
	RE::Actor*         Owner(RE::Actor* a_actor);              // mind.actor_owner (the player)
	RE::Actor*         CurrentTrainer(RE::Actor* a_actor);     // A 11044 GetCurrentTrainer
	bool               Together(RE::TESObjectREFR* a_a, RE::TESObjectREFR* a_b, float a_distance);  // DOM_Util.IsTogetherWithFast
	std::string        ActorName(RE::Actor* a_actor);
	void               ForceTarget(RE::Actor* a_actor, RE::TESObjectREFR* a_ref);  // the slot's slave_target alias
	float              Setting(std::string_view a_key);        // Settings::Num
	bool               Toggle(std::string_view a_key);         // Settings::Bool
	template <class... Args>
	void Pap(RE::TESObjectREFR* a_ref, const char* a_function, Args... a_args);

	// --- pieces the files give each other ---------------------------------------------------------------------------
	// ActorBehaviours.cpp
	void DefineBehaviours();
	void StartState(RE::Actor* a_actor, Slave& a_slave, State a_state);
	void EndState(RE::Actor* a_actor, Slave& a_slave, State a_state);
	void UpdateState(RE::Actor* a_actor, Slave& a_slave);          // OnBehaviourUpdate
	void UpdateStateGameTime(RE::Actor* a_actor, Slave& a_slave);  // OnBehaviourUpdateGameTime
	void LoadState(RE::Actor* a_actor, Slave& a_slave);            // OnBehaviourLoad / CellLoad / LocationChange
	void EnterWait(RE::Actor* a_actor);
	void EnterWaitSandbox(RE::Actor* a_actor);
	void EnterFollowPlayer(RE::Actor* a_actor);
	void EnterFollowPlayerOrTrainer(RE::Actor* a_actor);
	bool PoseOrder(RE::Actor* a_actor, RE::Actor* a_abuser, std::string_view a_fn, const std::string& a_pose = {});  // DoDance ... DoPose
	void WorkOrder(RE::Actor* a_actor, int a_mode);  // 0 sweep (EnterSweep), 1..6 EnterWork
	void JailOrder(RE::Actor* a_actor);              // EnterJailByMode
	void Separate(RE::Actor* a_actor);               // SeparateFromTrainer
	void SetPose(Slave& a_slave, const std::string& a_pose, int a_rank);
	void AnimPose(RE::Actor* a_actor, Slave& a_slave);  // A 18429 Anim_Pose
	std::string StrugglePose(const std::string& a_pose);  // AN 2109 GetTieupStrugglePose
	std::string PoseFor(RE::Actor* a_actor, std::string_view a_maleKey, std::string_view a_femaleKey, std::string_view a_maleDefault,
		std::string_view a_femaleDefault);  // AN 1166 GetPoseFromArray by sex
	// ActorEscapes.cpp
	void DefineEscapes();
	void StruggleTick(RE::Actor* a_actor, Slave& a_slave, bool a_canBreakFree);  // the tied states' game-time ladder
	void MovingTick(RE::Actor* a_actor, Slave& a_slave);                         // A 383 UpdateIsMovingOnTick
	void RunningAwayTick(RE::Actor* a_actor, Slave& a_slave);                    // A 19531
	bool IsBreakingWork(RE::Actor* a_actor);                                     // A 13682
	bool IsBreakingWait(RE::Actor* a_actor);                                     // A 13659
	void CombatStatus(RE::Actor* a_actor, Registry::Behaviour a_behaviour);      // A 18441 SetCombatStatus
	// ActorComments.cpp
	void DefineComments();
	void CommentTick(RE::Actor* a_actor, Slave& a_slave);  // A 7236 HandleTopicAndIdleOnUpdate + the weather topic
	void DialogueTick();                                     // D 151 DOM_Dialogue.OnUpdate (once a second)
	// ActorExtras.cpp
	void DefineExtras();
	void DefineMisc();  // ActorMisc.cpp
	void Salute(RE::Actor* a_actor, RE::Actor* a_abuser, const std::string& a_pose, bool a_end);  // A 13838 DoSalute
	void Display(RE::Actor* a_actor, RE::Actor* a_abuser);       // A 13950 DoDisplay
	void Mark(RE::Actor* a_actor, RE::Actor* a_abuser, bool a_brand, bool a_on);
	void FriendshipTick(RE::Actor* a_actor, Slave& a_slave);     // CheckFriendship on assignment (A 10934)
	void ClearFriends(RE::Actor* a_actor, Slave& a_slave);       // A 10600
	float FriendshipOf(RE::Actor* a_actor, RE::Actor* a_other);  // A 10636 GetFriendship (type 0)
	bool  MakeFriends(RE::Actor* a_actor, RE::Actor* a_other);   // A 10719 CreateFriendship
	void  Unfriend(RE::Actor* a_actor, RE::Actor* a_other);      // A 10354 RemoveFriend, both sides
	// ActorBehaviours.cpp, for the leftovers port
	void TrainerOf(RE::Actor* a_trainee, RE::Actor* a_trainer);      // A 11011 SetTrainer
	void Untrain(RE::Actor* a_trainee);                              // A 10994 SeparateFromTrainer
	void SecureTraineesOf(RE::Actor* a_trainer, int a_mode);         // 0 tie up A 11755, 1 furniture A 11787, 2 chain A 11771
	// a trainer: a living captive or a recruited slaver of DOM01 (the thug dialogue's DOM_Actor trainer functions)
	[[nodiscard]] bool CanTrain(RE::Actor* a_actor);
	// DOM_Core._actor_to_join (C 10917) after a load / new game: the actor the save keeps in DOMSlaverLoadSlave
	void RestoreActorToJoin();
	void PoseTraineesOf(RE::Actor* a_trainer, const char* a_order);  // A 11604 / 11695 ("DoDance", "DoSubmissive")
	// a_kind 0 EnterOnDuty, 1 EnterOnDutyWork (a_workMode = DOMWorkMode), 2 EnterOnDutyOverseer (A 18804-18833)
	void OnDutyOrder(RE::Actor* a_actor, int a_kind, const std::string& a_msg, const std::string& a_title, int a_workMode);
	// ActorTraining.cpp: the trainer's sex / orgy training states (A 20817-21310) and the trainee pickers (A 22287-22660)
	void DefineTraining();
	void TrainingStart(RE::Actor* a_actor, Slave& a_slave, State a_state);
	void TrainingEnd(RE::Actor* a_actor, Slave& a_slave, State a_state);
	void TrainingUpdate(RE::Actor* a_actor, Slave& a_slave);
	RE::Actor* NextTraineeForPunishment(RE::Actor* a_trainer);  // A 22287 GetNextTraineeForPunishment
	// ActorRoutes.cpp: the orders of the bus (A 2314 DoOrder) the leftovers port serves; false = not one of them
	bool RestOrder(RE::Actor* a_actor, RE::Actor* a_sender, const std::string& a_order, const std::string& a_type, bool a_flag);
	// DOM_Actor.is_group_order: an Auto property of the slot script the group order menus set before the order (K 8762-
	// 8929, CoreKeys GroupOrderFlag). Read where DoM reads it; cleared at the end of every order, as each OnOrder* event
	// of DoM ends (A 2568-3095 "is_group_order = false"). ActorRoutes.cpp.
	[[nodiscard]] bool IsGroupOrder(RE::Actor* a_actor);
	void               EndGroupOrder(RE::Actor* a_actor);
}

#include "Vm.h"

namespace CoD::ActorAlias
{
	template <class... Args>
	void Pap(RE::TESObjectREFR* a_ref, const char* a_function, Args... a_args)
	{
		if (a_ref) {
			Vm::CallNative(a_ref, a_function, Vm::Callback{}, std::move(a_args)...);
		}
	}
}
