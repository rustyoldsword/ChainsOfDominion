#pragma once

// Diary of Mine tears through Lacrima (procedural tears, optional).
//
// DoM keeps "tearfulness" as state: up to three levels on DOM_Actor (tears_map0..2), lowered by calming events and
// cleared by comforting. Stock DoM draws each level as a SlaveTats face tattoo. With Lacrima installed DOM_Actor asks
// TearsSet instead: a level that goes up starts crying hard from all four streams; while the level holds she cries
// without a break (asked again every 20-40 s) and sheds extra tears from both eyes every few seconds; level 0 stops. Lacrima forgets crying on load, so the levels are kept in the co-save ('TEAR') and the repeats
// resume after a load. Without Lacrima (no Lacrima.dll, or a Lacrima script without CryEx) TearsAvailable is false
// and DOM_Actor uses its SlaveTats tattoos as before.
// With the tears every level also puts our "Red Eyes <level>" SlaveTats face tattoo on her (reddened lids, no streaks;
// UBE copy under slavetats\UBE), made by tools\gen_red_eyes.py; level 0 takes it off.
namespace DOMFW::Tears
{
	void Probe();  // kDataLoaded, main thread: is Lacrima there (DLL + script with CryEx)?
	bool Available();
	void Tick();   // main thread
	void Save(SKSE::SerializationInterface* a_serde);
	void Load(SKSE::SerializationInterface* a_serde, std::uint32_t a_version, std::uint32_t a_length);
	void Revert();
	// tear levels 0..3 as Diary of Mine keeps them; main thread
	std::int32_t Level(RE::Actor* a_actor);
	bool         Raise(RE::Actor* a_actor, bool a_mascara);     // one level up, cries now
	bool         Lower(RE::Actor* a_actor, std::int32_t a_levels);  // comforted / calmed
}
