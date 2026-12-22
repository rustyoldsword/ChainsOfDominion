#pragma once

#include "Registry.h"

// The rest of Diary of Mine 8.5.6f's per-slave alias script DOM_Actor (A <line>), with the parts of DOM_Animator
// (AN <line>), DOM_Interactor (I <line>) and DOM_Dialogue (D <line>) it serves: the behaviour states Captivity does not
// own (pose, masturbate, furniture, sweeping, work, guard, travel, jail, on duty, follow trainer / target, running
// away, the trainer's punishing states), the two update loops of the alias, the alias events, escapes and calls for
// help, the lines the captive starts herself, salute, brand and marks, friendship and rivals, pricing, the order bus.
// Contract: docs-actor-contract.md. Main thread only (shim natives, the main ticker, task-hopped events).
namespace CoD::ActorAlias
{
	void Define();   // plugin load: shim handlers, the Captivity extension
	void Install();  // kDataLoaded: forms, one log line
	void OnGame();   // new game / load
	void Tick();     // main thread, from the main ticker (~10 Hz): DOM_Actor.OnUpdate / OnUpdateGameTime by time

	void Save(SKSE::SerializationInterface* a_serde);  // record 'ACTR' v1
	void Load(SKSE::SerializationInterface* a_serde, std::uint32_t a_version, std::uint32_t a_length);
	void Revert();
	void Forget(RE::Actor* a_actor);  // released / dead: the alias state is dropped

	// --- read by the mind (Mind.cpp actor_alias.* hooks) and the panel ----------------------------------------------
	[[nodiscard]] std::string StateName(RE::Actor* a_actor);  // DOM_Actor.behaviour of an extended state, "" otherwise
	// A 136 canAnimateSexlab + canAnimateLocal: in any SexLab / OStim scene (also one another mod started), in a DoM
	// scene or in a local (dual) animation. Every "not while she animates" guard goes through this one test.
	[[nodiscard]] bool        SceneBusy(RE::Actor* a_actor);
	[[nodiscard]] bool        CanAnimate(RE::Actor* a_actor); // A 149 canAnimate: 3D loaded, not mounted, !SceneBusy
	[[nodiscard]] bool        CanMove(RE::Actor* a_actor);    // A 170-205 canMove (getter)
	// A 246-306 canIdle (getter): the one "may a pose or idle be started on her now" test - get:canIdle, Mind::aa_canIdle
	// and every Anim_* / pose order that DoM guarded with canIdle. The setter stays the DOMIdleNotAllowed flag (A 308).
	[[nodiscard]] bool        CanIdle(RE::Actor* a_actor);
	[[nodiscard]] bool        CanIdleSoft(RE::Actor* a_actor); // A 315 canIdleSoft: only restrained, not cuffs or devices
	// A 4571 is_bounded: restrained or tied, cuffed, an arm device or worn restraints - the one helper for DoM's is_bounded
	[[nodiscard]] bool        IsBounded(RE::Actor* a_actor);
	// A 4554 is_restrained: tied or held in a restraint state (DOMHasRestrains, which the tie-up sets with DOMActionTied,
	// A 18588) - cuffs or an arm device alone do not count. The one helper for DoM's is_restrained.
	[[nodiscard]] bool        IsRestrained(RE::Actor* a_actor);
	// I 424 CheckRunningAway: a runaway the player deals with (drink, bath, hose, sex, dialogue) is caught - no longer
	// an enemy, she follows the player or her trainer again. Returns whether she was running away.
	bool                      CatchRunaway(RE::Actor* a_actor);
	void                      Subdue(RE::Actor* a_actor);  // A 3837 HandleAlarmOnHit: no longer an enemy, rivals calmed
	void                      EnterFollowPlayerOrTrainer(RE::Actor* a_actor);  // A 6991
	[[nodiscard]] bool        CanRunAway(RE::Actor* a_actor); // A 219 canRunAway
	[[nodiscard]] bool        IsRunningAway(RE::Actor* a_actor);
	[[nodiscard]] bool        IsStruggling(RE::Actor* a_actor);
	[[nodiscard]] bool        IsPosing(RE::Actor* a_actor);   // is_behaviour_pose
	[[nodiscard]] bool        IsMasturbating(RE::Actor* a_actor);  // is_behaviour_masturbate (state masturbate, A 19693)
	void                      ChooseYellPain(RE::Actor* a_actor);  // A 12215: the slap moan of a captive (ActorComments.cpp)
	void                      ResumePose(RE::Actor* a_actor);        // A 14472: the pose she held before (ActorBehaviours.cpp)
	void                      ResumeMasturbate(RE::Actor* a_actor);  // A 14480
	void                      WorkOrder(RE::Actor* a_actor, int a_mode);  // 0 EnterSweep (A 6245), 1..6 EnterWork (A 6257)
	[[nodiscard]] bool        IsOnDuty(RE::Actor* a_actor);
	[[nodiscard]] bool        IsWorkingWithTools(RE::Actor* a_actor);  // A 21354 is_working (a pick or a broom in hand)
	[[nodiscard]] bool        IsTraining(RE::Actor* a_actor);          // A 20552 is_training (the trainer's states)
	[[nodiscard]] bool        IsTrainer(RE::Actor* a_actor);
	[[nodiscard]] RE::Actor*  Trainer(RE::Actor* a_actor);    // GetActorTrainer
	// the release of a captive (S 491-505) or a slaver (SM 420-441), dead or alive: off the PAH slave cart (C 3105), out
	// of DOM_Core's actor-to-join (C 10272) and the three sex join slots, then DOM_Actor.BeforeClear's A 1219
	// UnloadAllTrainees (her trainees go back to their owner) and A 1221 SeparateFromTrainer
	void                      ReleaseLinks(RE::Actor* a_actor);
	[[nodiscard]] RE::Actor*  MyRival(RE::Actor* a_actor);

