#pragma once

// Diary of Mine 8.5.6f DOM_Core lines 7555-11029 (C <line>) and the whole of DOM_SlaveManager (SM <line>), native:
// family and friends of a captive (the family-nearby check, the force greet, the DOMInfoFamily* dialogue, ransom,
// recruit), followers and nearby lists, summons, the slot bookkeeping of the 128 slave aliases Captivity owns, the
// actor-to-join of a SexLab scene with an NPC, faction save / restore / cleaning, the clone entry points (no copy is
// ever made: the captive stays the same NPC), the leash framework events, logs. Contract: docs-core-contract.md.
// Main thread (shim natives, SKSE tasks); the leash mod events and the message box answers hop there with AddTask.
namespace CoD::CoreFamily
{
	void Define();   // plugin load: shim handlers
	void Install();  // kDataLoaded: SaveFactions.json, the LeashFramework mod-event sink, one log line
	void OnGame();   // new game / load: nearby lists, the force greet and the dialogue state are cleared

	// co-save record 'CFAM' v1: the active furniture of DOM_SlaveManager (SetActiveFurniture, SM 700)
	void Save(SKSE::SerializationInterface* a_serde);
	void Load(SKSE::SerializationInterface* a_serde, std::uint32_t a_version, std::uint32_t a_length);
	void Revert();

	// DOM_Core.DoLocationChange (C 10858), for DOM_PlayerAlias.OnLocationChange: the victim is unset, friendships are
	// rechecked, the family-nearby check runs again
	void DoLocationChange();
	// DOM_Core.NPCCheckForceGreet (C 8676): fill the nearby lists and look for family of a captive around the player
	void CheckForceGreet();
	// DOM_Generator.IsWillingToHaveSexWith (G 8076): will a_target join a scene with the captive a_slave - 0 no, 1 yes,
	// 2 yes and rough; the notification says why
	int WillingToHaveSex(RE::Actor* a_target, RE::Actor* a_slave);
	// the faction steps of DOM_Actor.CleanFactions (A 9483-9488, the "reclean" dialogue): crime faction None, the
	// SaveFactions.json ranks saved, DOM_Core.CleanFactions, every game faction stripped, the saved ranks restored
	void RecleanFactions(RE::Actor* a_actor);
	// DOM_Core.CheckGender (C 9136): DOMActorGender from the actor if not known, DOM_Sexlab TreatAsMale / TreatAsFemale
	void CheckGender(RE::Actor* a_actor);
	// DOM_Core.CloneOrNot (C 8846) on the kept NPC (no copy is made): CleanFactions, the clean-crime-faction option,
	// the remove / set essential options
	void CloneOrNot(RE::Actor* a_actor);
}
