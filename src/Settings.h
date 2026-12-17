#pragma once

// All settings live in one place and are edited in SKSE Menu Framework - there is no MCM.
//  - Data\SKSE\Plugins\ChainsOfDominion\settings-schema.json: every setting Diary of Mine had (generated from its
//    MCM by tools\gen_settings.py), under DoM's own Settings.json key, so native code reads a value by the name the
//    original script used and an old DoM settings file can be imported.
//  - Define(): this mod's own settings.
//  - Data\SKSE\Plugins\ChainsOfDominion\Settings.user.json: only the values the player changed.
// A setting backed by a GlobalVariable (dialogue conditions read those) is pushed to the global on every change,
// at data load, on a new game and after a load.
namespace CoD::Settings
{
	struct Entry
	{
		std::string key;      // lower-case lookup is used; this is the display/original spelling
		std::string page, section, label, info;
		std::string type;     // bool | int | float | key | string | color
		std::string global;   // EditorID of the GlobalVariable that mirrors it, or empty
		bool        invert{ false };  // bool whose global holds the opposite (DoM's DOM_DeactivateDialogue* behind "Activate" toggles)
		std::string dropped;  // reason the feature does not exist here (hidden from the menu)
		double      def{ 0.0 }, value{ 0.0 };
		double      min{ 0.0 }, max{ 0.0 }, step{ 0.0 };
		bool        ranged{ false };
		std::string defText, text;  // string settings
		bool        own{ false };   // defined by this mod, not by Diary of Mine
	};

	// own settings; call before Load()
	void Define(std::string_view a_key, std::string_view a_page, std::string_view a_section, std::string_view a_label, std::string_view a_info,
		std::string_view a_type, double a_default, double a_min = 0.0, double a_max = 0.0, double a_step = 0.0);

	bool Load();          // kDataLoaded
	void ApplyGlobals();  // main thread: push global-backed values into the game
	void InstallMenu();   // kDataLoaded, after Load

	[[nodiscard]] double      Num(std::string_view a_key);
	[[nodiscard]] bool        Bool(std::string_view a_key);
	[[nodiscard]] int         Int(std::string_view a_key);
	[[nodiscard]] std::string Text(std::string_view a_key);
	void                      Set(std::string_view a_key, double a_value);  // any thread; saved, global pushed on the main thread

	// what the original MCM did right after a toggle (DOMCore.RegisterSpells() and the like): run on the main thread
	// after Set() changed the value. Register at kDataLoaded, before the menu can be opened.
	void OnChange(std::string_view a_key, std::function<void()> a_action);
}
