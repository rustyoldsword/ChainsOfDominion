#pragma once

// The slave panel: three iron-bound plates (ledger, command bar, book of orders) drawn with SKSE Menu Framework
// beside the dialogue whenever the player talks to one of their captives, a folded HUD line, and the knocked-out
// menu. Every icon is Data\Interface\ChainsOfDominion\icons\<id>.png when present (white art, tinted per state),
// otherwise a FontAwesome glyph.
// The render and input callbacks only read the snapshot taken by Refresh and queue requests (Actions::Request);
// everything that touches the game runs on the main thread.
namespace DOMFW::Panel
{
	struct Settings
	{
		bool  enabled{ true };
		float scale{ 1.0f };
		bool  hideDialogue{ true };  // while the panel is open the game's dialogue window and cursor are not drawn
		std::uint32_t toggleKey{ 0x3E };  // DirectInput scan code (F4): folds the panel to one line / unfolds it; 0 = not bound
		bool  pauseGame{ false };  // off: the panel lifts SKSE Menu Framework's time freeze while it is open (the window stays blocking for the cursor)
		bool  knockoutMenu{ true };  // E on an actor knocked out by Knockout Extensions opens the knocked-out menu
	};

	void Install(const Settings& a_settings);    // kDataLoaded, after SKSE Menu Framework is up
	void Configure(const Settings& a_settings);  // main thread, any time: the settings as they are now
	void Refresh();                              // main thread, every 100 ms: dialogue partner, slave snapshot
	void Reset();
}
