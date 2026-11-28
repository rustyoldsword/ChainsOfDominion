#include "MindState.h"

// Diary of Mine 8.5.6f DOM_Mind: HEXACO traits, facet modifiers (MOD_*) and primary training (12128-13966),
// love / loyal stats (13966), slaver skills (14063), sex / secondary / main training values, virginity, counters
// (14221-15243), untraining (15243), training by reason and individual training (15275-15933).
// Every function names its DOM_Mind.psc line. Ported as written; deviations are marked "Deviation:", the original's
// bugs are fixed and marked "DoM bug, fixed:". Not ported: MigrateHEXACO / MigrateCounters and the legacy __HEXACO_* scalars (new game
// only, no save migration); actor_alias.SendExternalEvent* and DOM01.DOM04.* calls (external notification API,
// not part of this block); DOM01.DOMSexlab.SetStat in the virginity setters (SexLab stats are not touched, as
// ResetSexLabStats in Mind.cpp).
namespace CoD::Mind
{
	namespace
	{
		// Papyrus string == is case-insensitive
		bool Same(std::string_view a_left, std::string_view a_right) { return Lower(a_left) == Lower(a_right); }
	}

	// DOM_Util.SetFactionRank (418)
	void Mind::UtilSetFactionRank(std::string_view a_faction, int a_rank)
	{
		if (a_rank > 127) {
			SetRank(a_faction, 127);
		} else if (a_rank > 0) {
			SetRank(a_faction, a_rank);
		} else if (InFaction(a_faction)) {
			RemoveFaction(a_faction);
		}
	}

	void Mind::UtilSetFactionRank(RE::TESFaction* a_faction, int a_rank)
	{
		if (!a_faction) {
			return;
		}
		if (a_rank > 127) {
			SetRank(a_faction, 127);
		} else if (a_rank > 0) {
			SetRank(a_faction, a_rank);
		} else if (InFaction(a_faction)) {
			RemoveFaction(a_faction);
		}
	}

	// =========================================================================== HEXACO traits (12128-12720)

	// 12434
	void Mind::CheckFacets(int itrait)
	{
		std::array<bool, 45> Update_facets{};
		bool                 Update_Sum = false;
		const int            n = static_cast<int>(HEXACO_Facets.size());
		for (int i = 0; i < n; ++i) {
			if (gen_IsFacetDependsOn(i, itrait)) {
				Update_Sum = true;
				Update_facets[static_cast<std::size_t>(i)] = true;
				HEXACO_Facets[static_cast<std::size_t>(i)] = gen_GetFacetByIndex(i, HEXACO_Traits);
				HEXACO_InverseFacets[static_cast<std::size_t>(i)] = gen_GetInverseFacetByIndex(i, HEXACO_Traits);
			}
		}
		// Set all facets factions and update dependencies
		// Honesty
		if (Update_facets[0]) {
			UpdateDependenciesHumility();
		}
		if (Update_facets[1]) {
			UpdateDependenciesInsensitivity();
		}
		if (Update_facets[2]) {
			UpdateDependenciesGreed();
		}
		if (Update_facets[3]) {
			UpdateDependenciesModesty();
		}
		if (Update_facets[4]) {
			UpdateDependenciesSincerity();
		}
		if (Update_facets[5]) {
			UpdateDependenciesCriminality();
		}
		// Emotionality
		if (Update_facets[6]) {
			UpdateDependenciesPanic();
		}
		if (Update_facets[7]) {
			UpdateDependenciesFearfulness();
		}
		if (Update_facets[8]) {
			UpdateDependenciesSentimentality();
		}
		if (Update_facets[9]) {
			UpdateDependenciesReactivity();
		}
		if (Update_facets[10]) {
			UpdateDependenciesDependence();
		}
		if (Update_facets[11]) {
			UpdateDependenciesAnxiety();
		}
		// eXtraversion
		if (Update_facets[12]) {
			UpdateDependenciesLiveliness();
		}
		if (Update_facets[13]) {
			UpdateDependenciesSelfEsteem();
		}
		if (Update_facets[14]) {
			UpdateDependenciesNaivety();
		}
		if (Update_facets[15]) {
			UpdateDependenciesSociability();
		}
		if (Update_facets[16]) {
			UpdateDependenciesSocialBoldness();
		}
		if (Update_facets[17]) {
			UpdateDependenciesIngenuity();
		}
		// Agreeableness
		if (Update_facets[18]) {
			UpdateDependenciesGentleness();
		}
		if (Update_facets[19]) {
			UpdateDependenciesImpatience();
		}
		if (Update_facets[20]) {
			UpdateDependenciesFlexibility();
		}
		if (Update_facets[21]) {
			UpdateDependenciesForgiveness();
		}
		if (Update_facets[22]) {
			UpdateDependenciesEmpathy();
		}
		if (Update_facets[23]) {
			UpdateDependenciesResentment();
		}
		// Conscientiousness
		if (Update_facets[24]) {
			UpdateDependenciesDutifulness();
		}
		if (Update_facets[25]) {
			UpdateDependenciesDiligence();
		}
		if (Update_facets[26]) {
			UpdateDependenciesEase();
		}
		if (Update_facets[27]) {
			UpdateDependenciesPerfectionism();
		}
		if (Update_facets[28]) {
			UpdateDependenciesPrudence();
		}
		if (Update_facets[29]) {
			UpdateDependenciesOrganization();
		}
		// Openness
		if (Update_facets[30]) {
			UpdateDependenciesAuthority();
		}
		if (Update_facets[31]) {
			UpdateDependenciesInquisitiveness();
		}
		if (Update_facets[32]) {
			UpdateDependenciesAppreciation();
		}
		if (Update_facets[33]) {
			UpdateDependenciesManipulation();
		}
		if (Update_facets[34]) {
			UpdateDependenciesCreativity();
		}
		if (Update_facets[35]) {
			UpdateDependenciesDiscipline();
		}
		if (Update_facets[36]) {
			UpdateDependenciesVaginal();
		}
		if (Update_facets[37]) {
			UpdateDependenciesIntimidate();
		}
		if (Update_facets[38]) {
			UpdateDependenciesOral();
		}
		if (Update_facets[39]) {
			UpdateDependenciesAnal();
		}
		if (Update_facets[40]) {
			UpdateDependenciesController();
		}
		if (Update_facets[41]) {
			UpdateDependenciesPretender();
		}
		if (Update_facets[42]) {
			UpdateDependenciesOrgasm();
		}
		if (Update_facets[43]) {
			UpdateDependenciesCombat();
		}
		if (Update_facets[44]) {
			UpdateDependenciesAddict();
		}
		if (Update_Sum) {
			set_MOD_SumAll(GetDefaultModifiersSum());
			set_MOD_SkillAll(GetDefaultModifiersSkill());
		}
	}

	// 12597
	float Mind::CheckValueFloat(float value, float max_value)
	{
		if (value >= max_value) {
			return max_value;
		}
		if (value <= 0.0f) {
			return 0.0f;
		}
		return value;
	}

	// 12607
	int Mind::CheckValueInt(int value, int max_value)
	{
		if (value >= max_value) {
			return max_value;
		}
		if (value <= 0) {
			return 0;
		}
		return value;
	}

	// 12617
	float Mind::CheckBase(float value, float base)
	{
		const float variation = core_num("trait_variation");
		if (value >= base + variation) {
			return base + variation;
		}
		if (value <= base - variation) {
			return base - variation;
		}
		return value;
	}

	// 12627
	void Mind::SetHEXACOValues(const std::vector<float>& TraitsArray)
	{
		const int n = static_cast<int>(TraitsArray.size());
		const int m = static_cast<int>(HEXACO_Traits.size());
		for (int i = 0; i < n && i < m; ++i) {
			SetHEXACOValue(i, TraitsArray[static_cast<std::size_t>(i)]);
		}
	}

	// 12637
	bool Mind::SetHEXACOValue(int itrait, float value)
	{
		if (itrait < 0 || itrait >= static_cast<int>(HEXACO_Traits.size())) {
			return false;  // Deviation: Papyrus logs an array index error and goes on with garbage; here nothing happens
		}
		const auto i = static_cast<std::size_t>(itrait);
		value = CheckValueFloat(value);
		if (HEXACO_Traits[i] == value) {
			return false;
		}
		const float base = HEXACO_Base[i];
		if (base < 0.0f) {
			HEXACO_Base[i] = HEXACO_Traits[i];
		} else {
			value = CheckBase(value, base);
		}
		HEXACO_Traits[i] = value;
		SetRank(core_GetHEXACOFactionByIndex(itrait), static_cast<int>(value));
		RegisterForUpdatePersonalityIndex();
		CheckFacets(itrait);
		// actor_alias.SendExternalEventSSF("HEXACOChange", ...): external event, dropped
		return true;
	}

	// 12659
	float Mind::HEXACO_Honesty() { return HEXACO_Traits[0]; }
	void  Mind::set_HEXACO_Honesty(float value)
	{
		if (!SetHEXACOValue(0, value)) {
			return;
		}
		CheckPotentialSlaverFaction();
	}
	// 12671
	float Mind::HEXACO_Emotionality() { return HEXACO_Traits[1]; }
	void  Mind::set_HEXACO_Emotionality(float value) { SetHEXACOValue(1, value); }
	// 12680
	float Mind::HEXACO_eXtraversion() { return HEXACO_Traits[2]; }
	void  Mind::set_HEXACO_eXtraversion(float value) { SetHEXACOValue(2, value); }
	// 12689
	float Mind::HEXACO_Agreeableness() { return HEXACO_Traits[3]; }
	void  Mind::set_HEXACO_Agreeableness(float value) { SetHEXACOValue(3, value); }
	// 12698
	float Mind::HEXACO_Conscientiousness() { return HEXACO_Traits[4]; }
	void  Mind::set_HEXACO_Conscientiousness(float value) { SetHEXACOValue(4, value); }
	// 12707
	float Mind::HEXACO_Openness() { return HEXACO_Traits[5]; }
	void  Mind::set_HEXACO_Openness(float value)
	{
		if (!SetHEXACOValue(5, value)) {
			return;
		}
		CheckPotentialSlaverFaction();
	}

	// 12722-12780 prisms
	float Mind::PRISM_Wilfulness() { return HEXACO_Traits[6]; }  // 12722
	void  Mind::set_PRISM_Wilfulness(float value) { SetHEXACOValue(6, value); }
	float Mind::PRISM_Toughness() { return HEXACO_Traits[7]; }  // 12731
	void  Mind::set_PRISM_Toughness(float value) { SetHEXACOValue(7, value); }
	float Mind::PRISM_Sensuality() { return HEXACO_Traits[8]; }  // 12740 (the "array not set" fallback cannot happen here)
	void  Mind::set_PRISM_Sensuality(float value) { SetHEXACOValue(8, value); }
	float Mind::PRISM_Submissivity() { return HEXACO_Traits[9]; }  // 12753
	void  Mind::set_PRISM_Submissivity(float value) { SetHEXACOValue(9, value); }
	float Mind::PRISM_Boldness() { return HEXACO_Traits[10]; }  // 12762
	void  Mind::set_PRISM_Boldness(float value) { SetHEXACOValue(10, value); }
	float Mind::PRISM_Smartness() { return HEXACO_Traits[11]; }  // 12771
	void  Mind::set_PRISM_Smartness(float value) { SetHEXACOValue(11, value); }

	// 12785
	float Mind::MOD_SumAll() { return MOD_SumAll_; }
	void  Mind::set_MOD_SumAll(float value) { MOD_SumAll_ = value; }

	// 12793 - used by choose topic and idles
	float Mind::GetDefaultModifiersSum()
	{
		return MOD_Humility() + MOD_Fearfulness() + MOD_Naivety() + MOD_Forgiveness() + MOD_Prudence() + MOD_Discipline();
	}

	// 12800
	float Mind::MOD_SkillAll() { return MOD_SkillAll_; }
	void  Mind::set_MOD_SkillAll(float value) { MOD_SkillAll_ = value; }

	// 12808
	float Mind::GetDefaultModifiersSkill()
	{
		return MOD_Insensitivity() + MOD_Intimidate() + MOD_SelfEsteem() + MOD_Resentment() + MOD_Controller() + MOD_Pretender();
	}

	// 12813
	std::string Mind::GetPersonalityType()
	{
		if (personality_index < 0) {
			personality_index = ComputePersonalityIndex();
		}
		return core_GetPersonalityType(personality_index);
	}

	// 12820
	std::string Mind::GetTrainingDifficulty() { return core_GetTrainingDifficulty(MOD_SumAll()); }

	// 12824
	std::string Mind::GetSlaverProficiency() { return core_GetSlaverProficiency(MOD_SkillAll()); }

	// 12833
	bool Mind::SetFacetValue(int ifacet, float value)
	{
		value = CheckValueFloat(value, 5.0f);
		auto& slot = HEXACO_Facets[static_cast<std::size_t>(ifacet)];
		if (slot == value) {
			return false;
		}
		slot = value;
		LogTrace(std::format("SetFacetValue {} value={}", ifacet, value));
		return true;
	}

	// 12843
	bool Mind::SetInverseFacetValue(int ifacet, float value)
	{
		value = CheckValueFloat(value, 5.0f);
		auto& slot = HEXACO_InverseFacets[static_cast<std::size_t>(ifacet)];
		if (slot == value) {
			return false;
		}
		slot = value;
		LogTrace(std::format("SetInverseFacetValue {} value={}", ifacet, value));
		return true;
	}

