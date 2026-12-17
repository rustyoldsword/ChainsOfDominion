#pragma once

// Hot keys, read natively (Diary of Mine registered each key in Papyrus and polled). A key is bound through a
// setting that holds its DirectInput scan code (-1 = unbound), so rebinding in the menu works at once.
namespace CoD::Input
{
	using Handler = std::function<void(bool a_modifier)>;  // main thread; a_modifier = DoM's modifier key is held

	void Install();  // kDataLoaded
	void Bind(std::string_view a_setting, Handler a_handler);
	bool GameAcceptsKeys();  // no menu that should swallow a hot key is open
	std::string KeyName(int a_code);  // "G", "Left Shift", "Mouse 4"; "none" for -1 / 0
}
