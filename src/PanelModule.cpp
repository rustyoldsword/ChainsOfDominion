#include "PanelModule.h"

#include "Settings.h"
#include "legacy/Actions.h"
#include "legacy/LoreGuard.h"
#include "legacy/Panel.h"

namespace CoD::PanelModule
{
	namespace
	{
		// the settings as they are right now (they can be changed in the menu while the game runs)
		DOMFW::Panel::Settings Read()
		{
			DOMFW::Panel::Settings s;
			s.enabled = Settings::Bool("PanelEnabled");
			s.scale = std::clamp(static_cast<float>(Settings::Num("PanelScale")), 0.6f, 2.0f);
			s.hideDialogue = Settings::Bool("PanelHideDialogue");
			const int key = Settings::Int("PanelToggleKey");
			s.toggleKey = key > 0 ? static_cast<std::uint32_t>(key) : 0;  // -1 = not bound
			s.pauseGame = Settings::Bool("PanelPauseGame");
			s.knockoutMenu = Settings::Bool("PanelKnockoutMenu");
			return s;
		}
	}

	void Define()
	{
		const char* page = "Chains of Dominion";
		const char* sec = "Slave panel";
		Settings::Define("PanelEnabled", page, sec, "Enabled", "The panel of orders drawn beside the dialogue with one of your slaves.", "bool", 1);
		Settings::Define("PanelScale", page, sec, "Scale", "Size of the panel and of the knocked-out menu.", "float", 1.0, 0.6, 2.0, 0.05);
		Settings::Define("PanelHideDialogue", page, sec, "Hide the game's dialogue window",
			"While the panel is open the game's own dialogue window and cursor are not drawn. Turning this on takes effect after a restart of the game.", "bool", 1);
		Settings::Define("PanelToggleKey", page, sec, "Fold / unfold key",
			"Folds the panel to one line and gives the game's dialogue back; again to unfold. DirectInput scan code, 62 = F4.", "key", 0x3E);
		Settings::Define("PanelPauseGame", page, sec, "Pause the game",
			"Off: the world goes on while the panel is open, as in the game's own dialogue (the cursor works either way). On: SKSE Menu Framework freezes time while the panel is open, as before. Takes effect the next time the panel opens.",
			"bool", 0);
		Settings::Define("PanelKnockoutMenu", page, sec, "Knocked-out menu",
			"Activating an NPC knocked out by Knockout Extensions opens one menu: enslave, tie up, search, wake up, finish off.", "bool", 1);
	}

	void Install()
	{
		DOMFW::Panel::Install(Read());
		DOMFW::Actions::LogCoverage();
	}

	void Tick()
	{
		DOMFW::Actions::Tick();
		DOMFW::Panel::Configure(Read());
		DOMFW::Panel::Refresh();
		DOMFW::LoreGuard::Tick();
	}

	void OnGame()
	{
		DOMFW::Actions::Reset();
		DOMFW::Panel::Reset();
	}
}
