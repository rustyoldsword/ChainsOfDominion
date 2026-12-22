#pragma once

// The one scene gate for CoD's own reactions: an idle, an animation event, PlayIdle / PlayIdleWithTarget, a pose or
// IdleForceDefaultState is never sent to an actor that a SexLab or OStim scene is animating (Sex::IsAnimating: SexLab's
// animating faction or OStim's factions). Diary of Mine's DOM_Actor.canIdle refused the same (canIdleSexlab,
// DOMAnimatingFaction); without it a mind reaction - a "refrains a call for help" idle, a cover / shamed pose, a pose
// reset - replaced the scene's animation and stood the captive up while the scene went on (16.12, Skulvar).
//
// Restraints (18.12): an idle or pose that needs the hands - a cover, cower, shamed or shocked pose, a crying or
// nervous idle, a display / dance / drink / strip pose - is never sent to an actor whose arms a device or cuffs hold
// (Devices::ArmsBound); the hands are hidden in the device and the pose showed stumps. Poses made for a bound captive
// (tied up, yoke / armbinder / cuffed aroused, cross, post, pillory ...) stay allowed.
//
// Every reaction goes through Send() / PlayIdle(), which ask Allowed() before they send. CoD's own scene paths (Sex.cpp, the scene steps of MindSex.cpp,
// Animator's running scenes) animate actors in the scenes CoD set up and do not go through here.
namespace CoD::Animations
{
	// false while a SexLab / OStim scene animates the actor; the refusal is logged once per (actor, event) per scene.
	// Outside a scene: false for a hands idle on bound arms (HandsFree), else true (other vetoes, such as
	// Captivity::AnimationAllowed, stay with the caller).
	[[nodiscard]] bool Allowed(RE::Actor* a_actor, std::string_view a_what);

	// the restraint rule alone: false when a_what needs the hands and the actor's arms are bound (logged once per
	// actor and event per game)
	[[nodiscard]] bool HandsFree(RE::Actor* a_actor, std::string_view a_what);

	// the rule itself, for callers that only ask (no log)
	[[nodiscard]] bool InScene(RE::Actor* a_actor);

	// Debug.SendAnimationEvent for every CoD reaction, pose and reset (the one send; no local copies): Allowed, then
	// Captivity::AnimationAllowed (Acheron's defeat, the amputee veto). With the actor's weapon out the event waits until
	// it is put away (Util::AfterSheathe: an animation over a drawn weapon left the actor unable to swing, 18.12) - except
	// IdleForceDefaultState, the reset, which is never held back. The caller keeps DoM's own conditions (canIdle ...).
	void Send(RE::Actor* a_actor, std::string_view a_event);
	// akRef.PlayIdle(idle) under the same vetoes and weapon rule; a_what names the idle for the veto lists
	void PlayIdle(RE::Actor* a_actor, RE::TESIdleForm* a_idle, std::string_view a_what);

	void OnGame();  // new game / load: the refusals logged so far are forgotten
}
