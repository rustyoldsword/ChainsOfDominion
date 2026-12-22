#pragma once

// The victim's resistance to a capture: a quick-time struggle through "Flash Games - Struggling QTE"
// (AcheronExtensionLibrary.esp, quest AEL_Struggle). Called by name - nothing links against that mod; without it,
// for creatures, or switched off, Begin answers false and the capture simply goes on.
// The QTE reports its end with a mod event; the DOM_Keys shim carries one extra event (OnCODStruggleEnd) that hands
// it to Ended().
namespace CoD::Struggle
{
	// how a struggle ended: the QTE's own answer, or no struggle at all (the QTE did not start, or never answered in
	// 90 s) - then nothing was decided and the capture goes on as it does without the QTE
	enum class Result
	{
		Overpowered,
		Escaped,
		NotPlayed
	};
	using Done = std::function<void(RE::Actor* a_victim, Result a_result)>;

	void Define();   // settings
	void Probe();    // kDataLoaded
	void OnGame();   // new game / load: register for the QTE's end event, forget running struggles
	bool Available();
	// true = a struggle started and a_done will be called on the main thread when it ends (or after 90 s: NotPlayed)
	bool Begin(RE::Actor* a_victim, bool a_behind, Done a_done);
	void Ended(RE::Actor* a_victim, bool a_escaped);  // shim event
	bool Running();
}
