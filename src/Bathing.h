#pragma once

// Diary of Mine 8.5.6f bathing done natively: DOM_Bathing (Bathing in Skyrim / Keep It Clean / Dirt and Blood /
// WetFunction / Wet and Cold interfaces, water places), DOM_Interactor.Interact_Bathing with CheckBathingEnd /
// CheckBathingDry (a captive or an NPC washes herself: in a waterfall, under an inn shower, in water), the DOM_Actor
// and DOM_Keys entry points (Interact_Bathing, DOMDoNPCShower, DOMDoEntertain "shower"). The mind's part (StartBathing
// and the undress / redress) is MindSex.cpp. Other mods are reached by their forms, their spells and Papyrus calls by
// name (StorageUtil, BiS mod event), only when their plugin is loaded. The bath is a timed sequence on the main
// ticker (no task re-queues itself). Main thread only.
namespace CoD::Bathing
{
	void Define();   // plugin load: shim handlers
	void Install();  // kDataLoaded: the bathing mods' forms, one log line
	void OnGame();   // new game / load: running baths are dropped

	// DOM_Interactor.Interact_Bathing (2394): a_target washes herself; a_abuser gave the order (the player)
	void InteractBathing(RE::Actor* a_target, RE::Actor* a_abuser);
	// DOM_Interactor.Interact_ShowerHose (2573): a_target is hosed where she stands (a water spell hit, the hose); a
	// refusal still wets her and takes some dirt off
	void InteractHose(RE::Actor* a_target, RE::Actor* a_abuser);
	// DOM_Interactor.Interact_BathClient (2723, a_gives true: a_target washes a_abuser) / Interact_BathActor (2889, false:
	// a_abuser washes a_target). One of the two must be a captive. A timed sequence with the DOMBathWater / DOMBathTub scene.
	void InteractBathWith(RE::Actor* a_target, RE::Actor* a_abuser, bool a_gives);
	[[nodiscard]] bool IsBathing(RE::Actor* a_actor);   // DOM_Bathing.IsBathing (507): DOMActionBathing
	[[nodiscard]] int  DirtLevel(RE::Actor* a_actor);   // DOM_Actor.dirty_level / DOMDirtiness rank (0..100)
	[[nodiscard]] float Wetness(RE::Actor* a_actor);     // DOM_Bathing.GetWetness (WetFunction's 0..10)
	void                SetWet(RE::Actor* a_actor, float a_value);  // DOM_Bathing.SetWetness
}
