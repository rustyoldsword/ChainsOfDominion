#pragma once

// Acheron - Death Alternative (optional; 0.12.0). Acheron turns a lethal blow into a "defeat": the victim bleeds out,
// pacified, and the player activates it to open the Hunter's Pride menu. Diary of Mine Framework:
// - adds its options to that menu: Enslave / Tie Up / Put in a Sack / Hire (DoM's own capture, through DOM_Keys and
//   every check it makes), and with Amputator: Recover with Prosthetics / Regrow Limbs / Cut Off a Limb;
// - WakeKnockedOut also stands a defeated actor up (Acheron.RescueActor, still pacified) before DoM acts on it; the
//   pacification is released a minute later;
// - capture mode: while the player's Hunter's Pride toggle is on, Acheron's "Lethal NPC" chance is 100% (every lethal
//   blow defeats instead of killing); it goes back to the player's own value when the toggle is off.
// Everything goes through Papyrus calls by name, so nothing of this links against Acheron when it is not installed.
namespace DOMFW::Acheron
{
	struct Settings
	{
		bool menuOptions{ true };
		bool captureMode{ true };
	};
	void Configure(const Settings& a_settings);

	void Probe();                   // kDataLoaded, main thread
	bool Available();
	bool IsDefeated(RE::Actor* a_actor);
	bool Rescue(RE::Actor* a_actor);  // any thread: queues RescueActor (keeps it pacified) and the release a minute later
	void OnGameStart();             // new game / load: options and registration are (re)done on the next ticks
	void Tick();                    // main thread

	void Save(SKSE::SerializationInterface* a_serde);
	void Load(SKSE::SerializationInterface* a_serde, std::uint32_t a_version, std::uint32_t a_length);
	void Revert();
	// the choice the player made in Acheron's Hunter's Pride menu (from the script event OnHunterPrideSelect)
	void Select(std::int32_t a_option, RE::Actor* a_target);
	// a slave was just committed (main thread): still pacified by Acheron (taken through the menu, or pacified by another
	// mod and taken with the key), it is released at once and calmed - pacified for good it could neither talk while
	// hostile (AcheronInteraction filters the activation) nor ever fight for the player (Acheron's combat hook)
	void OnCaptured(RE::Actor* a_actor);
}