	// ======================================================================== MOD_* modifiers (12853-13740)
	// A facet property returns HEXACO_Facets[i] (an inverse one HEXACO_InverseFacets[i]); its setter clamps the value
	// (SetFacetValue / SetInverseFacetValue) and, for the ones the script gives dependencies, runs them when it changed.

#define COD_MIND_FACET(Name, Index)                                         \
	float Mind::MOD_##Name() { return HEXACO_Facets[Index]; }               \
	void  Mind::set_MOD_##Name(float value) { SetFacetValue(Index, value); }
#define COD_MIND_FACET_DEP(Name, Index)                       \
	float Mind::MOD_##Name() { return HEXACO_Facets[Index]; } \
	void  Mind::set_MOD_##Name(float value)                   \
	{                                                         \
		if (!SetFacetValue(Index, value)) {                   \
			return;                                           \
		}                                                     \
		UpdateDependencies##Name();                           \
	}
#define COD_MIND_INVERSE(Name, Index)                                         \
	float Mind::MOD_##Name() { return HEXACO_InverseFacets[Index]; }          \
	void  Mind::set_MOD_##Name(float value) { SetInverseFacetValue(Index, value); }
#define COD_MIND_INVERSE_DEP(Name, Index)                            \
	float Mind::MOD_##Name() { return HEXACO_InverseFacets[Index]; } \
	void  Mind::set_MOD_##Name(float value)                          \
	{                                                                \
		if (!SetInverseFacetValue(Index, value)) {                   \
			return;                                                  \
		}                                                            \
		UpdateDependencies##Name();                                  \
	}

	// --- Honesty related
	COD_MIND_FACET_DEP(Humility, 0)          // 12853
	COD_MIND_FACET(Mercy, 1)                 // 12871
	COD_MIND_INVERSE_DEP(Insensitivity, 1)   // 12879 inverse of mercy
	COD_MIND_FACET(GreedAvoidance, 2)        // 12894
	COD_MIND_INVERSE_DEP(Greed, 2)           // 12902 inverse of greed avoidance
	COD_MIND_FACET_DEP(Modesty, 3)           // 12918
	COD_MIND_FACET_DEP(Sincerity, 4)         // 12941
	COD_MIND_FACET(Fairness, 5)              // 12957
	COD_MIND_INVERSE_DEP(Criminality, 5)     // 12965 inverse of fairness
	// --- Emotionality related
	COD_MIND_FACET_DEP(Panic, 6)             // 12982
	COD_MIND_FACET_DEP(Fearfulness, 7)       // 12998
	COD_MIND_INVERSE(Bravery, 7)             // 13016
	COD_MIND_FACET_DEP(Sentimentality, 8)    // 13025
	COD_MIND_FACET_DEP(Reactivity, 9)        // 13041
	COD_MIND_FACET_DEP(Dependence, 10)       // 13057
	COD_MIND_FACET_DEP(Anxiety, 11)          // 13076
	COD_MIND_INVERSE(Cool, 11)               // 13093
	// --- eXtraversion related
	COD_MIND_FACET_DEP(Liveliness, 12)       // 13104
	COD_MIND_FACET_DEP(SelfEsteem, 13)       // 13119
	COD_MIND_FACET(Composure, 14)            // 13138
	COD_MIND_INVERSE_DEP(Naivety, 14)        // 13146 inverse of composure
	COD_MIND_FACET_DEP(Sociability, 15)      // 13165
	COD_MIND_FACET_DEP(SocialBoldness, 16)   // 13183
	COD_MIND_FACET_DEP(Ingenuity, 17)        // 13199
	// --- Agreeableness related
	COD_MIND_FACET_DEP(Gentleness, 18)       // 13221
	COD_MIND_FACET(Patience, 19)             // 13241
	COD_MIND_INVERSE_DEP(Impatience, 19)     // 13249 inverse of patience
	COD_MIND_FACET_DEP(Flexibility, 20)      // 13267
	COD_MIND_FACET_DEP(Forgiveness, 21)      // 13281
	COD_MIND_FACET_DEP(Empathy, 22)          // 13302
	COD_MIND_FACET(Contentment, 23)          // 13323
	COD_MIND_INVERSE_DEP(Resentment, 23)     // 13331 inverse of contentment
	// --- Conscientiousness related
	COD_MIND_FACET_DEP(Dutifulness, 24)      // 13350
	COD_MIND_INVERSE(Defiance, 24)           // 13364
	COD_MIND_FACET_DEP(Diligence, 25)        // 13373
	COD_MIND_FACET_DEP(Ease, 26)             // 13391
	COD_MIND_FACET_DEP(Perfectionism, 27)    // 13409
	COD_MIND_FACET_DEP(Prudence, 28)         // 13423
	COD_MIND_INVERSE(Recklessness, 28)       // 13444
	COD_MIND_FACET_DEP(Organization, 29)     // 13453
	// --- Open-mindness related
	COD_MIND_FACET(Independance, 30)         // 13471
	COD_MIND_INVERSE_DEP(Authority, 30)      // 13479 inverse of independence
	COD_MIND_FACET_DEP(Inquisitiveness, 31)  // 13496
	COD_MIND_FACET_DEP(Appreciation, 32)     // 13515
	COD_MIND_FACET(Discernment, 33)          // 13532
	COD_MIND_INVERSE_DEP(Manipulation, 33)   // 13540 inverse of discernment
	COD_MIND_FACET_DEP(Creativity, 34)       // 13562
	COD_MIND_FACET(Originality, 35)          // 13581
	COD_MIND_INVERSE_DEP(Discipline, 35)     // 13589 inverse of originality
	// --- Extra and sex training related modifiers
	COD_MIND_FACET_DEP(Vaginal, 36)          // 13609
	COD_MIND_FACET_DEP(Intimidate, 37)       // 13623
	COD_MIND_FACET_DEP(Oral, 38)             // 13637
	COD_MIND_FACET_DEP(Anal, 39)             // 13651
	COD_MIND_FACET_DEP(Controller, 40)       // 13665
	COD_MIND_FACET_DEP(Pretender, 41)        // 13679
	COD_MIND_FACET_DEP(Orgasm, 42)           // 13693
	COD_MIND_FACET_DEP(Combat, 43)           // 13711
	COD_MIND_FACET_DEP(Addict, 44)           // 13725

#undef COD_MIND_FACET
#undef COD_MIND_FACET_DEP
#undef COD_MIND_INVERSE
#undef COD_MIND_INVERSE_DEP

	void Mind::UpdateDependenciesHumility()  // 12864
	{
		RegisterForUpdateChanceSad();
		RegisterForUpdateChanceCrushed();
		RegisterForUpdateChanceShock();
		RegisterForUpdateChanceInsecure();
	}
	void Mind::UpdateDependenciesInsensitivity() { RegisterForUpdateChanceHappy(); }  // 12890
	void Mind::UpdateDependenciesGreed()  // 12913
	{
		RegisterForUpdateChanceCharmed();
		RegisterForUpdateChanceInlove();
	}
	void Mind::UpdateDependenciesModesty()  // 12929
	{
		RegisterForUpdateChanceLoyal();
		RegisterForUpdateChanceProud();
		RegisterForUpdateChanceRecoverFromAngry();
		RegisterForUpdateChanceRecoverFromShock();
		RegisterForUpdateChanceRecoverFromSad();
		RegisterForUpdateChanceRecoverFromAshamed();
		RegisterForUpdateChanceRecoverFromDepressed();
		RegisterForUpdateChanceRecoverFromJealous();
		RegisterForUpdateChanceRecoverFromInsecure();
	}
	void Mind::UpdateDependenciesSincerity()  // 12952
	{
		RegisterForUpdateChanceCharmed();
		RegisterForUpdateChanceInlove();
	}
	void Mind::UpdateDependenciesCriminality() { RegisterForUpdateChanceHappy(); }  // 12976
	void Mind::UpdateDependenciesPanic()  // 12993
	{
		RegisterForUpdateChanceCharmed();
		RegisterForUpdateChanceDepressed();
	}
	void Mind::UpdateDependenciesFearfulness()  // 13009
	{
		RegisterForUpdateChanceRunAway();
		RegisterForUpdateChanceRunAwayGang();
		RegisterForUpdateChanceAfraid();
		RegisterForUpdateChanceScared();
		RegisterForUpdateChanceTerrified();
	}
	void Mind::UpdateDependenciesSentimentality()  // 13036
	{
		RegisterForUpdateChanceCharmed();
		RegisterForUpdateChanceInlove();
	}
	void Mind::UpdateDependenciesReactivity()  // 13052
	{
		RegisterForUpdateChanceLoyal();
		RegisterForUpdateChanceInlove();
	}
	void Mind::UpdateDependenciesDependence()  // 13068
	{
		RegisterForUpdateChanceAshamed();
		RegisterForUpdateChanceSad();
		RegisterForUpdateChanceJealous();
		RegisterForUpdateChanceInsecure();
		RegisterForUpdateChanceCharmed();
	}
	void Mind::UpdateDependenciesAnxiety()  // 13087
	{
		RegisterForUpdateChanceBroken();
		RegisterForUpdateChanceCrushed();
		RegisterForUpdateChanceInlove();
		RegisterForUpdateChanceJealous();
	}
	void Mind::UpdateDependenciesLiveliness() { RegisterForUpdateChanceDepressed(); }  // 13115
	void Mind::UpdateDependenciesSelfEsteem()  // 13130
	{
		RegisterForUpdateChanceProud();
		RegisterForUpdateChanceCrushed();
		RegisterForUpdateChanceDepressed();
		RegisterForUpdateChanceInsecure();
		RegisterForUpdateChanceHappy();
	}
	void Mind::UpdateDependenciesNaivety()  // 13157
	{
		RegisterForUpdateChanceProud();
		RegisterForUpdateChanceAshamed();
		RegisterForUpdateChanceShock();
		RegisterForUpdateChanceBroken();
		RegisterForUpdateChanceInlove();
	}
	void Mind::UpdateDependenciesSociability()  // 13176
	{
		RegisterForUpdateChanceShock();
		RegisterForUpdateChanceBroken();
		RegisterForUpdateChanceCharmed();
		RegisterForUpdateChanceInlove();
	}
	void Mind::UpdateDependenciesSocialBoldness()  // 13194
	{
		RegisterForUpdateChanceShock();
		RegisterForUpdateChanceInlove();
	}
	void Mind::UpdateDependenciesIngenuity()  // 13210
	{
		RegisterForUpdateChanceCrushed();
		RegisterForUpdateChanceAshamed();
		RegisterForUpdateChanceShock();
		RegisterForUpdateChanceBroken();
		RegisterForUpdateChanceCharmed();
		RegisterForUpdateChanceInlove();
	}
	void Mind::UpdateDependenciesGentleness()  // 13232
	{
		RegisterForUpdateChanceSad();
		RegisterForUpdateChanceProud();
		RegisterForUpdateChanceAshamed();
		RegisterForUpdateChanceShock();
		RegisterForUpdateChanceCharmed();
		RegisterForUpdateChanceInlove();
	}
	void Mind::UpdateDependenciesImpatience()  // 13260
	{
		RegisterForUpdateChanceAngry();
		RegisterForUpdateChanceAngryForUnfairness();
		RegisterForUpdateChanceAngryForInjustice();
		RegisterForUpdateChanceJealous();
	}
	void Mind::UpdateDependenciesFlexibility() {}  // 13278 (empty in DoM)
	void Mind::UpdateDependenciesForgiveness()     // 13292
	{
		RegisterForUpdateChanceShock();
		RegisterForUpdateChanceCharmed();
		RegisterForUpdateChanceJealous();
		RegisterForUpdateChanceDepressed();
		RegisterForUpdateChanceRecoverFromAfraid();
		RegisterForUpdateChanceRecoverFromShock();
		RegisterForUpdateChanceRecoverFromBroken();
	}
	void Mind::UpdateDependenciesEmpathy()  // 13313
	{
		RegisterForUpdateChanceShock();
		RegisterForUpdateChanceHappy();
		RegisterForUpdateChanceCharmed();
		RegisterForUpdateChanceLoyal();
		RegisterForUpdateChanceInlove();
		RegisterForUpdateChanceAngryForInjustice();
		RegisterForUpdateChanceSadForInjustice();
	}
	void Mind::UpdateDependenciesResentment()  // 13342
	{
		RegisterForUpdateChancePunishedMultiplier();
		RegisterForUpdateChanceAngryForUnfairness();
		RegisterForUpdateChanceSadForUnfairness();
	}
	void Mind::UpdateDependenciesDutifulness() { RegisterForUpdateChanceJealous(); }  // 13361
	void Mind::UpdateDependenciesDiligence()                                         // 13384
	{
		RegisterForUpdateChanceShock();
		RegisterForUpdateChanceInsecure();
		RegisterForUpdateChanceDepressed();
		RegisterForUpdateChanceFightForPlayer();
	}
	void Mind::UpdateDependenciesEase()  // 13402
	{
		RegisterForUpdateChanceShock();
		RegisterForUpdateChanceCharmed();
		RegisterForUpdateChanceLoyal();
		RegisterForUpdateChanceInlove();
	}
	void Mind::UpdateDependenciesPerfectionism() {}  // 13420 (empty in DoM)
	void Mind::UpdateDependenciesPrudence()          // 13434
	{
		RegisterForUpdateChanceCrushed();
		RegisterForUpdateChanceAfraid();
		RegisterForUpdateChanceTerrified();
		RegisterForUpdateChanceSad();
		RegisterForUpdateChanceSadForUnfairness();
		RegisterForUpdateChanceSadForInjustice();
		RegisterForUpdateChanceShock();
		RegisterForUpdateChanceDepressed();
	}
	void Mind::UpdateDependenciesOrganization()  // 13464
	{
		RegisterForUpdateChanceShock();
		RegisterForUpdateChanceDepressed();
	}
	void Mind::UpdateDependenciesAuthority()  // 13490
	{
		RegisterForUpdateChanceShock();
		RegisterForUpdateChanceDepressed();
		RegisterForUpdateChanceRespectful();
	}
	void Mind::UpdateDependenciesInquisitiveness()  // 13507
	{
		RegisterForUpdateChanceAngryForInjustice();
		RegisterForUpdateChanceProud();
		RegisterForUpdateChanceSad();
		RegisterForUpdateChanceDefiant();
		RegisterForUpdateChanceJealous();
	}
	void Mind::UpdateDependenciesAppreciation()  // 13526
	{
		RegisterForUpdateChanceHappy();
		RegisterForUpdateChanceCharmed();
		RegisterForUpdateChanceInlove();
	}
	void Mind::UpdateDependenciesManipulation()  // 13551
	{
		RegisterForUpdateChanceAshamed();
		RegisterForUpdateChanceShock();
		RegisterForUpdateChanceBroken();
		RegisterForUpdateChanceHappy();
		RegisterForUpdateChanceCharmed();
		RegisterForUpdateChanceLoyal();
		RegisterForUpdateChanceInlove();
		RegisterForUpdateChanceRecoverFromBroken();
	}
	void Mind::UpdateDependenciesCreativity()  // 13573
	{
		RegisterForUpdateChanceProud();
		RegisterForUpdateChanceShock();
		RegisterForUpdateChanceCharmed();
		RegisterForUpdateChanceInlove();
		RegisterForUpdateChanceInsecure();
	}
	void Mind::UpdateDependenciesDiscipline()  // 13600
	{
		RegisterForUpdateChanceCrushed();
		RegisterForUpdateChanceSad();
		RegisterForUpdateChanceShock();
		RegisterForUpdateChanceJealous();
	}
	void Mind::UpdateDependenciesVaginal() {}     // 13620 (empty in DoM)
	void Mind::UpdateDependenciesIntimidate() {}  // 13634 (empty in DoM)
	void Mind::UpdateDependenciesOral() {}        // 13648 (empty in DoM)
	void Mind::UpdateDependenciesAnal() {}        // 13662 (empty in DoM)
	void Mind::UpdateDependenciesController() {}  // 13676 (empty in DoM)
	void Mind::UpdateDependenciesPretender() {}   // 13690 (empty in DoM)
	void Mind::UpdateDependenciesOrgasm()         // 13704
	{
		RegisterForUpdateChanceAshamed();
		RegisterForUpdateChanceCharmed();
		RegisterForUpdateChanceInlove();
		RegisterForUpdateTrainingStatus();
	}
	void Mind::UpdateDependenciesCombat() {}  // 13722 (empty in DoM)
	void Mind::UpdateDependenciesAddict()     // 13736
	{
		RegisterForUpdateChanceSad();
		RegisterForUpdateChanceShock();
		RegisterForUpdateChanceBroken();
		RegisterForUpdateTrainingStatus();
	}

