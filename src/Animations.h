#pragma once

// The one scene gate for CoD's own reactions: an idle, an animation event, PlayIdle / PlayIdleWithTarget, a pose or
// IdleForceDefaultState is never sent to an actor that a SexLab or OStim scene is animating (Sex::IsAnimating: SexLab's
// animating faction or OStim's factions). Diary of Mine's DOM_Actor.canIdle refused the same (canIdleSexlab,
// DOMAnimatingFaction); without it a mind reaction - a "refrains a call for help" idle, a cover / shamed pose, a pose
// reset - replaced the scene's animation and stood the captive up while the scene went on (16.12, Skulvar).
//
// Every reaction wrapper asks Allowed() before it sends. CoD's own scene paths (Sex.cpp, the scene steps of MindSex.cpp,
// Animator's running scenes) animate actors in the scenes CoD set up and do not go through here.
namespace CoD::Animations
{
	// false while a SexLab / OStim scene animates the actor; the refusal is logged once per (actor, event) per scene.
	// Outside a scene it is true (other vetoes, such as Captivity::AnimationAllowed, stay with the caller).
	[[nodiscard]] bool Allowed(RE::Actor* a_actor, std::string_view a_what);

	// the rule itself, for callers that only ask (no log)
	[[nodiscard]] bool InScene(RE::Actor* a_actor);

	void OnGame();  // new game / load: the refusals logged so far are forgotten
}
