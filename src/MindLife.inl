// Extra members of Mind for MindLife.cpp (included inside struct Mind in MindState.h): DOM_Mind 8.5.6f memories
// (2838-3287), drinking (11741-12128), combat and health (15933-16331), life style orders (16331-16894), kinks
// (17654-18464), poses by personality (18464-18631) and the trait helpers of 9759-10013.

// ----- state (co-save 'MIND' v3) ---------------------------------------------------------------------------------
// memories (2849-2992): not here - the one store is the diary's (DiaryState.h, record 'DIAR'); the memory functions
// below and the memory_abuse_* getters (Diary.cpp) are a view over the captive's entry there

// drinking (11776-11789)
float drunk_traits_save01{ 0.0f }, drunk_traits_save02{ 0.0f }, drunk_traits_save06{ 0.0f }, drunk_traits_save07{ 0.0f }, drunk_traits_save08{ 0.0f },
	drunk_traits_save10{ 0.0f };
float intake_alcohol{ 0.0f }, blood_alcohol{ 0.0f }, intake_alcohol_time{ 0.0f }, intake_alcohol_last_time{ 0.0f }, intake_alcohol_start_level{ 0.0f };
float blood_alcohol_time{ 0.0f }, blood_alcohol_last_time{ 0.0f }, blood_alcohol_start_level{ 0.0f };

// life style (16525): the orders before an undress for sex or bathing
bool was_should_be_naked_{ false }, was_should_hold_weapons_{ false }, was_should_wear_armor_{ false };

// kinks (17657-17727)
std::array<float, 128> effect_kinks_slot{};
int                    effect_kinks_nb{ 128 };
float                  effect_kinks_max{ 0.0f };
int                    effect_kinks_idx{ 0 };
std::array<int, 8>     hidden_kinks_slot{};
int                    hidden_kinks_nb{ -1 };
std::array<int, 8>     known_kinks_slot{};
int                    known_kinks_nb{ 0 };

// ----- memories (2838-3287): a view over the diary's store ----------------------------------------------------------
void ClearMemories();  // 2838
bool HasMemory(int cat);  // 2994
bool FreeSomeMemory();  // 3002
bool MergeMemories();  // 3043
bool FreeSomeNotSoImportantMemory(int cat_level);  // 3106
bool FreeSomeMoreImportantMemory(int cat_level);  // 3142
void ResetTextMemories();  // 3177
void ResetAllMemories();  // 3191
void CollapseMemory(int istart);  // 3201
int  StoreNewMemory(int cat, float time, std::string loc, std::string type, std::string reason, int the_mood, int the_level, bool is_respectful, bool flag_value);  // 3226
bool LastMemoryIsCat(int cat, std::string type = "");  // 3263
void RegisterNewMemory(int idx);  // 3280

// ----- drinking (11741-12128) --------------------------------------------------------------------------------------
void  set_drunk_level(int value);  // 11750
int   GetDrunkLevel();  // 11790
float GetBloodAlcohol();  // 11795
bool  IsDrunkPassedout();  // 11799
void  SaveTraitsBeforeDrunk();  // 11861
void  RestoreTraitsAfterDrunk();  // 11870
void  IngestNarcotic(RE::TESForm* the_drink);  // 11879
void  IngestAlcohol(float amount);  // 11916
void  HandleAlcoholEffects();  // 11925

// ----- combat and health (15933-16331) -----------------------------------------------------------------------------
void  TrainAfterFailedToFight();  // 15989
void  TrainAfterCombat();  // 16021
void  RegisterCombatEvents();  // 16069
void  UnregisterCombatEvents();  // 16074
void  UpdateCombatActorValues();  // 16082
void  SetBaseActorValue(std::string val_name, float value);  // 16121
void  RegenHealth(float xregen);  // 16127
void  RestoreHealth();  // 16149
void  DamageHealth();  // 16170
float GetBaseHealth();  // 16178
void  UpdateHealth(int currentLevel, int addLevel);  // 16191
void  UpdateStamina(int currentLevel, int addLevel);  // 16209
void  UpdateMagicka(int currentLevel, int addLevel);  // 16227
void  UpdateSkill(std::string the_skill, int currentLevel, int addLevel);  // 16244
void  UpdateCombatStrengthToPlayerLevel();  // 16284
void  UpdateIsFighting(RE::Actor* akTarget, int aeCombatStatus);  // 16735
void  CheckIsFighting();  // 16746