	// ============================================================================ training stats (13743-13966)

	// 13745
	bool Mind::SetTrainingValue(int itrain, float value, float max_value)
	{
		value = CheckValueFloat(value, max_value);
		auto& slot = TRAINING_Stats[static_cast<std::size_t>(itrain)];
		if (slot == value) {
			return false;
		}
		slot = value;
		SetRank(core_GetTrainingFactionByIndex(itrain), static_cast<int>(value));  // akRef.SetFactionRank: not clamped
		return true;
	}

	// 13755
	float Mind::submission() { return TRAINING_Stats[0]; }
	void  Mind::set_submission(float value)
	{
		if (!SetTrainingValue(0, value, 100.0f)) {
			return;
		}
		// Update dependencies
		set_total_training(TotalTraining());
		RegisterForUpdateChanceLoyal();
		RegisterForUpdateChanceInlove();
		RegisterForUpdateChanceRecoverFromDepressed();
		RegisterForUpdateChanceRespectful();
		// actor_alias.SendExternalEventSSF("TrainingStatChange", "Submission", value): dropped
	}

	// 13774
	void Mind::TrainSubmission(float base_amount)
	{
		if (submission() < 100.0f) {
			const float skill = submission();
			const float multiplier = 0.1f + (0.9f * (1.0f - (skill / 100.0f)));
			set_submission(submission() + (multiplier * MOD_Humility() * base_amount));
			DisplayTrainingMessage("Submission", skill, submission());
		} else if (IsInLove()) {
			const float multiplier = 10.0f / (love_desire() * 9.0f + 100.0f);
			set_love_desire(love_desire() + (multiplier * MOD_Modesty() * base_amount) * core_num("train_speed_love") * player_GetDeceiverModifier());
			IncreaseArousal(base_amount / 10.0f, MOD_Humility());
		}
	}

	// 13791
	float Mind::fear_training() { return TRAINING_Stats[1]; }
	void  Mind::set_fear_training(float value)
	{
		if (!SetTrainingValue(1, value, 100.0f)) {
			return;
		}
		set_total_training(TotalTraining());
		RegisterForUpdateChanceAfraid();
		RegisterForUpdateChanceScared();
		RegisterForUpdateChanceTerrified();
		RegisterForUpdateChanceLoyal();
		RegisterForUpdateChanceInlove();
		RegisterForUpdateChanceRecoverFromAfraid();
		// SendExternalEventSSF("TrainingStatChange", "Fear", value): dropped
	}

	// 13811
	void Mind::TrainFear(float base_amount)
	{
		if (fear_training() < 100.0f) {
			const float skill = fear_training();
			const float multiplier = 0.1f + (0.9f * (1.0f - (skill / 100.0f)));
			set_fear_training(fear_training() + (multiplier * MOD_Fearfulness() * base_amount));
			DisplayTrainingMessage("Fear", skill, fear_training());
		} else if (IsDevoted()) {
			const float multiplier = 10.0f / (loyal_worship() * 9.0f + 100.0f);
			set_loyal_worship(loyal_worship() + (multiplier * MOD_Dependence() * base_amount) * core_num("train_speed_love") * player_GetDeceiverModifier());
		}
	}

	// 13823
	float Mind::humiliation() { return TRAINING_Stats[2]; }
	void  Mind::set_humiliation(float value)
	{
		if (!SetTrainingValue(2, value, 100.0f)) {
			return;
		}
		set_total_training(TotalTraining());
		RegisterForUpdateChanceProud();
		RegisterForUpdateChanceAshamed();
		RegisterForUpdateChanceLoyal();
		RegisterForUpdateChanceInlove();
		RegisterForUpdateChanceRecoverFromAshamed();
		// SendExternalEventSSF("TrainingStatChange", "Humiliation", value): dropped
	}

	// 13842
	void Mind::TrainHumiliation(float base_amount)
	{
		if (humiliation() < 100.0f) {
			const float skill = humiliation();
			const float multiplier = 0.1f + (0.9f * (1.0f - (skill / 100.0f)));
			set_humiliation(humiliation() + (multiplier * MOD_Naivety() * base_amount));
			DisplayTrainingMessage("Humiliation", skill, humiliation());
		} else if (IsInLove()) {
			const float multiplier = 10.0f / (love_fascination() * 9.0f + 100.0f);
			set_love_fascination(love_fascination() + (multiplier * MOD_Ingenuity() * base_amount) * core_num("train_speed_love") * player_GetDeceiverModifier());
			IncreaseArousal(base_amount / 10.0f, MOD_Naivety());
		}
	}

	// 13855
	float Mind::anger_training() { return TRAINING_Stats[3]; }
	void  Mind::set_anger_training(float value)
	{
		if (!SetTrainingValue(3, value, 100.0f)) {
			return;
		}
		set_total_training(TotalTraining());
		RegisterForUpdateChanceAngry();
		RegisterForUpdateChanceAngryForUnfairness();
		RegisterForUpdateChanceAngryForInjustice();
		RegisterForUpdateChanceDefiant();
		RegisterForUpdateChanceHappy();
		RegisterForUpdateChanceCharmed();
		RegisterForUpdateChanceLoyal();
		RegisterForUpdateChanceInlove();
		RegisterForUpdateChanceRecoverFromAngry();
		RegisterForUpdateChanceRecoverFromJealous();
		// SendExternalEventSSF("TrainingStatChange", "Anger", value): dropped
	}

	// 13879
	void Mind::TrainAnger(float base_amount)
	{
		if (anger_training() < 100.0f) {
			if (base_amount > 0.0f) {  // anger training is boosted up by 25% because it is the only training going down
				base_amount *= 1.25f;
			}
			const float skill = anger_training();
			const float multiplier = 0.1f + (0.9f * (1.0f - (skill / 100.0f)));
			set_anger_training(anger_training() + (multiplier * MOD_Forgiveness() * base_amount));
			DisplayTrainingMessage("Anger", skill, anger_training());
		} else if (IsDevoted() && base_amount > 0.0f) {
			const float multiplier = 10.0f / (loyal_absolution() * 9.0f + 100.0f);
			set_loyal_absolution(loyal_absolution() + (multiplier * MOD_Gentleness() * base_amount) * core_num("train_speed_love") * player_GetDeceiverModifier());
		}
	}

	// 13894
	float Mind::resignation() { return TRAINING_Stats[4]; }
	void  Mind::set_resignation(float value)
	{
		if (!SetTrainingValue(4, value, 100.0f)) {
			return;
		}
		set_total_training(TotalTraining());
		RegisterForUpdateChanceRunAway();
		RegisterForUpdateChanceRunAwayGang();
		RegisterForUpdateChanceAngryForUnfairness();
		RegisterForUpdateChanceAngryForInjustice();
		RegisterForUpdateChanceSad();
		RegisterForUpdateChanceSadForUnfairness();
		RegisterForUpdateChanceSadForInjustice();
		RegisterForUpdateChanceCrushed();
		RegisterForUpdateChanceLoyal();
		RegisterForUpdateChanceInlove();
		RegisterForUpdateChancePunishedMultiplier();
		RegisterForUpdateChanceRecoverFromSad();
		RegisterForUpdateChanceFightForPlayer();
		// SendExternalEventSSF("TrainingStatChange", "Resignation", value): dropped
	}

	// 13921
	void Mind::TrainResignation(float base_amount)
	{
		if (resignation() < 100.0f) {
			const float skill = resignation();
			const float multiplier = 0.1f + (0.9f * (1.0f - (skill / 100.0f)));
			set_resignation(resignation() + (multiplier * MOD_Prudence() * base_amount));
			DisplayTrainingMessage("Resignation", skill, resignation());
		} else if (IsDevoted()) {
			const float multiplier = 10.0f / (loyal_devotion() * 9.0f + 100.0f);
			set_loyal_devotion(loyal_devotion() + (multiplier * MOD_Ease() * base_amount) * core_num("train_speed_love") * player_GetDeceiverModifier());
		}
	}

	// 13933
	float Mind::respect_training() { return TRAINING_Stats[5]; }
	void  Mind::set_respect_training(float value)
	{
		if (!SetTrainingValue(5, value, 100.0f)) {
			return;
		}
		set_total_training(TotalTraining());
		RegisterForUpdateChanceDefiant();
		RegisterForUpdateChanceLoyal();
		RegisterForUpdateChanceInlove();
		RegisterForUpdateChanceRespectful();
		// SendExternalEventSSF("TrainingStatChange", "Respect", value): dropped
	}

	// 13952
	void Mind::TrainRespect(float base_amount)
	{
		if (respect_training() < 100.0f) {
			const float skill = respect_training();
			const float multiplier = 0.1f + (0.9f * (1.0f - (skill / 100.0f)));
			set_respect_training(respect_training() + (multiplier * MOD_Discipline() * base_amount));
			DisplayTrainingMessage("Respect", skill, respect_training());
		} else if (IsInLove()) {
			const float multiplier = 10.0f / (love_admiration() * 9.0f + 100.0f);
			set_love_admiration(love_admiration() + (multiplier * MOD_Creativity() * base_amount) * core_num("train_speed_love") * player_GetDeceiverModifier());
			IncreaseArousal(base_amount / 10.0f, MOD_Discipline());
		}
	}

	// ================================================================================ love / loyal (13966-14063)

	// 13968
	float Mind::love_desire() { return TRAINING_Stats[6]; }
	void  Mind::set_love_desire(float value)
	{
		if (!SetTrainingValue(6, value, 200.0f)) {
			return;
		}
		set_total_love_feelings(TotalLoveFeelings());
		RegisterForUpdateChanceCharmed();
		RegisterForUpdateChanceInlove();
		// SendExternalEventSSF("TrainingStatChange", "Desire", value): dropped
	}

	// 13983
	float Mind::loyal_worship() { return TRAINING_Stats[7]; }
	void  Mind::set_loyal_worship(float value)
	{
		if (!SetTrainingValue(7, value, 200.0f)) {
			return;
		}
		set_total_loyal_feelings(TotalLoyalFeelings());
		RegisterForUpdateChanceInlove();
		RegisterForUpdateChanceLoyal();
		// SendExternalEventSSF("TrainingStatChange", "Worship", value): dropped
	}

