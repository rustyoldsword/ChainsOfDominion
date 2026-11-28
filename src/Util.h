#pragma once

// Diary of Mine 8.5.6f's global libraries DOM_Util (U <line>) and DOM_EquipUtil (EU <line>), native: the shim natives
// and the C++ functions the other modules use. The item helpers of DOM_EquipUtil are the ones of Items.h (CoD::Gear),
// shared with Clothes; this file adds what DoM's libraries had beyond them.
//
// Factions: a faction of the content plugin goes through the Registry (the sheet, as the rest of the plugin does);
// any other mod's or the game's faction is read and written on the actor itself.
namespace CoD::Util
{
	void Define();  // plugin load: shim handlers

	// --- factions (U 100, 378-502) ----------------------------------------------------------------------------------
	[[nodiscard]] bool IsContentFaction(const RE::TESFaction* a_faction);  // from DiaryOfMine.esm: the Registry owns it
	[[nodiscard]] int  RawRank(RE::Actor* a_actor, RE::TESFaction* a_faction);  // Actor.GetFactionRank (-2 not a member)
	[[nodiscard]] bool InFaction(RE::Actor* a_actor, RE::TESFaction* a_faction);
	void               SetRawRank(RE::Actor* a_actor, RE::TESFaction* a_faction, int a_rank);  // Actor.SetFactionRank
	void               RemoveFromFaction(RE::Actor* a_actor, RE::TESFaction* a_faction);    // U 100
	[[nodiscard]] int  GetFactionRank(RE::Actor* a_actor, RE::TESFaction* a_faction);       // U 378: 0..255, 0 = none
	[[nodiscard]] float GetFactionRankFloat(RE::Actor* a_actor, RE::TESFaction* a_faction); // U 407
	[[nodiscard]] float GetFactionRankDate(RE::Actor* a_actor, RE::TESFaction* a_days, RE::TESFaction* a_months, RE::TESFaction* a_years);  // U 393
	void SetFactionRank(RE::Actor* a_actor, RE::TESFaction* a_faction, int a_rank);          // U 418: 1..127, else removed
	void SetFactionRankFloat(RE::Actor* a_actor, RE::TESFaction* a_faction, float a_value);  // U 436: 0..256 into a signed rank
	void SetBoolFaction(RE::Actor* a_actor, RE::TESFaction* a_faction, bool a_on);           // U 481

	// --- texts (U 110-121, 268-351, 544-661, 803-949) ---------------------------------------------------------------
	[[nodiscard]] std::string ConvertIDToHex(std::uint32_t a_id);  // U 830: 8 lower-case hex digits
	[[nodiscard]] std::string FormIDString(const RE::TESForm* a_form);  // U 887 GetFormIDString ("" for None)
	[[nodiscard]] std::string FeelingsLine(RE::Actor* a_actor, std::string_view a_line, RE::TESFaction* a_faction);  // U 571
	[[nodiscard]] std::string FeelingsLineInt(std::string_view a_line, int a_rank);                                   // U 579
	[[nodiscard]] std::string FeelingsLine2(RE::Actor* a_actor, std::string_view a_line1, RE::TESFaction* a_faction1, std::string_view a_line2,
		RE::TESFaction* a_faction2, bool a_header);  // U 592 / 609
	[[nodiscard]] std::string LocationName(RE::Actor* a_actor);  // U 62

	// --- random numbers (U 731-952), the engine's generator as Utility.RandomFloat ----------------------------------
	[[nodiscard]] float RandG1();
	[[nodiscard]] float RandG50();
	[[nodiscard]] float RandG100();
	[[nodiscard]] float Random3G();

	// --- actors (U 148-264) -----------------------------------------------------------------------------------------
	void CalmActorFast(RE::Actor* a_actor);  // U 216
	void StandUpActorFast(RE::Actor* a_actor);  // U 174

	// --- items (EU 36) ----------------------------------------------------------------------------------------------
	[[nodiscard]] float FormAlcoholLevel(RE::TESForm* a_form);  // DOM_EquipUtil.GetAlcoholLevel (by name; 0 = none)
}