// ----- life style orders (16331-16894) -----------------------------------------------------------------------------
void SetShouldFightForPlayer();  // 16333
void UnsetShouldFightForPlayer();  // 16339
void set_should_fight_for_player(bool value);  // 16350
void set_should_be_respectful(bool value);  // 16387
void set_should_walk_on_four(bool value);  // 16420
bool IsRespectfulWritings();  // 16468
void SetShouldBeSilent();  // 16481
void UnsetShouldBeSilent();  // 16487
void set_should_be_silent(bool value);  // 16498
void set_should_be_noorgasm(bool value);  // 16514
void set_should_be_naked(bool value);  // 16634 (Clothes owns the order)
void set_should_wear_armor(bool value);  // 16663
void set_should_hold_weapons(bool value);  // 16700
bool GetShouldHoldWeaponsOverride();  // 16685
void SetShouldBeNakedSoft(bool value = true);  // 16726
bool was_fighting_for_player() const { return was_fighting_for_player_; }  // 16769
void set_was_fighting_for_player(bool value);  // 16772
void CheckWasAllowedToOrgasm();  // 16789

// ----- kinks (17654-18464) -----------------------------------------------------------------------------------------
int         GetNumberOfHiddenKinks();  // 17729
int         GetMaxNumberOfHiddenKinks();  // 17733
int         GetFreeNumberOfHiddenKinks();  // 17737
int         GetMaxTeasedKink();  // 17741
float       GetMaxTeasedLevel();  // 17745
std::string GetListOfHiddenKinks();  // 17749
int         GetNumberOfKnownKinks();  // 17765
int         GetAnyHiddenKink();  // 17769
std::string GetListOfKnownKinks();  // 17795
void        ResetKinks();  // 17811
void        SetHiddenKinksFromFactions();  // 17819
void        SetKnownKinksFromFactions();  // 17905
void        SetHiddenKinksFromJSON(int nkinksJSON);  // 17991
void        SetHiddenKinksRandom();  // 18012
void        ClearKinks();  // 18060
void        SetKinks(int nkinksJSON);  // 18139
bool        AddHiddenKink(int the_kink);  // 18165
void        AddHiddenKinkInSlot(int slot, int kink);  // 18203
void        AddKnownKink(int the_kink);  // 18238
void        AddKnownKinkInSlot(int slot, int kink);  // 18256
bool        HasHiddenKink(int the_kink);  // 18291
bool        HasKnownKink(int the_kink);  // 18314
void        RegisterEffectKink(bool has_kink, int the_kink, float w);  // 18347
void        DiscoverHiddenKink(int the_kink, float w);  // 18394
void        CheckRestrainedKinks(std::string the_pose);  // 18421
std::vector<std::int32_t> SaveKnownKinks();  // 9847
void        RestoreKnownKinks(const std::vector<std::int32_t>& saved_kinks_slot);  // 9859
void        SetKnownKinksFromJSON(int nkinksJSON);  // 9886
void        RestoreHiddenKinks();  // 9907
void        AdoptKinks(const Personality::Profile& a_profile);  // the kinks Personality::OnCaptured generated (SetKinks(0))

// ----- trait helpers (9759-10013) ----------------------------------------------------------------------------------
void IncreasePainForced(float amount);  // 9759
void IncreasePersonaForced(float amount);  // 9773
void EraseMemory();  // 9789
void RestorePersonality();  // 9997

// ----- player skills: the Mind of the player (DOM_PlayerAlias.actor_mind) ------------------------------------------
static Mind& PlayerMind();
static void  player_TrainSkill(int a_skill, float a_amount);  // DOM_PlayerAlias.TrainSkill<skill> (x skills_difficulty)
static float player_GetModifier(int a_skill);                 // DOM_PlayerAlias.Get<skill>Modifier
static void  player_Reset();                                  // new game / load
static void  player_SetSkills(const std::array<float, 6>& a_skills);  // co-save
static std::array<float, 6> player_GetSkills();

// ----- DOM_Actor pieces of this part (Mind.cpp) --------------------------------------------------------------------
void aa_PlayIdle(std::string_view a_property);  // akRef.PlayIdle(DOM01.<idle>)
void aa_IdleEvent(std::string_view a_event);    // A 7864 Anim_IdleByString (when canIdle)
void aa_TripAndFall(float amount);              // A 9074
void aa_PushMeAway(float amount);               // A 9054
void aa_SetUnconscious(bool a_on);              // akRef.SetUnconscious
void aa_SetCombatPackageOverride(bool a_on);    // A 755 SetCombatPackageOverride / 770 UnSetCombatPackageOverride