	// 13999
	float Mind::love_fascination() { return TRAINING_Stats[8]; }
	void  Mind::set_love_fascination(float value)
	{
		if (!SetTrainingValue(8, value, 200.0f)) {
			return;
		}
		set_total_love_feelings(TotalLoveFeelings());
		RegisterForUpdateChanceCharmed();
		RegisterForUpdateChanceInlove();
		// SendExternalEventSSF("TrainingStatChange", "Fascination", value): dropped
	}

	// 14015
	float Mind::loyal_absolution() { return TRAINING_Stats[9]; }
	void  Mind::set_loyal_absolution(float value)
	{
		if (!SetTrainingValue(9, value, 200.0f)) {
			return;
		}
		set_total_loyal_feelings(TotalLoyalFeelings());
		RegisterForUpdateChanceInlove();
		RegisterForUpdateChanceLoyal();
		// SendExternalEventSSF("TrainingStatChange", "Absolution", value): dropped
	}

	// 14031
	float Mind::loyal_devotion() { return TRAINING_Stats[10]; }
	void  Mind::set_loyal_devotion(float value)
	{
		if (!SetTrainingValue(10, value, 200.0f)) {
			return;
		}
		set_total_loyal_feelings(TotalLoyalFeelings());
		RegisterForUpdateChanceInlove();
		RegisterForUpdateChanceLoyal();
		// SendExternalEventSSF("TrainingStatChange", "Devotion", value): dropped
	}

	// 14047
	float Mind::love_admiration() { return TRAINING_Stats[11]; }
	void  Mind::set_love_admiration(float value)
	{
		if (!SetTrainingValue(11, value, 200.0f)) {
			return;
		}
		set_total_love_feelings(TotalLoveFeelings());
		RegisterForUpdateChanceCharmed();
		RegisterForUpdateChanceInlove();
		// SendExternalEventSSF("TrainingStatChange", "Admiration", value): dropped
	}

	// ================================================================================ slaver skills (14063-14221)

	// 14065
	float Mind::skill_enforcer() { return TRAINING_Stats[12]; }
	void  Mind::set_skill_enforcer(float value)
	{
		if (!SetTrainingValue(12, value, 100.0f)) {
			return;
		}
		RegisterForUpdateSlaverStatus();
	}

	// 14076
	void Mind::TrainSkillEnforcer(float base_amount)
	{
		const float skill = skill_enforcer();
		if (skill < 100.0f) {
			if (actorType > 1) {  // for creatures
				base_amount = base_amount * 1.5f;
			}
			const float multiplier = 0.1f + (0.9f * (1.0f - (skill / 100.0f)));
			set_skill_enforcer(skill + (multiplier * MOD_Insensitivity()) * GetSkillsDisciplineModifier(base_amount));
			DisplaySkillMessage("Enforcer", skill, skill_enforcer());
		}
	}

	float Mind::GetEnforcerModifier() { return 0.5f + skill_enforcer() / 100.0f; }  // 14087

	// 14091
	float Mind::skill_persuader() { return TRAINING_Stats[13]; }
	void  Mind::set_skill_persuader(float value)
	{
		if (!SetTrainingValue(13, value, 100.0f)) {
			return;
		}
		RegisterForUpdateSlaverStatus();
	}

	// 14102
	void Mind::TrainSkillPersuader(float base_amount)
	{
		const float skill = skill_persuader();
		if (skill < 100.0f) {
			if (actorType > 1) {  // for creatures
				base_amount = base_amount * 2.0f;
			}
			const float multiplier = 0.1f + (0.9f * (1.0f - (skill / 100.0f)));
			set_skill_persuader(skill + (multiplier * MOD_Intimidate()) * GetSkillsDisciplineModifier(base_amount));
			DisplaySkillMessage("Persuader", skill, skill_persuader());
		}
	}

	float Mind::GetPersuaderModifier() { return 0.5f + skill_persuader() / 100.0f; }  // 14113

	// 14117
	float Mind::skill_depraver() { return TRAINING_Stats[14]; }
	void  Mind::set_skill_depraver(float value)
	{
		if (!SetTrainingValue(14, value, 100.0f)) {
			return;
		}
		RegisterForUpdateSlaverStatus();
	}

	// 14128
	void Mind::TrainSkillDepraver(float base_amount)
	{
		const float skill = skill_depraver();
		if (skill < 100.0f) {
			if (actorType == 1) {  // for animals
				base_amount = base_amount * 0.5f;
			}
			const float multiplier = 0.1f + (0.9f * (1.0f - (skill / 100.0f)));
			set_skill_depraver(skill + (multiplier * MOD_SelfEsteem()) * GetSkillsDisciplineModifier(base_amount));
			DisplaySkillMessage("Depraver", skill, skill_depraver());
		}
	}

	float Mind::GetDepraverModifier() { return 0.5f + skill_depraver() / 100.0f; }  // 14139

	// 14143
	float Mind::skill_predator() { return TRAINING_Stats[15]; }
	void  Mind::set_skill_predator(float value)
	{
		if (!SetTrainingValue(15, value, 100.0f)) {
			return;
		}
		RegisterForUpdateSlaverStatus();
	}

	// 14154
	void Mind::TrainSkillPredator(float base_amount)
	{
		const float skill = skill_predator();
		if (skill < 100.0f) {
			if (actorType > 1) {  // for creatures
				base_amount = base_amount * 0.5f;
			}
			const float multiplier = 0.1f + (0.9f * (1.0f - (skill / 100.0f)));
			set_skill_predator(skill + (multiplier * MOD_Resentment()) * GetSkillsDisciplineModifier(base_amount));
			DisplaySkillMessage("Predator", skill, skill_predator());
		}
	}

	float Mind::GetPredatorModifier() { return 0.5f + skill_predator() / 100.0f; }  // 14165

	// 14169
	float Mind::skill_slaver() { return TRAINING_Stats[16]; }
	void  Mind::set_skill_slaver(float value)
	{
		if (!SetTrainingValue(16, value, 100.0f)) {
			return;
		}
		RegisterForUpdateSlaverStatus();
	}

	// 14180
	void Mind::TrainSkillSlaver(float base_amount)
	{
		const float skill = skill_slaver();
		if (skill < 100.0f) {
			if (actorType > 1) {  // for creatures
				base_amount = base_amount * 0.5f;
			}
			const float multiplier = 0.1f + (0.9f * (1.0f - (skill / 100.0f)));
			set_skill_slaver(skill + (multiplier * MOD_Controller()) * GetSkillsDisciplineModifier(base_amount));
			DisplaySkillMessage("Slaver", skill, skill_slaver());
		}
	}

	float Mind::GetSlaverModifier() { return 0.5f + skill_slaver() / 100.0f; }  // 14191

	// 14195
	float Mind::skill_deceiver() { return TRAINING_Stats[17]; }
	void  Mind::set_skill_deceiver(float value)
	{
		if (!SetTrainingValue(17, value, 100.0f)) {
			return;
		}
		RegisterForUpdateSlaverStatus();
	}

	// 14206
	void Mind::TrainSkillDeceiver(float base_amount)
	{
		const float skill = skill_deceiver();
		if (skill < 100.0f) {
			if (actorType > 0) {  // for creatures and animals
				base_amount = base_amount * 0.25f;
			}
			const float multiplier = 0.1f + (0.9f * (1.0f - (skill / 100.0f)));
			set_skill_deceiver(skill + (multiplier * MOD_Pretender()) * GetSkillsDisciplineModifier(base_amount));
			DisplaySkillMessage("Deceiver", skill, skill_deceiver());
		}
	}

	float Mind::GetDeceiverModifier() { return 0.5f + skill_deceiver() / 100.0f; }  // 14217

	// ============================================================================ sex training values (14221-14300)

	// 14223
	float Mind::vaginal_training() { return TRAINING_Stats[18]; }
	void  Mind::set_vaginal_training(float value)
	{
		if (!SetTrainingValue(18, value, 100.0f)) {
			return;
		}
		set_sex_training(0.0f);
	}

	// 14234
	void Mind::TrainVaginal(float base_amount)
	{
		if (vaginal_training() < 100.0f) {
			const float multiplier = 0.1f + (0.9f * (1.0f - (vaginal_training() / 100.0f)));
			set_vaginal_training(vaginal_training() + (multiplier * MOD_Vaginal() * base_amount));
		}
	}

	// 14244 - global sex training value: the setter ignores its argument and recomputes the mean
	float Mind::sex_training() { return TRAINING_Stats[19]; }
	void  Mind::set_sex_training(float value)
	{
		constexpr std::size_t itrain = 19;
		value = ((oral_training() + vaginal_training() + anal_training()) / 3.0f);
		value = CheckValueFloat(value);
		if (TRAINING_Stats[itrain] == value) {
			return;
		}
		TRAINING_Stats[itrain] = value;
		UtilSetFactionRank("DOMTrainSex", static_cast<int>(value));
	}

	// 14260
	float Mind::anal_training() { return TRAINING_Stats[20]; }
	void  Mind::set_anal_training(float value)
	{
		if (!SetTrainingValue(20, value, 100.0f)) {
			return;
		}
		set_sex_training(0.0f);
	}

	// 14271
	void Mind::TrainAnal(float base_amount)
	{
		if (anal_training() < 100.0f) {
			const float multiplier = 0.1f + (0.9f * (1.0f - (anal_training() / 100.0f)));
			set_anal_training(anal_training() + (multiplier * MOD_Anal() * base_amount));
		}
	}

	// 14280
	float Mind::oral_training() { return TRAINING_Stats[21]; }
	void  Mind::set_oral_training(float value)
	{
		if (!SetTrainingValue(21, value, 100.0f)) {
			return;
		}
		set_sex_training(0.0f);
	}

	// 14291
	void Mind::TrainOral(float base_amount)
	{
		if (oral_training() < 100.0f) {
			const float multiplier = 0.1f + (0.9f * (1.0f - (oral_training() / 100.0f)));
			set_oral_training(oral_training() + (multiplier * MOD_Oral() * base_amount));
		}
	}

	// ======================================================================= secondary training values (14300-15062)

	// 14302
	float Mind::pose_training() { return TRAINING_Stats[22]; }
	void  Mind::set_pose_training(float value) { SetTrainingValue(22, value, 100.0f); }

	// 14310
	void Mind::TrainPose(float base_amount)
	{
		if (pose_training() < 100.0f) {
			const float multiplier = 0.1f + (0.9f * (1.0f - (pose_training() / 100.0f)));
			set_pose_training(pose_training() + (multiplier * MOD_Flexibility() * base_amount));
		}
		aa_UnregisterPose();
	}

	// 14319
	float Mind::house_training() { return TRAINING_Stats[23]; }
	void  Mind::set_house_training(float value) { SetTrainingValue(23, value, 100.0f); }

	// 14327
	void Mind::TrainHouse(float base_amount)
	{
		if (house_training() < 100.0f) {
			const float multiplier = 0.1f + (0.9f * (1.0f - (house_training() / 100.0f)));
			set_house_training(house_training() + (multiplier * MOD_Perfectionism() * base_amount));
		}
	}

	// 14335
	float Mind::work_training() { return TRAINING_Stats[24]; }
	void  Mind::set_work_training(float value) { SetTrainingValue(24, value, 100.0f); }

	// 14343
	void Mind::TrainWork(float base_amount)
	{
		if (work_training() < 100.0f) {
			const float multiplier = 0.1f + (0.9f * (1.0f - (work_training() / 100.0f)));
			set_work_training(work_training() + (multiplier * MOD_Authority() * base_amount));
		}
	}

	// 14351
	float Mind::combat_training() { return TRAINING_Stats[25]; }
	void  Mind::set_combat_training(float value)
	{
		const float initialTraining = TRAINING_Stats[25];
		if (!SetTrainingValue(25, value, 127.0f)) {
			return;
		}
		UpdateCombatStrength(initialTraining);
		RegisterForUpdateChanceFightForPlayer();
	}

	// 14364
	void Mind::TrainCombat(float base_amount)
	{
		if (IsDevoted()) {
			base_amount *= 2.0f;
		}
		float multiplier = 0.0f;
		if (combat_training() < 50.0f) {
			multiplier = 0.1f + (0.9f * (1.0f - (combat_training() / 100.0f)));
		} else if (combat_training() >= 50.0f) {
			multiplier = 0.1f + (0.9f * (combat_training() / 100.0f));
		}
		set_combat_training(combat_training() + (multiplier * MOD_Combat() * base_amount));
	}

	// 14378
	float Mind::timer_for_broken() { return TRAINING_Stats[26]; }
	void  Mind::set_timer_for_broken(float value)
	{
		constexpr std::size_t itrain = 26;
		value = CheckValueFloat(value, 1000000.0f);
		if (TRAINING_Stats[itrain] == value) {
			return;
		}
		TRAINING_Stats[itrain] = value;
		core_SetFactionsTraumaInDays(value);
		// Update dependencies
		RegisterForUpdateChanceCharmed();
		RegisterForUpdateChanceLoyal();
		RegisterForUpdateChanceInlove();
	}

