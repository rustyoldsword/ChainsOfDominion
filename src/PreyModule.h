#pragma once

// The predator's eye (legacy\Prey: a HUD mark that shows how an abduction of the person under the crosshair would
// go, inner-voice lines, and the witness check the capture asks), wired into this plugin.
namespace CoD::PreyModule
{
	void Define();   // plugin load, before the Papyrus registration: settings
	void Install();  // kDataLoaded, after the forms are loaded: HUD element, witness check, outcome listener
	void Tick();     // main thread, every 100 ms
	void OnGame();   // new game / load
}
