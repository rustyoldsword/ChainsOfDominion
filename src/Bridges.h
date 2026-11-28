#pragma once

// The bridges taken over from the old framework, wired into this plugin:
//  - Ragdoll: an NPC killed while tied or held in a pose dies calmly (unbound from its pose marker, tie idle left,
//    ragdoll bodies moved to the corpse layer) instead of being thrown about or hung in the air;
//  - Amputee: a captive crawling on stumps (Amputator Framework) is not stood up by pose and order animations;
//  - Tears: tear levels are cried through Lacrima;
//  - Acheron: Hunter's Pride menu options (enslave, tie up, prosthetics, regrow, cut) and the capture mode.
namespace CoD::Bridges
{
	void Define();   // plugin load: settings and shim handlers
	void Install();  // kDataLoaded, after the forms are loaded
	void OnGame();   // new game / load
	void Tick();     // main thread, every ~100 ms

	void Save(SKSE::SerializationInterface* a_serde);
	bool Load(SKSE::SerializationInterface* a_serde, std::uint32_t a_type, std::uint32_t a_version, std::uint32_t a_length);  // true = record taken
	void Revert();
}