	// 14397
	float Mind::timer_for_enslaved() { return TRAINING_Stats[27]; }
	void  Mind::set_timer_for_enslaved(float value)
	{
		constexpr std::size_t itrain = 27;
		value = CheckValueFloat(value, 1000000.0f);
		if (TRAINING_Stats[itrain] == value) {
			return;
		}
		TRAINING_Stats[itrain] = value;
		core_SetFactionsEnslavedInDays(value);
		RegisterForUpdateChanceAfraid();
		RegisterForUpdateChanceAshamed();
		RegisterForUpdateChanceSad();
		RegisterForUpdateChanceDefiant();
		RegisterForUpdateChanceBroken();
	}

	// Virgin status: 0 virgin, 1 soon not a virgin anymore, 2 the player took the virginity, 3 someone else did,
	// 4 not a virgin since a long time ago
	// 14424
	bool Mind::SetVirginityValue(int itrain, int value)
	{
		value = CheckValueInt(value, 4);
		auto& slot = TRAINING_Virginity[static_cast<std::size_t>(itrain)];
		if (slot == value) {
			return false;
		}
		slot = value;
		SetRank(core_GetVirginFactionByIndex(itrain), value);
		// Update dependencies
		set_number_of_sexual_experiences(GetNewSexualExperiences());
		return true;
	}

	// 14436 - Deviation (all five virginity setters): DOM01.DOMSexlab.SetStat(akRef, "<kind>", 0) / "<kind>Count" on
	// a return to virgin is not done: this mod does not write SexLab's stats.
	int  Mind::virgin_status_vaginal() { return TRAINING_Virginity[0]; }
	void Mind::set_virgin_status_vaginal(int value) { SetVirginityValue(0, value); }
	int  Mind::virgin_status_gang() { return TRAINING_Virginity[1]; }  // 14451
	void Mind::set_virgin_status_gang(int value) { SetVirginityValue(1, value); }
	int  Mind::virgin_status_anal() { return TRAINING_Virginity[2]; }  // 14460
	void Mind::set_virgin_status_anal(int value) { SetVirginityValue(2, value); }
	int  Mind::virgin_status_oral() { return TRAINING_Virginity[3]; }  // 14475
	void Mind::set_virgin_status_oral(int value) { SetVirginityValue(3, value); }
	int  Mind::virgin_status_same() { return TRAINING_Virginity[4]; }  // 14490
	void Mind::set_virgin_status_same(int value) { SetVirginityValue(4, value); }

	// Counters
	// 14501
	bool Mind::SetCounterValue(int itrain, int value)
	{
		value = CheckValueInt(value);
		auto& slot = TRAINING_Counter[static_cast<std::size_t>(itrain)];
		if (slot == value) {
			return false;
		}
		slot = value;
		UtilSetFactionRank(core_GetCounterFactionByIndex(itrain), value);
		return true;
	}

	// 14511
	int  Mind::number_of_pain() { return TRAINING_Counter[0]; }
	void Mind::set_number_of_pain(int value)
	{
		if (!SetCounterValue(0, value)) {
			return;
		}
		RegisterForUpdateChanceSad();
		RegisterForUpdateChanceCrushed();
		RegisterForUpdateChanceShock();
		RegisterForUpdateChanceCharmed();
		RegisterForUpdateChanceDepressed();
	}

	// 14528
	int  Mind::number_of_toldoff() { return TRAINING_Counter[1]; }
	void Mind::set_number_of_toldoff(int value)
	{
		if (!SetCounterValue(1, value)) {
			return;
		}
		RegisterForUpdateChanceProud();
		RegisterForUpdateChanceSad();
		RegisterForUpdateChanceCrushed();
		RegisterForUpdateChanceShock();
		RegisterForUpdateChanceCharmed();
		RegisterForUpdateChanceJealous();
	}

	// 14546
	int  Mind::number_of_praise() { return TRAINING_Counter[2]; }
	void Mind::set_number_of_praise(int value)
	{
		if (!SetCounterValue(2, value)) {
			return;
		}
		RegisterForUpdateChanceShock();
		RegisterForUpdateChanceHappy();
		RegisterForUpdateChanceCharmed();
		RegisterForUpdateChanceLoyal();
		RegisterForUpdateChanceInlove();
	}

	// 14563
	int  Mind::number_of_comfort() { return TRAINING_Counter[3]; }
	void Mind::set_number_of_comfort(int value)
	{
		if (!SetCounterValue(3, value)) {
			return;
		}
		RegisterForUpdateChanceShock();
		RegisterForUpdateChanceCharmed();
		RegisterForUpdateChanceDepressed();
		RegisterForUpdateChanceInsecure();
	}

	// 14579
	int  Mind::number_of_insult() { return TRAINING_Counter[4]; }
	void Mind::set_number_of_insult(int value)
	{
		if (!SetCounterValue(4, value)) {
			return;
		}
		RegisterForUpdateChanceProud();
		RegisterForUpdateChanceSad();
		RegisterForUpdateChanceCrushed();
		RegisterForUpdateChanceShock();
		RegisterForUpdateChanceCharmed();
		RegisterForUpdateChanceJealous();
		RegisterForUpdateChanceDepressed();
	}

	// 14598
	int  Mind::number_of_flatter() { return TRAINING_Counter[5]; }
	void Mind::set_number_of_flatter(int value)
	{
		if (!SetCounterValue(5, value)) {
			return;
		}
		RegisterForUpdateChanceAshamed();
		RegisterForUpdateChanceShock();
		RegisterForUpdateChanceHappy();
		RegisterForUpdateChanceCharmed();
		RegisterForUpdateChanceInlove();
		SetLoveInterest();
	}

	// 14616
	int  Mind::number_of_threat() { return TRAINING_Counter[6]; }
	void Mind::set_number_of_threat(int value)
	{
		if (!SetCounterValue(6, value)) {
			return;
		}
		RegisterForUpdateChanceJealous();
	}

	// 14629
	int  Mind::number_of_promise() { return TRAINING_Counter[7]; }
	void Mind::set_number_of_promise(int value)
	{
		if (!SetCounterValue(7, value)) {
			return;
		}
		RegisterForUpdateChanceDepressed();
	}

	// 14642
	int  Mind::number_of_bondage() { return TRAINING_Counter[8]; }
	void Mind::set_number_of_bondage(int value)
	{
		if (!SetCounterValue(8, value)) {
			return;
		}
		RegisterForUpdateChanceShock();
		RegisterForUpdateChanceBroken();
		RegisterForUpdateChanceCharmed();
		RegisterForUpdateChanceInlove();
	}

	// 14658
	int  Mind::number_of_shame() { return TRAINING_Counter[9]; }
	void Mind::set_number_of_shame(int value)
	{
		if (!SetCounterValue(9, value)) {
			return;
		}
		RegisterForUpdateChanceProud();
		RegisterForUpdateChanceAshamed();
		RegisterForUpdateChanceShock();
		RegisterForUpdateChanceInlove();
	}

	// 14674
	int  Mind::number_of_drug() { return TRAINING_Counter[10]; }
	void Mind::set_number_of_drug(int value)
	{
		if (!SetCounterValue(10, value)) {
			return;
		}
		RegisterForUpdateChanceSad();
		RegisterForUpdateChanceShock();
		RegisterForUpdateChanceBroken();
		RegisterForUpdateChanceDepressed();
	}

	// 14690
	int  Mind::number_of_rape() { return TRAINING_Counter[11]; }
	void Mind::set_number_of_rape(int value)
	{
		if (!SetCounterValue(11, value)) {
			return;
		}
		RegisterForUpdateChanceProud();
		RegisterForUpdateChanceSad();
		RegisterForUpdateChanceCrushed();
		RegisterForUpdateChanceAshamed();
		RegisterForUpdateChanceShock();
		RegisterForUpdateChanceBroken();
		RegisterForUpdateChanceCharmed();
		RegisterForUpdateChanceInlove();
	}

	// 14710
	int  Mind::number_of_sex() { return TRAINING_Counter[12]; }
	void Mind::set_number_of_sex(int value)
	{
		if (!SetCounterValue(12, value)) {
			return;
		}
		RegisterForUpdateChanceShock();
		RegisterForUpdateChanceBroken();
		RegisterForUpdateChanceCharmed();
		RegisterForUpdateChanceInlove();
	}

	// 14726
	int  Mind::number_of_sexformoney() { return TRAINING_Counter[13]; }
	void Mind::set_number_of_sexformoney(int value)
	{
		if (!SetCounterValue(13, value)) {
			return;
		}
		RegisterForUpdateChanceSad();
		RegisterForUpdateChanceShock();
		RegisterForUpdateChanceBroken();
		RegisterForUpdateChanceInsecure();
	}

	// 14742
	int  Mind::number_of_sexwithothers() { return TRAINING_Counter[14]; }
	void Mind::set_number_of_sexwithothers(int value)
	{
		if (!SetCounterValue(14, value)) {
			return;
		}
		RegisterForUpdateChanceAshamed();
		RegisterForUpdateChanceShock();
		RegisterForUpdateChanceBroken();
		RegisterForUpdateChanceJealous();
	}

	// 14758
	int  Mind::number_of_orgasm() { return TRAINING_Counter[15]; }
	void Mind::set_number_of_orgasm(int value)
	{
		if (!SetCounterValue(15, value)) {
			return;
		}
		RegisterForUpdateChanceProud();
		RegisterForUpdateChanceAshamed();
		RegisterForUpdateChanceCharmed();
		RegisterForUpdateChanceInlove();
	}

	// 14774
	int  Mind::number_of_sexual_experiences() { return TRAINING_Counter[16]; }
	void Mind::set_number_of_sexual_experiences(int value)
	{
		if (!SetCounterValue(16, value)) {
			return;
		}
		RegisterForUpdateChanceAshamed();
		RegisterForUpdateChanceShock();
		RegisterForUpdateChanceBroken();
		RegisterForUpdateChanceCharmed();
		RegisterForUpdateChanceInlove();
	}

	// 14791
	int  Mind::number_of_kinktrigger() { return TRAINING_Counter[17]; }
	void Mind::set_number_of_kinktrigger(int value)
	{
		if (!SetCounterValue(17, value)) {
			return;
		}
		RegisterForUpdateChanceShock();
		RegisterForUpdateChanceBroken();
		RegisterForUpdateChanceCharmed();
		RegisterForUpdateChanceInlove();
	}

	// 14807
	int  Mind::number_of_chat_feelings() { return TRAINING_Counter[18]; }
	void Mind::set_number_of_chat_feelings(int value)
	{
		if (!SetCounterValue(18, value)) {
			return;
		}
		RegisterForUpdateChanceAshamed();
		RegisterForUpdateChanceShock();
		RegisterForUpdateChanceHappy();
		RegisterForUpdateChanceCharmed();
		RegisterForUpdateChanceInlove();
		RegisterForUpdateChanceDepressed();
		RegisterForUpdateChanceInsecure();
	}

	// 14826
	int  Mind::number_of_chat_personality() { return TRAINING_Counter[19]; }
	void Mind::set_number_of_chat_personality(int value)
	{
		if (!SetCounterValue(19, value)) {
			return;
		}
		RegisterForUpdateChanceProud();
		RegisterForUpdateChanceShock();
		RegisterForUpdateChanceHappy();
		RegisterForUpdateChanceCharmed();
		RegisterForUpdateChanceLoyal();
		RegisterForUpdateChanceInlove();
		RegisterForUpdateChanceJealous();
		RegisterForUpdateChanceInsecure();
	}

	// 14846
	int  Mind::number_of_shock() { return TRAINING_Counter[20]; }
	void Mind::set_number_of_shock(int value)
	{
		if (!SetCounterValue(20, value)) {
			return;
		}
		RegisterForUpdateChanceSad();
		RegisterForUpdateChanceCrushed();
		RegisterForUpdateChanceShock();
		RegisterForUpdateChanceBroken();
		RegisterForUpdateChanceInlove();
	}

	// 14863
	int  Mind::number_of_broken() { return TRAINING_Counter[21]; }
	void Mind::set_number_of_broken(int value)
	{
		if (!SetCounterValue(21, value)) {
			return;
		}
		RegisterForUpdateChanceShock();
		RegisterForUpdateChanceBroken();
		RegisterForUpdateChanceCharmed();
		RegisterForUpdateChanceLoyal();
		RegisterForUpdateChanceInlove();
	}

	// 14880
	int  Mind::number_of_brainwashed() { return TRAINING_Counter[22]; }
	void Mind::set_number_of_brainwashed(int value)
	{
		if (!SetCounterValue(22, value)) {
			return;
		}
		if (value == 1 && !is_initializing) {
			core_TrainSkillDeceiver(aa_GetCurrentTrainer(), 1.0f);
		}
		RegisterForUpdateChanceShock();
		RegisterForUpdateChanceBroken();
		RegisterForUpdateChanceCharmed();
		RegisterForUpdateChanceLoyal();
		RegisterForUpdateChanceInlove();
	}

	// 14900
	int  Mind::number_of_trainee() { return TRAINING_Counter[23]; }
	void Mind::set_number_of_trainee(int value)
	{
		if (!SetCounterValue(23, value)) {
			return;
		}
		RegisterForUpdateChanceHappy();
	}

	// 14913
	int  Mind::number_of_trainer() { return TRAINING_Counter[24]; }
	void Mind::set_number_of_trainer(int value)
	{
		if (!SetCounterValue(24, value)) {
			return;
		}
		RegisterForUpdateChanceHappy();
	}

	// 14926
	int  Mind::number_of_recruitedslavers() { return TRAINING_Counter[25]; }
	void Mind::set_number_of_recruitedslavers(int value)
	{
		if (!SetCounterValue(25, value)) {
			return;
		}
		RegisterForUpdateChanceHappy();
	}