	// --- actions the mind starts on the same alias ------------------------------------------------------------------
	bool TryRunAway(RE::Actor* a_actor, bool a_gang);          // A 9501 / 9542
	void TryCallForHelp(RE::Actor* a_actor, bool a_now);       // A 9620
	void TurnOffCrime(RE::Actor* a_actor);                     // A 9455 TurnOffCrimeFaction
	void Comment(RE::Actor* a_actor, std::string_view a_which, RE::Actor* a_target);  // ChooseComment<which> (A 12345-12532)
	void Answer(RE::Actor* a_actor, std::string_view a_which, RE::Actor* a_target);   // ChooseAnswer<which> (A 12534-12735)
	// DOM_Dialogue.Choose<which>Answer (D 674...): the voiced answer of any actor, captive or not; answers delayAnswer
	int DialogueAnswer(RE::Actor* a_actor, std::string_view a_which, bool a_respectful = false);
	void ResetPose(RE::Actor* a_actor);                        // A 8713 Anim_IdleReset
	void AnimLocal(RE::Actor* a_actor, std::string_view a_event);  // A 7838 Anim_LocalByString: canAnimate, calm, send
	void PleaseStop(RE::Actor* a_actor);                       // A 8926 Anim_PleaseStop
	void UnregisterPose(RE::Actor* a_actor);                   // A 7175

	// --- orders the panel gives (legacy\Actions.cpp) -----------------------------------------------------------------
	void PanelPose(RE::Actor* a_actor, int a_choice);         // DOM_Keys.DOMDoPoseMenu choices 0..6
	void PanelSexyPose(RE::Actor* a_actor, int a_choice);     // DOM_Keys.DOMSexyPoseMenu choices 0..6
	void PanelTask(RE::Actor* a_actor, int a_choice);         // DOM_Keys.ShowDOMTaskMenu: 0 sweep, 1..6 work, 7 jail
	void PanelJail(RE::Actor* a_actor, int a_choice);         // DOM_Keys.ShowJailMenu 0..5
	void PanelAttention(RE::Actor* a_actor, int a_choice);    // display, salute, kneel, attention
	void PanelUpkeep(RE::Actor* a_actor, int a_choice);       // 1 look at me, 2 turn around, 3 come here
	void PanelMasturbate(RE::Actor* a_actor, int a_choice);   // 0 standing, 1 kneeling, 2 laying
	void PanelMark(RE::Actor* a_actor, bool a_brand);         // mark / brand, again to remove
	void PanelGuard(RE::Actor* a_actor);
	void PanelSetCamp(RE::Actor* a_actor);
	void PanelGoToCamp(RE::Actor* a_actor);
}
