#pragma once

// The wait distance of a slave that waits and keeps busy (DOMWaitMode 0..5).
//
// Diary of Mine's alias package template (DOM0ActorAliasPackageTemplate) has one Sandbox branch per wait mode, but
// all six take their area from the same package data "current_loc" (near self, radius 300); only their last input
// (256 .. 8192) differs, and an area of 300 units caps it, so every mode looked the same in game (owner, 26.11).
// Each slave runs its own alias package (DOM2ActorAliasPackage001..128) with its own copy of that data, so the area
// is set per slave in memory: the mode's own distance while it waits and keeps busy, DoM's 300 otherwise. No plugin
// record is changed; a new game or a load starts from the plugin's 300 and the next tick puts the area back.
namespace CoD::WaitArea
{
	void Install();  // kDataLoaded: find the template, check that the alias packages carry their own area

	// main thread, about once a second for every loaded captive: the area of its running alias package
	void Update(RE::Actor* a_actor, bool a_sandboxing, int a_waitMode);
}