	// 14939
	int  Mind::number_of_whoredslaves() { return TRAINING_Counter[26]; }
	void Mind::set_number_of_whoredslaves(int value)
	{
		if (!SetCounterValue(26, value)) {
			return;
		}
		RegisterForUpdateChanceHappy();
	}

	// 14952
	int  Mind::number_of_ransomedslaves() { return TRAINING_Counter[27]; }
	void Mind::set_number_of_ransomedslaves(int value)
	{
		if (!SetCounterValue(27, value)) {
			return;
		}
		RegisterForUpdateChanceHappy();
	}

	// 14965
	int  Mind::number_of_capturedslaves() { return TRAINING_Counter[28]; }
	void Mind::set_number_of_capturedslaves(int value)
	{
		if (!SetCounterValue(28, value)) {
			return;
		}
		RegisterForUpdateChanceHappy();
	}

	// 14978
	int  Mind::number_of_brokenslaves() { return TRAINING_Counter[29]; }
	void Mind::set_number_of_brokenslaves(int value)
	{
		if (!SetCounterValue(29, value)) {
			return;
		}
		RegisterForUpdateChanceHappy();
	}

	// 14991
	int  Mind::number_of_soldslaves() { return TRAINING_Counter[30]; }
	void Mind::set_number_of_soldslaves(int value)
	{
		if (!SetCounterValue(30, value)) {
			return;
		}
		RegisterForUpdateChanceHappy();
	}

	// 15004
	int  Mind::number_of_rapedslaves() { return TRAINING_Counter[31]; }
	void Mind::set_number_of_rapedslaves(int value)
	{
		if (!SetCounterValue(31, value)) {
			return;
		}
		RegisterForUpdateChanceHappy();
	}

	// 15017
	int  Mind::number_of_player_fling() { return TRAINING_Counter[32]; }
	void Mind::set_number_of_player_fling(int value)
	{
		if (!SetCounterValue(32, value)) {
			return;
		}
		RegisterForUpdateChanceJealous();
		RegisterForUpdateChanceDepressed();
		RegisterForUpdateChanceInsecure();
	}

	// 15032
	int  Mind::number_of_player_chat() { return TRAINING_Counter[33]; }
	void Mind::set_number_of_player_chat(int value)
	{
		if (!SetCounterValue(33, value)) {
			return;
		}
		RegisterForUpdateChanceJealous();
		RegisterForUpdateChanceDepressed();
		RegisterForUpdateChanceInsecure();
	}

	// 15047 (the script's MigrateCounters call in the getter and setter is not needed: the array always has 35 slots)
	int  Mind::number_of_boughtslaves() { return TRAINING_Counter[34]; }
	void Mind::set_number_of_boughtslaves(int value)
	{
		if (!SetCounterValue(34, value)) {
			return;
		}
		RegisterForUpdateChanceHappy();
	}

	// ============================================================================ main training values (15062-15243)

	// 15066 - global training value excluding sex and combat
	float Mind::total_training() { return total_training_; }
	void  Mind::set_total_training(float value)
	{
		if (total_training_ == value) {
			return;
		}
		total_training_ = value;
		// total >= 100: actor_alias.SendExternalEventS("TrainingComplete"): dropped
		RegisterForUpdateChanceBroken();
		RegisterForUpdateChanceRecoverFromBroken();
		RegisterForUpdateTrainingStatus();
	}

	// 15084
	float Mind::TotalTraining()
	{
		return (submission() + resignation() + humiliation() + fear_training() + anger_training() + respect_training()) / 6.0f;
	}

	// 15089
	float Mind::total_love_feelings() { return total_love_feelings_; }
	void  Mind::set_total_love_feelings(float value)
	{
		if (total_love_feelings_ == value) {
			return;
		}
		total_love_feelings_ = value;
		// total >= 100: SendExternalEventS("LoveComplete"): dropped
		RegisterForUpdateChanceInlove();
		RegisterForUpdateChanceCharmed();
		RegisterForUpdateTrainingStatus();
	}

	// 15107
	float Mind::TotalLoveFeelings() { return (love_admiration() + love_desire() + love_fascination()) / 3.0f; }

	// 15112
	float Mind::total_loyal_feelings() { return total_loyal_feelings_; }
	void  Mind::set_total_loyal_feelings(float value)
	{
		if (total_loyal_feelings_ == value) {
			return;
		}
		total_loyal_feelings_ = value;
		// total >= 100: SendExternalEventS("LoyalComplete"): dropped
		RegisterForUpdateChanceLoyal();
		RegisterForUpdateChanceInlove();
		RegisterForUpdateTrainingStatus();
	}

	// 15130
	float Mind::TotalLoyalFeelings() { return (loyal_absolution() + loyal_devotion() + loyal_worship()) / 3.0f; }

	// 15136
	void Mind::DisplaySkillMessage(std::string the_skill, float skill_before, float skill_after)
	{
		if (skill_before >= skill_after || skill_after < 1.0f) {
			return;
		}
		std::string the_name1;
		std::string the_name2;
		if (is_player_actor()) {
			if (!player_playerSkillsMessageToggle()) {
				return;
			}
			the_name1 = "You're";
			the_name2 = "You've";
		} else {
			if (!core_bool("actorSkillsMessageToggle")) {
				return;
			}
			the_name1 = name + " " + actorBeVerb;
			the_name2 = name + " " + actorHaveVerb;
		}
		if (skill_before < 100.0f && skill_after >= 100.0f) {
			SendNotification(the_name1 + " now a master " + the_skill + "!");
		} else if (skill_before < 90.0f && skill_after >= 90.0f) {
			// DoM bug, fixed: the 90% step said "60%"
			SendNotification(the_name2 + " reached 90% in " + the_skill + " skill. " + name + " " + actorBeVerb + " the absolute " + title + "!");
		} else if (skill_before < 80.0f && skill_after >= 80.0f) {
			SendNotification(the_name2 + " reached 80% in " + the_skill + " skill. " + name + " " + actorBeVerb + " doing a fantastic job.");
		} else if (skill_before < 70.0f && skill_after >= 70.0f) {
			SendNotification(the_name2 + " reached 70% in " + the_skill + " skill. " + name + " " + actorBeVerb + " nailing it.");
		} else if (skill_before < 60.0f && skill_after >= 60.0f) {
			SendNotification(the_name2 + " reached 60% in " + the_skill + " skill. " + name + " " + actorHaveVerb + " earn the title, " + title + "!");
		} else if (skill_before < 50.0f && skill_after >= 50.0f) {
			SendNotification(the_name2 + " reached 50% in " + the_skill + " skill. Way to show them who is the " + title + "!");
		} else if (skill_before < 40.0f && skill_after >= 40.0f) {
			SendNotification(the_name2 + " reached 40% in " + the_skill + " skill. Everything will be easier soon.");
		} else if (skill_before < 30.0f && skill_after >= 30.0f) {
			SendNotification(the_name2 + " reached 30% in " + the_skill + " skill. " + actorPossessive + " hard work is paying off.");
		} else if (skill_before < 20.0f && skill_after >= 20.0f) {
			SendNotification(the_name2 + " reached 20% in " + the_skill + " skill. Keep at it, " + name + " " + actorBeVerb + " almost there.");
		} else if (skill_before < 10.0f && skill_after >= 10.0f) {
			SendNotification(the_name2 + " reached 10% in " + the_skill + " skill. " + name + " " + actorBeVerb + " on the right track.");
		} else if (skill_before < 5.0f && skill_after >= 5.0f) {
			SendNotification(the_name2 + " reached 5% in " + the_skill + " skill. " + name + " starts to get it now.");
		} else if (skill_before < 1.0f && skill_after >= 1.0f) {
			SendNotification(the_name2 + " reached 1% in " + the_skill + " skill. It's a start.");
		}
	}

	// 15182
	void Mind::DisplayTrainingMessage(std::string the_skill, float skill_before, float skill_after)
	{
		if (skill_before >= skill_after || skill_after < 1.0f) {
			return;
		}
		std::string the_name1;
		std::string the_name2;
		if (is_player_actor()) {
			if (!player_playerTrainingMessageDisplay()) {
				return;
			}
			the_name1 = "You're";
			the_name2 = "You've";
		} else {
			if (!core_bool("actorTrainingMessageToggle")) {
				return;
			}
			the_name1 = name + " " + actorBeVerb;
			the_name2 = name + " " + actorHaveVerb;
		}
		if (skill_before < 100.0f && skill_after >= 100.0f) {
			SendNotification(the_name1 + " now fully trained in " + the_skill + "! " + name + " " + actorBeVerb + " now the perfect slave.");
		} else if (skill_before < 90.0f && skill_after >= 90.0f) {
			SendNotification(the_name2 + " reached 90% in " + the_skill + " training. " + name + " " + actorBeVerb + " now a good slave.");
		} else if (skill_before < 80.0f && skill_after >= 80.0f) {
			SendNotification(the_name2 + " reached 80% in " + the_skill + " training. " + name + " " + actorBeVerb + " becoming remarkably obedient.");
		} else if (skill_before < 70.0f && skill_after >= 70.0f) {
			SendNotification(the_name2 + " reached 70% in " + the_skill + " training. " + name + " " + actorHaveVerb + " accepted " + actorPossessive + " slave status.");
		} else if (skill_before < 60.0f && skill_after >= 60.0f) {
			SendNotification(the_name2 + " reached 60% in " + the_skill + " training. " + name + " " + actorBeVerb + " becoming more and more obedient.");
		} else if (skill_before < 50.0f && skill_after >= 50.0f) {
			SendNotification(the_name2 + " reached 50% in " + the_skill + " training. Halfway there, " + actorPossessive + " head is starting to turn.");
		} else if (skill_before < 40.0f && skill_after >= 40.0f) {
			SendNotification(the_name2 + " reached 40% in " + the_skill + " training. " + name + " " + actorBeVerb + " beginning to feel more obedient.");
		} else if (skill_before < 30.0f && skill_after >= 30.0f) {
			SendNotification(the_name2 + " reached 30% in " + the_skill + " training. " + name + " starts to accept " + actorPossessive + " fate.");
		} else if (skill_before < 20.0f && skill_after >= 20.0f) {
			SendNotification(the_name2 + " reached 20% in " + the_skill + " training. " + actorPossessive + " perseverance is paying off.");
		} else if (skill_before < 10.0f && skill_after >= 10.0f) {
			SendNotification(the_name2 + " reached 10% in " + the_skill + " training. Slowly but surely, " + name + " " + actorBeVerb + " getting there.");
		} else if (skill_before < 5.0f && skill_after >= 5.0f) {
			SendNotification(the_name2 + " reached 5% in " + the_skill + " training. " + name + " " + actorBeVerb + " starting to get the hang of it.");
		} else if (skill_before < 1.0f && skill_after >= 1.0f) {
			SendNotification(the_name2 + " reached 1% in " + the_skill + " training. It takes time to accept ones fate.");
		}
	}

	// 15230 - special slaver modifier
	float Mind::GetSkillsDisciplineModifier(float amount)
	{
		if (IsDevoted()) {
			return amount;  // devoted slaves and slavers get the highest modifier and no effect from discipline modifier
		}
		if (!is_slave()) {
			return amount * 5.0f / (10.0f - MOD_Discipline());  // divided by 1.0 to 2.0 for slavers
		}
		if (IsObedient()) {
			return amount * 4.0f / (10.0f - MOD_Discipline());  // divided by 1.5 to 2.5 for broken slaves
		}
		return amount * 2.0f / (10.0f - MOD_Discipline());  // divided by 2.5 to 5.0 for fresh slaves
	}

	// ====================================================================================== untraining (15243)

	// 15245
	void Mind::IncreaseAnger(float base_amount)
	{
		if (IsDevoted()) {
			return;
		}
		if (anger_training() > 0.0f && anger_training() < 100.0f) {
			const float multiplier = 0.1f + (0.9f * (1.0f - (anger_training() / 100.0f)));
			set_anger_training(anger_training() - (multiplier * MOD_Resentment() * base_amount * 0.25f));
		}
	}

	// 15255
	void Mind::IncreaseAngerForFriend(float base_amount)
	{
		if (IsDevoted()) {
			return;
		}
		if (anger_training() > 0.0f && anger_training() < 100.0f) {
			const float multiplier = 0.1f + (0.9f * (1.0f - (anger_training() / 100.0f)));
			set_anger_training(anger_training() - (multiplier * MOD_Empathy() * base_amount * 0.25f));
		}
	}

	// 15265
	void Mind::IncreaseAngerForGreed(float base_amount)
	{
		if (IsDevoted()) {
			return;
		}
		if (anger_training() > 0.0f && anger_training() < 100.0f) {
			const float multiplier = 0.5f + (0.5f * (1.0f - (anger_training() / 100.0f)));
			set_anger_training(anger_training() - (multiplier * MOD_Greed() * base_amount * 0.25f));
		}
	}

	// ======================================================================== training by reason (15275-15827)

