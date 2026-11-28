#pragma once

// The slave panel and the knocked-out menu (src\legacy\Panel, Actions, Slave, LoreGuard: taken over from the old
// plugin, namespace DOMFW). This module owns their settings (page "Chains of Dominion", section "Slave panel") and
// is the only place the rest of the plugin calls them from.
namespace CoD::PanelModule
{
	void Define();   // plugin load, before the Papyrus registration: the settings
	void Install();  // kDataLoaded, after the forms and the settings are loaded: windows, input, the dialogue hook
	void Tick();     // main thread, the 100 ms ticker: queued panel actions, the dialogue snapshot, the lore guard
	void OnGame();   // new game / load: nothing of the previous world stays queued or open
}
