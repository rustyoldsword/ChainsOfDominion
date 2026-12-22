#pragma once

// Paradise Halls: Diary of Mine 8.5.6f DOM_PAH (P <line>) native. Paradise Halls is a soft dependency: without
// paradise_halls.esm every function answers as DoM's "PAH == None" branch did (the DoM training factions only, no PAH
// slave, nothing transferred). With PAH loaded its factions are read and written by their FormIDs, the properties of
// its quest script are read directly, and the few PAH functions DoM called are reached by a Papyrus call by name.
// What needs a PAH slave alias object synchronously (PAHSlave training values, the transfer of a slave between PAH and
// Diary of Mine, the PAH-slave wheel menus) is listed in PORT-NOTES-bridges.md as not ported.
// Main thread.
namespace CoD::Pah
{
	void Define();   // plugin load: shim handlers
	void Install();  // kDataLoaded: PAH's forms by FormID, the DOM_HasPAH global, one log line
	void OnGame();   // new game / load: PAH quest properties, DOM_HasPAH, DOMPAH.esp stage 10

	[[nodiscard]] bool Has();                         // DOM_PAH.hasPAH
	[[nodiscard]] bool IsPlayerSlave(RE::Actor* a);   // P 326
	[[nodiscard]] bool IsWeaponWhip(RE::TESForm* a);  // P 316 (PAHWhip)
	// DoM's training rank with PAH's merged in, as DoM's Get<Stat>FromFaction (P 841-1005): a_index is the training
	// faction index of DOM_Core.GetTrainingFactionByIndex (0 submission .. 25 combat)
	[[nodiscard]] int TrainingRank(RE::Actor* a_actor, int a_index);
	// PAH's capture factions (P 1103 ClearCanBeCaptured, 1110 ClearCanNotBeCaptured, 1118 SetCanNotBeCaptured): nothing
	// without Paradise Halls, never on the player
	void ClearCanBeCaptured(RE::Actor* a_actor);
	void ClearCanNotBeCaptured(RE::Actor* a_actor);
	void SetCanNotBeCaptured(RE::Actor* a_actor);
	void SetHasBeenPlayerSlave(RE::Actor* a_actor, int a_rank);  // P 458 SetHasBeenPlayerSlaveFaction
	// P 1393 ReleaseSlave: Paradise Halls lets its slave go (PAH.GetSlave(akTarget).ReleaseSlave(), by name)
	void ReleaseSlave(RE::Actor* a_actor);
}