	// 15277 - train pose and submission (through bondage) for worn devices
	void Mind::TrainForWornDevice(float severity, int ireason)
	{
		if (severity <= 0.0f) {
			return;
		}
		// Fill up efficiencies to avoid calling twice the same functions
		float eff_bondage = 0.0f;
		float eff_pose = 0.0f;
		if (aa_has_dwarven_device()) {
			eff_bondage = 0.35f;
			eff_pose = 0.25f;
		} else if (aa_has_petsuit() || aa_has_straitjacket()) {
			eff_bondage = 0.3f;
			eff_pose = 0.2f;
		} else if (aa_has_armbinder() || aa_has_yoke()) {
			if (aa_has_disablekick()) {
				eff_bondage = 0.25f;
				eff_pose = 0.15f;
			} else {
				eff_bondage = 0.2f;
				eff_pose = 0.1f;
			}
		}
		if (aa_has_mouth_gag()) {
			eff_bondage += 0.1f;
		}
		if (ireason == 14) {  // "didnt fight"
			if (aa_has_petsuit()) {
				TrainCombat(severity * 0.25f);
				TrainVaginal(severity * 0.1f);
				TrainAnal(severity * 0.1f);
				eff_pose += 0.1f;
			} else if (aa_has_straitjacket() && aa_has_disablekick()) {
				TrainCombat(severity * 0.2f);
				eff_pose += 0.05f;
			} else if (aa_has_armbinder() || aa_has_yoke()) {
				if (aa_has_disablekick()) {
					TrainCombat(severity * 0.15f);
				} else {
					TrainCombat(severity * 0.10f);
				}
			} else if (aa_has_straitjacket()) {
				TrainCombat(severity * 0.05f);
			}
		}
		if (aa_has_plug_vaginal()) {
			TrainVaginal(severity * 0.25f);
		}
		if (aa_has_plug_anal()) {
			TrainAnal(severity * 0.25f);
		}
		const float amount_bondage = severity * eff_bondage;
		if (amount_bondage > 0.0f) {
			TrainForBondage(amount_bondage);
		}
		const float amount_pose = severity * eff_pose;
		if (amount_pose > 0.0f) {
			TrainPose(amount_pose);
		}
	}

	// 15342
	float Mind::GetModifierByName(std::string the_mod)
	{
		int idx = gen_GetFacetIndexByName(the_mod);
		if (idx >= 0 && idx < static_cast<int>(HEXACO_Facets.size())) {
			return HEXACO_Facets[static_cast<std::size_t>(idx)];
		}
		idx = gen_GetInverseFacetIndexByName(the_mod);
		if (idx >= 0 && idx < static_cast<int>(HEXACO_InverseFacets.size())) {
			return HEXACO_InverseFacets[static_cast<std::size_t>(idx)];
		}
		LogInfo("GetModifierByName: " + name + " WARNING FACET NOT FOUND! " + the_mod + "=" + "0.5");
		return 0.5f;
	}

	// 15355
	float Mind::GetTrainingByName(std::string the_stat)
	{
		if (Same(the_stat, "submission")) {
			return submission();
		} else if (Same(the_stat, "fear")) {
			return fear_training();
		} else if (Same(the_stat, "humiliation")) {
			return humiliation();
		} else if (Same(the_stat, "anger")) {
			return anger_training();
		} else if (Same(the_stat, "resignation")) {
			return resignation();
		} else if (Same(the_stat, "respect")) {
			return respect_training();
		} else if (Same(the_stat, "oral")) {
			return oral_training();
		} else if (Same(the_stat, "vaginal")) {
			return vaginal_training();
		} else if (Same(the_stat, "anal")) {
			return anal_training();
		} else if (Same(the_stat, "pose")) {
			return pose_training();
		} else if (Same(the_stat, "combat")) {
			return combat_training();
		} else if (Same(the_stat, "house")) {
			return house_training();
		} else if (Same(the_stat, "work")) {
			return work_training();
		} else if (Same(the_stat, "enforcer")) {
			return skill_enforcer();
		} else if (Same(the_stat, "persuader")) {
			return skill_persuader();
		} else if (Same(the_stat, "depraver")) {
			return skill_depraver();
		} else if (Same(the_stat, "predator")) {
			return skill_predator();
		} else if (Same(the_stat, "slaver")) {
			return skill_slaver();
		} else if (Same(the_stat, "deceiver")) {
			return skill_deceiver();
		}
		return -1.0f;
	}

	// 15398
	bool Mind::TrainFromArrays(float severity, std::string mod_arousal, const std::vector<std::string>& mod_stats, const std::vector<float>& mod_values)
	{
		if (mod_stats.empty()) {  // Papyrus "!mod_stats": a None array
			LogTrace("TrainFromArrays: ERROR could not find stats");
			return false;
		}
		bool      all_good = true;
		const int n = static_cast<int>(mod_stats.size());
		float     mod = 0.01f;
		for (int i = 0; i < n; ++i) {
			if (!mod_values.empty() && i < static_cast<int>(mod_values.size())) {
				mod = mod_values[static_cast<std::size_t>(i)];
			}
			const std::string& the_stat = mod_stats[static_cast<std::size_t>(i)];
			if (Same(the_stat, "submission")) {
				TrainSubmission(severity * mod);
			} else if (Same(the_stat, "fear")) {
				TrainFear(severity * mod);
			} else if (Same(the_stat, "humiliation")) {
				TrainHumiliation(severity * mod);
			} else if (Same(the_stat, "anger")) {
				TrainAnger(severity * mod);
			} else if (Same(the_stat, "resignation")) {
				TrainResignation(severity * mod);
			} else if (Same(the_stat, "respect")) {
				TrainRespect(severity * mod);
			} else if (Same(the_stat, "oral")) {
				TrainOral(severity * mod);
			} else if (Same(the_stat, "vaginal")) {
				TrainVaginal(severity * mod);
			} else if (Same(the_stat, "anal")) {
				TrainAnal(severity * mod);
			} else if (Same(the_stat, "pose")) {
				TrainPose(severity * mod);
			} else if (Same(the_stat, "combat")) {
				TrainCombat(severity * mod);
			} else if (Same(the_stat, "house")) {
				TrainHouse(severity * mod);
			} else if (Same(the_stat, "work")) {
				TrainWork(severity * mod);
			} else if (Same(the_stat, "bondage")) {
				TrainForBondage(severity * mod);
			} else if (Same(the_stat, "discipline")) {
				TrainForDiscipline(severity * mod);
			} else if (Same(the_stat, "greed")) {
				TrainForGreed(severity * mod);
			} else if (Same(the_stat, "enforcer")) {
				TrainSkillEnforcer(severity * mod);
			} else if (Same(the_stat, "persuader")) {
				TrainSkillPersuader(severity * mod);
			} else if (Same(the_stat, "depraver")) {
				TrainSkillDepraver(severity * mod);
			} else if (Same(the_stat, "predator")) {
				TrainSkillPredator(severity * mod);
			} else if (Same(the_stat, "slaver")) {
				TrainSkillSlaver(severity * mod);
			} else if (Same(the_stat, "deceiver")) {
				TrainSkillDeceiver(severity * mod);
			} else if (Same(the_stat, "arousal")) {
				const float the_mod = GetModifierByName(mod_arousal);
				if (the_mod >= 0.0f) {
					IncreaseArousal(mod * 100.0f, the_mod);
				} else {
					all_good = false;
					LogTrace("TrainFromArrays: ERROR could not find modifier " + mod_arousal);
				}
			} else {
				all_good = false;
				LogTrace("TrainFromArrays: ERROR could not find stat " + the_stat);
			}
		}
		return all_good;
	}

	// 15475
	void Mind::TrainForReason(float severity, int reason)
	{
		if (severity <= 0.0f) {
			return;
		}
		if (force_crying_as_punishment_reason && reason == 4) {  // "crying"
			force_crying_as_punishment_reason = false;
		}
		bool broken = false;
		if (IsObedient()) {
			broken = true;
		} else if (RandomFloat() * 2.0f + 0.5f < MOD_SumAll()) {
			broken = true;
		}
		if (broken && reason <= 0) {  // "no reason"
			if (is_slave()) {
				if (aa_is_trainer()) {
					reason = 40;  // "being a useless trainer"
				} else {
					reason = 9;  // "being a bad slave"
				}
			} else {
				reason = 39;  // "being a worthless slaver"
			}
		}
		if (reason == 9 && !is_slave()) {
			reason = 40;  // "being a useless trainer"
		} else if (reason == 39 && is_slave()) {
			reason = 40;  // "being a useless trainer"
		}
		// Additional behaviour corrections
		if (reason == 13 && should_be_respectful() && !was_respectful()) {  // "being disrespectful"
			set_was_respectful(true);
		} else if (reason == 32 && should_walk_on_four() && !is_walking_on_four()) {  // "not walking on four"
			set_is_walking_on_four(true);
		} else if (reason == 5 && should_be_silent() && !was_silent) {  // "talking"
			was_silent = true;
		}
		// Get punishment consequences from JSON
		const std::string              mod_check = core_GetJSONPunishmentTrainingCheckByIndex(reason);
		const std::string              mod_arousal = core_GetJSONPunishmentArousalModifierByIndex(reason);
		const std::vector<std::string> mod_stats = core_GetJSONPunishmentTrainingStatsByIndex(reason);
		const std::vector<float>       mod_values = core_GetJSONPunishmentTrainingValuesByIndex(reason);
		bool                           is_obedient;
		if (mod_check.empty()) {
			is_obedient = true;
		} else {
			const float xcheck = GetTrainingByName(mod_check);
			if (xcheck < 0.0f) {
				LogTrace(std::format("TrainForReason: ERROR could not find stat to check for reason {}", reason));
				is_obedient = broken;
			} else if (broken || RandomFloat() < xcheck / 100.0f) {  // DoM bug, fixed: DoM rolled 0-1 against a 0-100 training
				is_obedient = true;
			} else {
				is_obedient = false;
			}
		}
		if (is_obedient) {
			const bool is_success = TrainFromArrays(severity, mod_arousal, mod_stats, mod_values);
			if (!is_success) {
				LogTrace(std::format("TrainForReason: ERROR could not train for reason {}", reason));
			}
		} else {
			anger_factor += severity / 10.0f;
		}
		const int n = core_GetJSONNumberOfPunishmentReasons();
		if (reason <= 0) {  // "no reason"
			anger_factor += severity * 0.05f;
			if (broken || RandomFloat() < respect_training() / 100.0f) {  // DoM bug, fixed: DoM rolled 0-1 against a 0-100 training
				TrainSubmission(severity * 0.05f);
				TrainHumiliation(severity * 0.05f);
				TrainRespect(severity * 0.05f);
				TrainAnger(severity * 0.05f);
			}
		} else if (reason >= n) {
			SendNotification("Confusing " + GetMoodNameThirdPerson() + name + " UNREGISTERED REASON = " + std::to_string(reason) + " " +
							 core_GetJSONPunishmentReasonNameByIndex(reason, actorSex));
			TrainResignation(severity * 0.05f);
		}
		if (anger_factor > 0.0f) {
			MakeAngryFor(anger_factor);
			anger_factor = 0.0f;
		}
	}

	// 15567
	void Mind::TrainForKink(float amount, int ikink)
	{
		const float severity = amount * 20.0f * core_num("train_speed_kink");
		if (severity <= 0.0f) {
			return;
		}
		LogTrace(std::format("TrainForKink reason={} severity={}", ikink, severity));
		// Get kink consequences from JSON
		const std::string              mod_arousal = core_GetJSONKinkArousalModifierByIndex(ikink);
		const std::vector<std::string> mod_stats = core_GetJSONKinkTrainingStatsByIndex(ikink);
		const std::vector<float>       mod_values = core_GetJSONKinkTrainingValuesByIndex(ikink);
		const bool                     is_success = TrainFromArrays(severity, mod_arousal, mod_stats, mod_values);
		if (!is_success) {
			LogTrace(std::format("TrainForKink: ERROR could not train for kink {}", ikink));
		}
		const int n = core_GetJSONNumberOfKinkReasons();
		if (ikink <= 0 || ikink >= n) {  // "no kink"
			SendNotification("Confusing " + GetMoodNameThirdPerson() + name + " UNREGISTERED KINK = " + std::to_string(ikink) + " " +
							 core_GetJSONKinkReasonNameByIndex(ikink, actorSex));
			TrainResignation(severity * 0.05f);
		}
	}

	// 15589
	void Mind::TrainForPromiseOnEnd()
	{
		if (Same(promiseOath, "money")) {
			if (promise_kept() > 0) {  // Slave got more gifts
				aa_ChooseAnswer("KeptPromise");
				MakeFlatteredForGreed(5.0f);
			} else {  // Slave got no gifts or gifts were taken from slave
				aa_ChooseAnswer("FailedPromise");
				float amount = 1.0f - static_cast<float>(promise_kept());
				if (amount < 5.0f) {
					amount = 5.0f;
				} else if (amount > 25.0f) {
					amount = 25.0f;
				}
				MakeAngryForTaken(amount);
			}
		} else if (Same(promiseOath, "freedom")) {
			// there is no way this promise was kept...
			aa_ChooseAnswer("FailedPromise");
			TrainResignation(5.0f);
			MakeAngryFor(5.0f);
		} else if (Same(promiseOath, "to be gentle")) {
			if (promise_kept() > 0) {  // Praise/scold punishment was used
				aa_ChooseAnswer("KeptPromise");
				float elapsed_time = GetCurrentGameTime() - promiseTimer;
				if (elapsed_time > 5.0f) {  // maximum 5 days have passed
					elapsed_time = 5.0f;
				}
				TrainRespect(2.5f * elapsed_time);
			} else if (promise_kept() < 0) {  // Pain/rape punishment was used
				aa_ChooseAnswer("FailedPromise");
				MakeAngryFor(5.0f);
			} else {  // No punishment or praising
				const float elapsed_time = GetCurrentGameTime() - promiseTimer;
				if (elapsed_time > 2.0f) {  // at least two days have passed
					aa_ChooseAnswer("KeptPromise");
					TrainRespect(2.0f);
				}
			}
		} else if (Same(promiseOath, "rapture")) {
			if (promise_kept() != 0) {  // orgasm was reached
				aa_ChooseAnswer("KeptPromise");
				TrainHumiliation(5.0f);
			} else {
				aa_ChooseAnswer("FailedPromise");
			}
		} else if (Same(promiseOath, "to be sacrificed")) {
			if (promise_kept() != 0) {  // actor should be dead by now...
				aa_ChooseAnswer("KeptPromise");
				TrainFear(30.0f);
				MakeAngryFor(20.0f);
			} else {  // sacrifice was canceled!
				aa_ChooseAnswer("FailedPromise");
				TrainFear(5.0f);
				MakeAngryFor(5.0f);
			}
		} else if (Same(promiseOath, "pain")) {
			if (promise_kept() != 0) {  // Pain/rape punishment was used
				aa_ChooseAnswer("KeptPromise");
				TrainSubmission(5.0f);
			} else {
				aa_ChooseAnswer("FailedPromise");
				MakeAngryFor(5.0f);
			}
		}
	}

