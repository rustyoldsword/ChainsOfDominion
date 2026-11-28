#pragma once

// Diary of Mine 8.5.6f's personality generator (DOM_Generator and the parts of DOM_Mind / DOM_Util / DOM_Diary /
// DOM_Core it needs), native. Specification: docs\analysis\generator-contract.md; what the saved data and the
// numbers depend on is kept (virginity index order, rank 0 handling, float32 arithmetic order,
// GetLocalFormID for light plugins). The state the Papyrus DOM_Generator object kept across calls (the shared seed of
// its random stream) is owned here and saved in the co-save; the tables come from the same JSON files.
//
// Faction ranks are read and written through the Registry (the sheet), vanilla and other mods' factions are read
// live from the actor. Everything runs on the main thread; one generation is never interleaved with another.
namespace CoD::Personality
{
	void Define();   // plugin load: settings and shim handlers
	void Install();  // kDataLoaded, after Forms / Settings / Registry: tables, forms, self-test

	void Save(SKSE::SerializationInterface* a_serde);  // record 'PGEN'
	void Load(SKSE::SerializationInterface* a_serde, std::uint32_t a_version, std::uint32_t a_length);
	void Revert();

	// DOM_Generator.GetNPCTraits: the first call for an actor generates and stores everything (traits, DOMRandomSeed,
	// DOMHasPersonality, origin indices, virginity, CheckPotentialSlaverFaction); later calls read the trait factions
	// back. Order: honesty emotionality extraversion agreeableness conscientiousness openness / wilfulness toughness
	// sensuality submissivity boldness smartness. nullptr -> all 0.
	std::array<float, 12> Ensure(RE::Actor* a_actor);

	// What DOM_Mind.SetPersonality keeps in the mind after a capture (the generated part of it).
	struct Profile
	{
		bool                  valid{ false };
		std::array<float, 12> traits{};       // SetDefaultTraits: GetNPCTraits as returned
		std::array<float, 12> base{};         // SetBaseTraits: JSON "base_<trait>", else the trait itself
		std::array<int, 5>    virginity{};    // DOMListVirginFactions order: vaginal, gangbang, anal, oral, same
		std::array<int, 8>    hiddenKinks{};  // kink index per slot (0 = empty), as written to DOMHiddenKink0..7
		std::array<int, 8>    knownKinks{};   // DOMKnownKink0..7
		int                   hiddenCount{ 0 };
		int                   knownCount{ 0 };
	};

	// The SetPersonality steps of a capture that are about generated state, in the original order: traits (read back or
	// generated), base traits, training statistics from the actor's JSON file, virginity (GetVirginStatus ->
	// SetVirginStatusFactions), kinks (SetKinks(0): from factions, from JSON, random, known). Not: memories, diary,
	// SexLab stats, outfit, mood. Main thread.
	Profile OnCaptured(RE::Actor* a_actor);

	// --- derived values -------------------------------------------------------------------------------------------
	float              FacetToModifier(float a_facet);  // DOM_Util
	float              ModifierToFacet(float a_modifier);
	float              GetFacet(float a_trait, float a_prismA, float a_prismB);
	float              GetFacetByIndex(int a_facet, const std::vector<float>& a_traits);         // 0.5 for a bad index
	float              GetInverseFacetByIndex(int a_facet, const std::vector<float>& a_traits);  // 0.5 for a bad index
	float              GetFacetValueByName(RE::Actor* a_actor, std::string_view a_name);          // facet or inverse facet
	void               ReadTrainingFromJson(RE::Actor* a_actor);  // GetTrainingStatsFromFactionsOrRead: the actor's JSON training values
	std::array<float, 6> GetNPCFeelings(RE::Actor* a_actor);
	int                GetNumberOfKinks(RE::Actor* a_actor);  // engine RNG
	// for the mind (DOM_Mind kink and pricing functions)
	bool  AllowKink(int a_kink, int a_sex, RE::Actor* a_actor);                  // DOM_Core.FilterKink
	int   GetHiddenKinksNumber(RE::Actor* a_actor, int a_sex, int a_max);         // DOM_Generator 7046
	int   GetHiddenKink(RE::Actor* a_actor, int a_sex, int a_index);              // DOM_Generator 7126
	int   GetKnownKinksNumber(RE::Actor* a_actor, int a_sex, int a_max);          // DOM_Generator 7086
	int   GetKnownKink(RE::Actor* a_actor, int a_sex, int a_index);               // DOM_Generator 7167
	float GetRaceSexMultiplier(RE::Actor* a_actor);                               // DOM_Generator 4115
	int   GetActorPrice(RE::Actor* a_actor);                                      // DOM_Generator 8371
	std::int32_t       GetLocalFormID(const RE::TESForm* a_form);

	// --- read access for the diary ---------------------------------------------------------------------------------
	enum class Origin : std::uint8_t { Place, Job, Employer, Trainer, Class };
	std::string OriginName(RE::Actor* a_actor, Origin a_kind);  // DOM_Diary.Get*OfOriginName 195-218
	// DOM_Generator.GetActorJournal 7414 (first person) / GetActorDescription 7378 (third person): the actor's JSON file,
	// else the default ("I am <name>. I am a <race>.")
	std::string ActorJournal(RE::Actor* a_actor, bool a_description);
	int         RaceIndexOf(RE::Actor* a_actor);  // DOM_Generator.GetRaceIndex(akRef, "") 7250 (7 = Khajiit)
	float       RaceSexMultiplier(RE::Actor* a_actor);  // DOM_Generator.GetRaceSexMultiplier 4115 (slave price)

	// --- for DOM_API (Api.cpp) -------------------------------------------------------------------------------------
	// DOM_Generator.SetNPCTraits 4698, branch A (an actor without a mind): the trait factions, clamped to 0..100. A
	// captive with a mind takes the values through Mind (branch B, DOM_Mind.SetHEXACOValues).
	void        SetTraits(RE::Actor* a_actor, std::vector<float> a_traits);
	std::string TraitName(int a_index);  // DOM_Generator.GetTraitNameByIndex
	// --- for the leftovers port (Rest*.cpp) --------------------------------------------------------------------------
	std::string RaceStringOf(RE::Actor* a_actor);    // DOM_Generator.GetRaceString 7238
	bool        IsYoungAdultActor(RE::Actor* a_actor);  // 7330
	bool        IsElderActor(RE::Actor* a_actor);       // 7367 (with the race string)
	bool        IsChildActor(RE::Actor* a_actor);       // 7346
	// --- for the final port (RestPersona.cpp) ------------------------------------------------------------------------
	std::string        ActorJsonFile(RE::Actor* a_actor);            // OpenActorJSON 4875: the relative file name, "" when none fits
	std::vector<float> ReadPersonalityFromFile(RE::Actor* a_actor);  // 5110 GetPersonalityReadOrGenerated (ReadActorJSON of an NPC)
	std::vector<float> RestorePersonaNpc(RE::Actor* a_actor);        // 9085 Restore_Persona of an NPC (the file's traits, else the seed's)
}