	// 15657-15711: the victim parameter is not used by the script either
	void Mind::TrainForBrokenSlave(RE::Actor*, float amount)  // 15657
	{
		if (!is_slave()) {
			TrainSkillEnforcer(amount);
		} else {
			TrainSubmission(amount);
		}
		set_number_of_brokenslaves(number_of_brokenslaves() + 1);
	}

	void Mind::TrainForRecruitedSlaver(RE::Actor*, float amount)  // 15666
	{
		if (!is_slave()) {
			TrainSkillPersuader(amount);
		} else {
			TrainFear(amount);
		}
		set_number_of_recruitedslavers(number_of_recruitedslavers() + 1);
	}

	void Mind::TrainForWhoredSlave(RE::Actor*, float amount)  // 15675
	{
		if (!is_slave()) {
			TrainSkillDepraver(amount);
		} else {
			TrainHumiliation(amount);
		}
		set_number_of_whoredslaves(number_of_whoredslaves() + 1);
	}

	void Mind::TrainForCapturedSlave(RE::Actor*, float amount)  // 15684
	{
		if (!is_slave()) {
			TrainSkillPredator(amount);
		} else {
			TrainAnger(amount);
		}
		set_number_of_capturedslaves(number_of_capturedslaves() + 1);
	}

	void Mind::TrainForSoldSlave(RE::Actor*, float amount)  // 15693
	{
		if (!is_slave()) {
			TrainSkillSlaver(amount);
		} else {
			TrainResignation(amount);
		}
		set_number_of_soldslaves(number_of_soldslaves() + 1);
	}

	void Mind::TrainForBoughtSlave(RE::Actor*, float amount)  // 15702
	{
		if (!is_slave()) {
			TrainSkillSlaver(amount);
		} else {
			TrainSubmission(amount);
		}
		set_number_of_boughtslaves(number_of_boughtslaves() + 1);
	}

	void Mind::TrainForRansomedSlave(RE::Actor*, float amount)  // 15711
	{
		if (!is_slave()) {
			TrainSkillDeceiver(amount);
		} else {
			TrainRespect(amount);
		}
		set_number_of_ransomedslaves(number_of_ransomedslaves() + 1);
	}

	// 15720
	void Mind::TrainForFriend(float amount, int reason, std::string type, std::string friend_name, std::string rel)
	{
		LogTrace(std::format("TrainForFriend reason={} type={} rel={}", reason, type, rel));
		const auto said = [&](std::string_view a_how) {  // "<name> is <angered|saddened|impressed> by <her> <rel> <friend>'s punishment"
			return name + " is " + std::string(a_how) + " by " + actorPossessive + " " + rel + " " + friend_name + "'s punishment";
		};
		if (Same(type, "scold")) {
			amount *= 0.5f;
		} else if (!is_slave()) {
			SendNotificationFriends(name + " approves of " + actorPossessive + " " + rel + " " + friend_name + "'s punishment");
		} else if (reason <= 0) {
			if (MakeAngryForFriend(amount * 0.5f)) {
				SendNotificationFriends(said("angered"));
			} else if (MakeSadForFriend(amount * 0.5f)) {
				SendNotificationFriends(said("saddened"));
			} else {
				SendNotificationFriends(said("impressed"));
			}
		} else if (IsAngry()) {
			if (MakeAngryForFriend(amount * 0.25f)) {
				SendNotificationFriends(said("angered"));
			}
		} else if (MakeSadForFriend(amount * 0.25f)) {
			SendNotificationFriends(said("saddened"));
		} else {
			SendNotificationFriends(said("impressed"));
		}
		TrainForReason(amount, reason);
		float multiplier = 0.0f;  // Papyrus default: "sex" and "rape" leave it at 0
		if (Same(type, "pain")) {
			multiplier = 0.5f;
		} else if (Same(type, "sex")) {
			IncreaseArousal(5.0f, MOD_Naivety());
		} else if (Same(type, "rape")) {
			IncreaseArousal(5.0f, MOD_Naivety());
		} else if (Same(type, "public humiliation")) {
			multiplier = 1.0f;
		} else {
			multiplier = 0.25f;
		}
		if (RandomFloat() < MOD_Fearfulness() * multiplier) {
			MakeAfraidFor(amount);
		} else if (RandomFloat() < MOD_Prudence() * multiplier) {
			MakeSadFor(amount);
		} else if (RandomFloat() < MOD_Resentment() * multiplier) {
			MakeAngryFor(amount);
		}
	}

	// 15769
	void Mind::TrainForLeash(float base_amount)
	{
		TrainSubmission(base_amount * MOD_Panic() * 0.20f);
		TrainFear(base_amount * MOD_Panic() * 0.15f);
		TrainResignation(base_amount * MOD_Panic() * 0.25f);
	}

	// 15775
	void Mind::TrainForfreedom(float base_amount)
	{
		TrainAnger(base_amount * MOD_Modesty() * 0.20f);
		TrainRespect(base_amount * MOD_Modesty() * 0.15f);
		TrainResignation(base_amount * MOD_Modesty() * 0.25f);
	}

	// 15782
	void Mind::TrainForGreed(float base_amount)
	{
		TrainAnger(base_amount * MOD_Greed() * 0.25f);
		TrainRespect(base_amount * MOD_Greed() * 0.20f);
		TrainSubmission(base_amount * MOD_Greed() * 0.15f);
	}

	// 15789
	void Mind::TrainForBondage(float base_amount)
	{
		TrainSubmission(base_amount * MOD_Flexibility() * 0.25f);
		TrainPose(base_amount * MOD_Authority() * 0.20f);
		TrainAnger(base_amount * MOD_Flexibility() * 0.15f);
	}

	// 15795
	void Mind::TrainForDiscipline(float base_amount)
	{
		TrainSubmission(base_amount * MOD_Discipline() * 0.25f);
		TrainRespect(base_amount * MOD_Authority() * 0.20f);
		TrainResignation(base_amount * MOD_Discipline() * 0.15f);
	}

	// 15801
	void Mind::TrainAll(float amount)
	{
		TrainSubmission(amount);
		TrainResignation(amount);
		TrainHumiliation(amount);
		TrainFear(amount);
		TrainRespect(amount);
		TrainAnger(amount);
		TrainVaginal(amount);
		TrainAnal(amount);
		TrainOral(amount);
		TrainPose(amount);
		TrainHouse(amount);
		TrainWork(amount);
		TrainCombat(amount);
		set_number_of_shock(number_of_shock() + 1);
		set_number_of_praise(number_of_praise() + 10);
		set_number_of_pain(number_of_pain() + 10);
		set_number_of_toldoff(number_of_toldoff() + 10);
		IncreaseArousal(amount, MOD_SocialBoldness());
	}

	// ======================================================================= individual training (15827-15933)

	// 15829
	void Mind::TrainAllTrainer()
	{
		TrainSkillPersuader(1.0f);
		TrainSkillEnforcer(1.0f);
		TrainSkillDepraver(1.0f);
		TrainSkillPredator(1.0f);
		set_number_of_trainee(number_of_trainee() + 1);
		SetNextPraiseReasonSilent(41);    // "being a good trainer"
		CheckAndRegisterKink(101, 1.0f);  // punishing slaves
		SetNextPraiseReasonSilent(51);    // "being a good sex trainer"
		CheckAndRegisterKink(102, 1.0f);  // training sex slaves
		if (core_bool("staticTraitsMode")) {
			return;
		}
		float xt = (100.0f - PRISM_Wilfulness()) * HEXACO_Conscientiousness() / 300.0f;
		if (xt < 1.0f) {
			xt = 1.0f;
		}
		// -submi -honest +bold -open
		xt *= 5.0f / (static_cast<float>(number_of_trainee()) + 5.0f);  // less efficient after a few trainees
		set_HEXACO_Honesty(HEXACO_Honesty() - RandomFloat(0.0f, xt));
		set_HEXACO_eXtraversion(HEXACO_eXtraversion() + RandomFloat(0.0f, xt));
		set_PRISM_Submissivity(PRISM_Submissivity() - RandomFloat(0.0f, xt));
		set_PRISM_Sensuality(PRISM_Sensuality() + RandomFloat(0.0f, xt) / 2.0f);
		set_PRISM_Boldness(PRISM_Boldness() + RandomFloat(0.0f, xt) / 2.0f);
	}

	// 15858
	void Mind::TrainTrainer()
	{
		TrainSkillPersuader(1.0f);
		TrainSkillEnforcer(1.0f);
		set_number_of_trainee(number_of_trainee() + 1);
		SetNextPraiseReasonSilent(41);    // "being a good trainer"
		CheckAndRegisterKink(101, 1.0f);  // punishing slaves
		if (core_bool("staticTraitsMode")) {
			return;
		}
		float xt = (100.0f - PRISM_Wilfulness()) * HEXACO_Conscientiousness() / 300.0f;
		if (xt < 1.0f) {
			xt = 1.0f;
		}
		xt *= 5.0f / (static_cast<float>(number_of_trainee()) + 5.0f);  // less efficient after a few trainees
		set_HEXACO_Honesty(HEXACO_Honesty() - RandomFloat(0.0f, xt));
		set_HEXACO_eXtraversion(HEXACO_eXtraversion() + RandomFloat(0.0f, xt));
		set_PRISM_Submissivity(PRISM_Submissivity() - RandomFloat(0.0f, xt));
		set_PRISM_Sensuality(PRISM_Sensuality() + RandomFloat(0.0f, xt) / 2.0f);
		set_PRISM_Boldness(PRISM_Boldness() + RandomFloat(0.0f, xt) / 2.0f);
	}

	// 15883
	void Mind::TrainSexTrainer()
	{
		TrainSkillDepraver(1.0f);
		TrainSkillPredator(1.0f);
		set_number_of_trainee(number_of_trainee() + 1);
		SetNextPraiseReasonSilent(51);    // "being a good sex trainer"
		CheckAndRegisterKink(102, 1.0f);  // training sex slaves
		if (core_bool("staticTraitsMode")) {
			return;
		}
		float xt = (100.0f - PRISM_Wilfulness()) * HEXACO_Conscientiousness() / 300.0f;
		if (xt < 1.0f) {
			xt = 1.0f;
		}
		xt *= 5.0f / (static_cast<float>(number_of_trainee()) + 5.0f);  // less efficient after a few trainees
		set_HEXACO_Honesty(HEXACO_Honesty() - RandomFloat(0.0f, xt));
		set_HEXACO_eXtraversion(HEXACO_eXtraversion() + RandomFloat(0.0f, xt));
		set_PRISM_Submissivity(PRISM_Submissivity() - RandomFloat(0.0f, xt));
		set_PRISM_Sensuality(PRISM_Sensuality() + RandomFloat(0.0f, xt) / 2.0f);
		set_PRISM_Boldness(PRISM_Boldness() + RandomFloat(0.0f, xt) / 2.0f);
	}

	// 15908
	void Mind::TrainHouseMistress()
	{
		TrainSkillSlaver(1.0f);
		SetNextPraiseReasonSilent(42);    // "being a good housemistress"
		CheckAndRegisterKink(107, 1.0f);  // "managing slaves"
		TrainSkillDeceiver(1.0f);
		set_number_of_trainer(number_of_trainer() + 1);
		if (core_bool("staticTraitsMode")) {
			return;
		}
		float xt = (100.0f - PRISM_Wilfulness()) * HEXACO_Conscientiousness() / 600.0f;
		if (xt < 1.0f) {
			xt = 1.0f;
		}
		xt *= 5.0f / (static_cast<float>(number_of_trainer()) + 5.0f);  // less efficient after a few trainer successes
		set_HEXACO_Honesty(HEXACO_Honesty() - RandomFloat(0.0f, xt));
		set_HEXACO_eXtraversion(HEXACO_eXtraversion() + RandomFloat(0.0f, xt) / 2.0f);
		set_HEXACO_Openness(HEXACO_Openness() - RandomFloat(0.0f, xt) / 2.0f);
		set_PRISM_Toughness(PRISM_Toughness() + RandomFloat(0.0f, xt));
		set_PRISM_Smartness(PRISM_Smartness() + RandomFloat(0.0f, xt));
	}
}
