#pragma once

#include "Personality.h"
#include "Registry.h"

// Internal header of the mind module: Diary of Mine 8.5.6f DOM_Mind (the per-captive "mind" alias script) as one C++
// object per captive. Only Mind.cpp, MindMoods.cpp, MindChances.cpp and MindTraining.cpp include it; everything else
// uses Mind.h.
//
// Translation rules (keep the port close to the Papyrus so every line can be checked against DOM_Mind.psc):
//  * one Papyrus script variable / Auto property = one field of Mind, same name; a leading "__" or "_" becomes a
//    trailing "_" (__chance_happy -> chance_happy_, _next_punishment_reason_slot -> next_punishment_reason_slot_);
//  * one full Papyrus property = a getter foo() and, when the script has a setter, set_foo(value) that runs the
//    setter body (foo += x  ->  set_foo(foo() + x));
//  * the Papyrus array properties HEXACO_Traits / HEXACO_Base / HEXACO_Facets / HEXACO_InverseFacets /
//    TRAINING_Stats / TRAINING_Virginity / TRAINING_Counter are plain fields, and their "__" backing variables are the
//    same fields (__HEXACO_Facets[i] == HEXACO_Facets[i]);
//  * one Papyrus function = one member function, same name, same parameters; the line of DOM_Mind.psc in a comment;
//  * a Papyrus state (Auto State empty_minded, State angry, ...) = the value of state_; a function a state overrides
//    is ONE member function that switches on state_ (the default body is the empty-state / top-level body);
//  * mood = "x" -> set_mood(Mood::x); __mood == "x" -> mood_ == Mood::x;
//  * akRef.SetFactionRank(DOM01.DOMMoodAngry, 1) -> SetRank("DOMMoodAngry", 1); IsInFaction -> InFaction;
//    GetFactionRank -> Rank (-2 = not a member, as Papyrus); RemoveFromFaction -> RemoveFaction;
//    DOM_Util.SetBoolFaction -> SetBoolFaction; every faction goes through the Registry (only the projected ones reach
//    the actor);
//  * actor_alias.<member> -> aa_<member>(...); DOM01.<setting> -> core_bool("<member>") / core_num("<member>");
//    DOM01.<function> -> core_<function>(...); DOM01.DOMGenerator.X -> gen_X; DOM01.DOMPlayerAlias.X -> player_X;
//    DOM01.DOMSexlab.X -> sexlab_X; DOM01.DOM04.X / DOM01.DOMPAH.X / SendExternalEvent* -> dropped (see Mind.cpp);
//  * Papyrus Float is 32-bit: use float literals (1.0f) and float arithmetic; "x as int" = static_cast<int>(x)
//    (truncation); Utility.RandomFloat() = RandomFloat() in [0, 1]; RandomInt(a, b) inclusive;
//  * DoM's own bugs are fixed where found (owner's rule) and commented "DoM bug, fixed"; every other deviation is
//    commented "Deviation:".
//  * The player as a slave (is_player_actor) is never a mind here: its branches are kept only where they are trivial.
//  * Everything runs on the main thread (shim natives are frame-synced, the tick is a main-thread task).
namespace CoD::Mind
{
	// the DoM mood states, numbered as their GetMoodIndex (DOM_Mind 1614-5687)
	enum class Mood : std::int8_t
	{
		unknown = -1,
		empty_minded = 0,
		just_captured,
		angry,
		afraid,
		terrified,
		scared,
		ashamed,
		sad,
		shock,
		broken,
		neutral,
		fine,
		happy,
		loyal,
		inlove,
		depressed,
		insecure,
		jealous,
		defiant,
		crushed,
		proud,
		charmed
	};
	const char* MoodName(Mood a_mood);            // the state name ("just_captured"), "" for unknown
	Mood        MoodFromName(std::string_view a_name);  // Mood::unknown for anything else

	// Utility.RandomFloat / RandomInt / GetCurrentGameTime (engine generator: not seeded, not reproducible)
	float RandomFloat(float a_min = 0.0f, float a_max = 1.0f);
	int   RandomInt(int a_min = 0, int a_max = 100);
	float GetCurrentGameTime();  // days

	// DOM_Util string helpers used by the mind
	std::string AddIndefiniteArticle(std::string_view a_text);

	struct Mind
	{
		// ================================================================== identity (not saved: rebuilt on bind)
		RE::FormID ref{ 0 };
		RE::Actor* akRef{ nullptr };  // the captive; set by Bind() before every entry, never kept across frames

		// ================================================================== script variables (DOM_Mind line)
		std::string name{ "Unnamed Mind" };  // 249
		std::string title;                   // 250
		int         actorSex{ 1 };           // 253
		int         actorType{ 0 };          // 254 - 0 NPC, 1 animal, 2 creature
		std::string actorPossessive, actorObjective, actorPronoun, actorBeVerb, actorHaveVerb;  // 255-259
		int         actorLevel{ 0 };         // 260

		int         mood_swing_ticks{ 0 };     // 263
		int         mood_swing_max{ 30 };      // 264
		bool        canChangeMood{ true };     // 266 (Auto property)
		bool        mood_is_busy{ false };     // 267
		Mood        mood_{ Mood::just_captured };  // 268 __mood (the string the script compares)
		// the Papyrus state (GoToState): what the overridden functions dispatch on. It differs from mood_ only for a
		// moment - AfterAssign writes __mood before the setter runs, and the setter's EndMood runs in the old state.
		Mood        state_{ Mood::empty_minded };  // Auto State empty_minded

		float default_aggression{ 0.0f }, default_confidence{ 0.0f }, default_assistance{ 0.0f }, default_morality{ 0.0f };  // 1016-1019
		bool  is_initializing{ false };      // 1193 (Auto property)
		bool  before_clear_is_busy{ false }; // 1233
		float enslaved_time{ 0.0f };         // 1646
		float broken_time{ 0.0f };           // 3502
		// memory_capture_time (2854) and every memory_* property: the diary's store (DiaryState.h Memory, record 'DIAR')

		// chances (7179-8883)
		float chance_runaway_{ 0.0f }, chance_runaway_gang_{ 0.0f };
		float chance_happy_{ 0.0f }, chance_fine_{ 0.0f }, chance_neutral_{ 0.0f };
		float chance_angry_{ 0.0f }, chance_angry_for_unfairness_{ 0.0f }, chance_angry_for_injustice_{ 0.0f }, chance_defiant_{ 0.0f };
		float chance_afraid_{ 0.0f }, chance_afraid_spontaneous_{ 0.0f }, chance_scared_{ 0.0f }, chance_terrified_{ 0.0f };
		float chance_crushed_{ 0.0f }, chance_sad_{ 0.0f }, chance_sad_for_unfairness_{ 0.0f }, chance_sad_for_injustice_{ 0.0f };
		float chance_proud_{ 0.0f }, chance_ashamed_{ 0.0f }, chance_ashamed_spontaneous_{ 0.0f }, chance_shock_{ 0.0f }, chance_broken_{ 0.0f };
		float chance_loyal_{ 0.0f }, chance_charmed_{ 0.0f }, chance_inlove_{ 0.0f }, chance_jealous_{ 0.0f }, chance_depressed_{ 0.0f }, chance_insecure_{ 0.0f };
		float chance_recover_from_angry_{ 0.0f }, chance_recover_from_afraid_{ 0.0f }, chance_recover_from_sad_{ 0.0f }, chance_recover_from_ashamed_{ 0.0f };
		float chance_recover_from_shock_{ 0.0f }, chance_recover_from_broken_{ 0.0f }, chance_recover_from_depressed_{ 0.0f };
		float chance_recover_from_insecure_{ 0.0f }, chance_recover_from_jealous_{ 0.0f };
		float chance_respectful_{ 0.0f }, chance_fighting_{ 0.0f }, chance_punished_multiplier_{ 0.0f };
		float chance_recently_punished_inverted_{ 0.0f }, chance_recently_punished_{ 0.0f };
		std::int32_t registered_updates1{ 0x7fffffff }, registered_updates2{ 0x7fffffff };  // 8907-8908

		bool on_update{ false }, on_update_gametime{ false };  // 9250, 9279

		// counters and flags (9351-9480)
		bool        is_freed_slave_{ false }, is_slave_{ true }, is_slaver_{ true }, is_player_actor_{ false };
		int         actor_owner_sex_{ -1 };
		bool        is_player_slave_{ true }, is_love_interest_{ true };
		RE::FormID  actor_owner{ 0 };  // 9454 Actor property: kept as a FormID
		std::string actor_owner_title, actor_owner_objective, actor_owner_possessive, actor_owner_pronoun, actor_owner_opronoun;  // 9455-9459

		// arousal and orgasm (MindSex.cpp / MindSex.inl); drinking (MindLife.cpp). Saved from 'MIND' v4 on.
		float arousal_factor_{ 0.0f };     // 9625
		int   is_aroused_for_{ 0 };        // 9636
		int   is_enraptured_for_{ 0 };     // 9651
		bool  block_orgasm{ false }, block_orgasm_player{ false };  // 10068-10069
		bool  drunk_passedout{ false }, drugged_passedout{ false }; // 11743-11744
		int   drunk_level_{ 0 };           // 11745

		// HEXACO (12362-12422): the "__" arrays and their properties are the same storage
		std::array<float, 12> HEXACO_Traits{};
		std::array<float, 12> HEXACO_Base{};
		std::array<float, 45> HEXACO_Facets{};
		std::array<float, 45> HEXACO_InverseFacets{};
		std::array<float, 28> TRAINING_Stats{};
		std::array<int, 5>    TRAINING_Virginity{};
		std::array<int, 35>   TRAINING_Counter{};
		float                 MOD_SumAll_{ 3.0f }, MOD_SkillAll_{ 3.0f };  // 12784, 12799

		float total_training_{ 0.0f }, total_love_feelings_{ 0.0f }, total_loyal_feelings_{ 0.0f };  // 15065-15111

		// life style orders (16331-16806, not ported except what the mind reads): DOMShouldBeNaked / DOMShouldWearArmor /
		// DOMShouldHoldWeapons are owned by Clothes.cpp and read through the getters below; these are the mind's own
		bool was_fighting{ false };               // 16734
		bool was_fighting_for_player_{ true };    // 16767
		bool was_silent{ true };                  // 16786
		bool was_allowed_toorgasm{ false };       // 16787 (Auto property)
		bool bHasFought{ false };                 // 15949

		int         timer_obedient{ 0 };          // 16908 (Auto property)
		int         training_status{ 0 };         // 17041
		std::string training_status_name{ "freshly captured" };  // 17042
		int         slaver_status{ 0 };           // 17062
		std::string slaver_status_name{ "rookie" };  // 17063

		// promises (not ported): the fields the mind reads
		float       promiseTimer{ 0.0f };         // 17395
		std::string promiseOath{ "nothing" };     // 17396
		int         promise_kept_{ 0 };           // 17397

		// punishments (17611-17640, the parts the mind reads)
		int   ticks_since_last_hit{ 0 };          // 17611
		float time_last_abused{ 0.0f };           // 17612
		float time_last_resilience{ 0.0f };       // 17613
		bool  end_punishment_on_next_tick{ false };  // 17638
		int   ticks_since_last_punished_{ 1000 }; // 17639

		int   personality_index{ -1 };            // 18466 (poses by personality are not ported)
		float Sum_HEXACO{ 0.0f }, Sum_PRISM{ 0.0f };  // 18467-18468

		// punishment and praise reasons (18633-19428): the bookkeeping WillObey and the moods need
		std::array<int, 8> next_punishment_reason_slot_{};
		int                next_punishment_reason_nb{ 0 };
		bool               whipping_active{ false };   // 18644 (whipping is not ported: always false)
		bool               whipping_by_trainer{ false };
		int                whipping_reason{ 0 };
		std::string        whipping_reason_name{ "no reason" };
		int                current_punishment_reason{ 0 };
		std::string        current_punishment_reason_name{ "no reason" };
		int                last_punishment_reason{ 0 };
		int                last_toldoff_reason_{ 0 };
		std::string        last_punishment_reason_name{ "no reason" };
		int                warn_punishment_reason_{ 0 };
		std::string        warn_punishment_reason_name{ "no reason" };
		std::string        last_toldoff_reason_name{ "no reason" };
		std::string        abuse_type{ "physical" };
		bool               force_crying_as_punishment_reason{ false };
		int                timer_warned{ 0 };
		int                reason_warned{ -1 };
		std::array<int, 8> next_praise_reason_slot_{};
		int                next_praise_reason_nb{ 0 };
		int                last_praise_reason{ 0 };
		std::string        last_praise_reason_name{ "no reason" };

		float anger_factor{ 0.0f };  // 21310

		// relationship rank to the player as the mind last wrote it (see GetRelationshipRankPlayer)
		bool relationship_known_{ false };
		int  relationship_{ 0 };

		// ================================================================== native helpers (Mind.cpp)
		// factions through the Registry (Papyrus semantics: Rank of a non-member is -2)
		int  Rank(std::string_view a_faction) const;
		int  Rank(RE::TESFaction* a_faction) const;
		bool InFaction(std::string_view a_faction) const;
		bool InFaction(RE::TESFaction* a_faction) const;
		void SetRank(std::string_view a_faction, int a_rank);
		void SetRank(RE::TESFaction* a_faction, int a_rank);
		void RemoveFaction(std::string_view a_faction);  // akRef.RemoveFromFaction and DOM_Util.RemoveFromFaction
		void RemoveFaction(RE::TESFaction* a_faction);
		void AddToFaction(std::string_view a_faction);   // rank 0 when not a member
		void SetBoolFaction(std::string_view a_faction, bool a_value);  // DOM_Util.SetBoolFaction: rank 1 / removed
		// DOM_Core.GetHEXACOFactionByIndex / GetTrainingFactionByIndex / GetCounterFactionByIndex / GetVirginFactionByIndex
		RE::TESFaction* core_GetHEXACOFactionByIndex(int a_index) const;
		RE::TESFaction* core_GetTrainingFactionByIndex(int a_index) const;
		RE::TESFaction* core_GetCounterFactionByIndex(int a_index) const;
		RE::TESFaction* core_GetVirginFactionByIndex(int a_index) const;

		// Actor.GetRelationshipRank(PlayerRef) / SetRelationshipRank(PlayerRef, x). The write goes to the actor base
		// (Papyrus, queued on the VM): skipped for a base shared with other NPCs; the mind keeps the value it wrote.
		int  GetRelationshipRankPlayer();
		void SetRelationshipRankPlayer(int a_rank);

		RE::Actor* PlayerRef() const;
		float      GetBaseActorValue(RE::ActorValue a_av) const;
		void       SetActorValue(RE::ActorValue a_av, float a_value);
		bool       Is3DLoaded() const;
		int        GetLevel() const;  // akRef.GetLevel()

		// DOM01 settings by their DOM_Core property name (settings-schema "member"), as the script reads them:
		// toggles as bool, sliders converted to DOM_Core's unit (train_speed_love = LoveTrainingSpeed / 100, ...)
		static bool  core_bool(std::string_view a_member);
		static float core_num(std::string_view a_member);

		// DOM01 functions
		int         core_GetActorType() const;               // DOM_Core.GetActorType(akRef)
		int         core_GetActorGender(int a_actorType);     // DOM_Core.GetActorGender(akRef, actorType) (writes DOMActorGender)
		int         core_GetActorGenderByString(std::string_view a_gender, int a_actorType) const;
		float       core_GetEnforcerModifier(RE::Actor* a_abuser);   // DOM_Core 963 (player: DOM_PlayerAlias)
		float       core_GetPredatorModifier(RE::Actor* a_abuser);   // DOM_Core 996
		void        core_TrainSkillDeceiver(RE::Actor* a_abuser, float a_amount);  // DOM_Core 939
		std::string core_GetPersonalityType(int a_index) const;
		std::string core_GetTrainingDifficulty(float a_sum) const;
		std::string core_GetSlaverProficiency(float a_sum) const;
		void        core_SetFactionsTraumaInDays(float a_value);
		void        core_SetFactionsEnslavedInDays(float a_value);
		void        core_NPCCheckForceGreet();
		// DOM_Core JSON tables (PunishmentReasons.json, PraisingReasons.json, KinkReasons.json)
		static int                      core_GetJSONNumberOfPunishmentReasons();
		static std::string              core_GetJSONPunishmentReasonNameByIndex(int a_index, int a_sex);
		static std::string              core_GetJSONPunishmentTrainingCheckByIndex(int a_index);
		static std::string              core_GetJSONPunishmentArousalModifierByIndex(int a_index);
		static std::vector<float>       core_GetJSONPunishmentTrainingValuesByIndex(int a_index);
		static std::vector<std::string> core_GetJSONPunishmentTrainingStatsByIndex(int a_index);
		static std::string              core_GetJSONPraisingReasonNameByIndex(int a_index, int a_sex);
		static int                      core_GetJSONNumberOfKinkReasons();
		static std::string              core_GetJSONKinkReasonNameByIndex(int a_index, int a_sex);
		static std::string              core_GetJSONKinkArousalModifierByIndex(int a_index);
		static std::vector<float>       core_GetJSONKinkTrainingValuesByIndex(int a_index);
		static std::vector<std::string> core_GetJSONKinkTrainingStatsByIndex(int a_index);

		// DOM01.DOMGenerator
		static float       gen_GetReactionChance(float a_facet, float a_training, float a_strength);  // DOM_Generator 8038
		static std::string gen_GetTrainingStatusNameByIndex(int a_index);
		static std::string gen_GetSlaverStatusNameByIndex(int a_index);
		static std::string gen_GetMoodStatusByIndex(int a_index);
		static std::string gen_GetMoodDescByIndex(int a_index);
		static bool        gen_IsFacetDependsOn(int a_facet, int a_trait);
		static float       gen_GetFacetByIndex(int a_facet, const std::array<float, 12>& a_traits);
		static float       gen_GetInverseFacetByIndex(int a_facet, const std::array<float, 12>& a_traits);
		static std::string gen_GetFacetNameByIndex(int a_facet);
		static std::string gen_GetInverseFacetNameByIndex(int a_facet);
		static int         gen_GetFacetIndexByName(std::string_view a_name);
		static int         gen_GetInverseFacetIndexByName(std::string_view a_name);
		static std::string gen_GetTrainingNameByIndex(int a_index);

		// DOM01.DOMPlayerAlias (the player's own slaver skills are not ported: neutral values)
		static int         player_GetPlayerSex();
		static std::string player_GetPlayerTitle();
		static std::string player_GetPlayerObjective();
		static std::string player_GetPlayerPossessive();
		static std::string player_GetPlayerPronoun();
		static float       player_GetDeceiverModifier();
		static float       player_GetEnforcerModifier();
		static float       player_GetPredatorModifier();
		static bool        player_HasBroken();
		static RE::Actor*  player_playerCombatTarget();
		static bool        player_playerSkillsMessageToggle();
		static bool        player_playerTrainingMessageDisplay();

		// DOM01.DOMSexlab
		bool sexlab_IsAnimating() const;

		// actor_alias (DOM_Actor, the same alias): state read from the Registry / the actor, actions as DoM does them
		bool aa_canIdle() const;    // not DOMIdleNotAllowed
		bool aa_canMove() const;
		bool aa_canRunAway() const;
		bool aa_is_moving() const;
		bool aa_is_bounded() const;
		bool aa_is_restrained() const;  // A 4554 is_restrained: tied / restraint states only (ActorAlias::IsRestrained)
		bool aa_is_leashed() const;
		bool aa_is_naked() const;
		bool aa_is_running_away() const;  // ActorAlias (running_away)
		bool aa_is_shamed() const;
		bool aa_is_trainer() const;
		bool aa_is_in_city() const;
		bool aa_is_in_dungeon() const;
		bool aa_is_bathing() const;
		bool aa_is_initializing() const;
		bool aa_has_armor() const;
		bool aa_has_armor_in_inventory() const;
		bool aa_has_weapon() const;
		bool aa_has_weapon_in_inventory() const;
		bool aa_has_shield_in_inventory() const;
		bool aa_has_jewelry() const;
		bool aa_has_gold() const;
		bool aa_has_collar() const;
		bool aa_has_device() const;
		bool aa_has_leash() const;
		bool aa_has_mouth_gag() const;
		bool aa_has_blindfold() const;
		bool aa_has_cuffs_back() const;
		bool aa_has_cuffs_front() const;
		bool aa_has_cuffs_crossed() const;
		bool aa_has_cuffs_boxtied() const;
		bool aa_has_armbinder() const;
		bool aa_has_yoke() const;
		bool aa_has_petsuit() const;
		bool aa_has_straitjacket() const;
		bool aa_has_disablekick() const;
		bool aa_has_dwarven_device() const;
		bool aa_has_plug_anal() const;
		bool aa_has_plug_vaginal() const;
		bool aa_hasTears() const;
		bool aa_CanTalk() const;
		bool aa_IsFollowingPlayer() const;
		bool aa_IsStruggling() const;        // ActorAlias (the tied states' struggle)
		bool aa_is_behaviour_pose() const;   // ActorAlias (pose / pose_in_furniture)
		bool aa_IsTied() const;              // DOMActionTied
		RE::Actor* aa_GetCurrentTrainer() const;  // ActorAlias: her trainer (nullptr = none)
		RE::Actor* aa_GetMyRival() const;         // ActorAlias
		void aa_Anim_AggressiveGesture();
		bool aa_Anim_CoverSelf();
		void aa_Anim_Cower();
		void aa_Anim_Cries();
		void aa_Anim_CrossArms();
		void aa_Anim_IdleReset();
		void aa_Anim_LookDown();
		void aa_Anim_Nervous();
		void aa_Anim_PleaseStop();
		void aa_Anim_Salute();
		bool aa_Anim_Shamed();
		bool aa_Anim_Shocked();
		bool aa_Anim_WarmArms();
		void aa_TryApplyTears();
		void aa_TryRemoveTears(int a_amount);
		void aa_TryCallForHelp();
		bool aa_TryRunAway();      // DOM_Actor.TryRunAway (ActorAlias): true = the escape started
		bool aa_TryRunAwayGang();
		void aa_TurnOffCrimeFaction();
		void aa_UnregisterPose();
		void aa_SetTatsGlowColor();
		void aa_CheckAndSetOutfit();
		void aa_EquipOutfit();
		void aa_TryWearClothes(bool a_anim);  // DOM_Actor.TryWearClothes (Clothes.cpp)
		// dialogue lines the alias starts on its own (DOM_Actor.ChooseComment* / ChooseAnswer*): ActorAlias (voiced topics)
		void aa_ChooseComment(std::string_view a_which);
		void aa_ChooseAnswer(std::string_view a_which);

		// ================================================================== members ported from DOM_Mind
		// Generated from the Papyrus signatures; the number is the DOM_Mind.psc line of the definition.

		// ----- part: core (Mind.cpp) -----
		Mood mood() const { return mood_; }  // 269
		void set_mood(Mood value);           // 273
		void set_mood(std::string_view value);  // the same with a state name (MoodSwing* take names)
		void OnResilienceUpdate();  // 318
		bool IsWillingToClean();  // 380
		bool IsWillingToWork();  // 389
		bool IsOkayWithPlayer();  // 431
		bool IsFeelingJealous();  // 493
		std::string GetMoodName();  // 560
		std::string GetMoodNameThirdPerson();  // 564
		void ChooseDrunkIdle();  // 575
		void AfterAssign(bool isSlave, bool newActor, bool playerOwned);  // 603
		void AfterAssignProfile(const Personality::Profile& a_profile);   // what SetPersonality reads from DOM_Generator
		const Personality::Profile* profile_{ nullptr };                   // set only while AfterAssign runs
		bool StartUndressingImpl(RE::Actor* akAbuser);                     // 19995 StartUndressing (Interactions, for Clothes)
		void StartUndressingForcedImpl(RE::Actor* akAbuser);               // 19968 StartUndressingForced
		void SendDifficultyMessage();  // 685
		void SetObedientTimer(int timer_start = 10);  // 691
		void ApplyPredatorBonusAtCapture();  // 702
		void ResetMood();  // 712
		void SetGender();  // 738
		void SetGenderByString(std::string str_gender);  // 782
		void SetProperties(bool isSlave, bool playerOwned);  // 823
		void ClearValues();  // 848
		void SetLoveInterest();  // 992
		void ReCheck();  // 1021
		void CheckMood();  // 1038
		void CheckFactions();  // 1046
		void SetPersonality(bool newActor);  // 1072
		void LoadTrainingFromFactions();     // DOM_Generator 6853 GetTrainingStatsFromFactions (the factions -> the stats)
		void SetAllowGearFaction();  // 1184
		void SetMindReady();  // 1194
		void SetMindBusy();  // 1200
		void ResetModifiers(bool doprint = false);  // 1206
		void ForceUpdate();  // 1211
		void PrintPersonality();  // 1220
		void BeforeClear();  // 1234
		void SetDisplayName(std::string newName);  // 1301
		std::string getName();  // 1305
		void setTitle(std::string newTitle = "");  // 1309
		void setTitleByType(bool isSlave);  // 1323
		std::string getTitle();  // 1347
		void SetMoodJustCaptured();  // 1353
		void SetMoodReleased(bool is_freed);  // 1358
		void SetRelationshipReleased();  // 1368
		void CheckMoodFactions();  // 1383
		void SetMoodFaction();  // 1495
		std::string GetMoodByFaction();  // 1545
		void OnUpdate();  // 9251
		void OnUpdateGameTime();  // 9280
		bool is_freed_slave() const { return is_freed_slave_; }  // 9352
		void set_is_freed_slave(bool value);
		bool is_slave() const { return is_slave_; }  // 9370
		void set_is_slave(bool value) { is_slave_ = value; }
		bool is_slaver() const { return is_slaver_; }  // 9379
		void set_is_slaver(bool value) { is_slaver_ = value; }
		bool is_player_actor() const { return is_player_actor_; }  // 9388
		void set_is_player_actor(bool value) { is_player_actor_ = value; }
		void SetSlaveOwnerTitle(std::string owner_title);  // 9397
		void SetSlaveOwner(RE::Actor* akOwner);  // 9401
		int  actor_owner_sex() const { return actor_owner_sex_; }  // 9461
		void set_actor_owner_sex(int value);
		bool is_player_slave() const { return is_player_slave_; }  // 9471
		void set_is_player_slave(bool value) { is_player_slave_ = value; }
		bool is_love_interest() const { return is_love_interest_; }  // 9481
		void set_is_love_interest(bool value);
		bool IsNotRespectful(float mod);  // 9493
		bool IsNotRespectfullyWriting(float mod);  // 9532
		bool IsWalkingOnFour(float mod);  // 9570
		void HandleWalkingOnUpdate();  // 9613
		void HandleMindTimers();  // 16896
		bool WillObey(int reason, int ifacet, int itraining, float strength = 1.0f, bool do_msg = true, bool choose_not = true);  // 16909
		std::string GetTrainingStatusName();  // 17024
		std::string GetSlaverStatusName();  // 17034
		void UpdateTrainingStatus();  // 17043
		void UpdateSlaverStatus();  // 17064
		int GetTrainingStatusIndex();  // 17078
		int GetSlaverStatusIndex();  // 17270
		float GetSubmittedEffect();  // 17325
		float GetHumiliatedEffect();  // 17329
		float GetResignatedEffect();  // 17333
		float GetShamedEffect();  // 17337
		float GetDegradedEffect();  // 17341
		float GetAbusedEffect();  // 17345
		float GetObjectifiedEffect();  // 17349
		float GetTamedEffect();  // 17353
		float GetForcedEffect();  // 17357
		float GetdominatedEffect();  // 17361
		float GetSubjugatedEffect();  // 17365
		float GetTerrorizedEffect();  // 17369
		float GetEnslavedEffect();  // 17373
		float GetSubduedEffect();  // 17377
		float GetDebasedEffect();  // 17381
		float GetDemeanedEffect();  // 17385
		float GetDisgracedEffect();  // 17389
		bool StartGuilt();  // 19855
		bool IsComforted();  // 19878
		bool IsAVirgin(RE::Actor* akAbuser = nullptr);  // 19913
		bool WillNotTalk();  // 21781
		bool WillTalkAboutFeelingsOrEmotions();  // 21794
		bool WillTalkSpontaneously();  // 21806
		bool WillTalkForFriend();  // 21820
		bool WillTalkForWeather();  // 21831
		bool WillTalkForRival();  // 21845
		bool WillTalkUnderPain();  // 21856
		int GetPainTopicSubject();  // 21867
		int GetFriendTopicSubject();  // 21927
		int GetRivalTopicSubject();  // 21943
		int GetMainEmotion();  // 21956
		void CheckPotentialSlaverFaction();  // 21994
		void SetDefaultTraits(const std::vector<float>& TraitsArray);  // 22026
		void SetBaseTraits(const std::vector<float>& TraitsArray);  // 22041
		void SetVirginStatus(const std::vector<int>& vstatus);  // 22065
		std::string GetOwnerTitle();  // 22078
		std::string GetOwnerObjective();  // 22088
		std::string GetOwnerPossessive();  // 22098
		std::string GetOwnerPronoun();  // 22108
		std::string GetOwnerObjectPronoun();  // 22118
		bool IsSlaverOrPlayer();  // 22128
		void SendNotification(std::string msg);  // 22135
		void SendNotificationFriends(std::string msg);  // 22145
		void SendNotificationAction(std::string msg);  // 22155
		void SendNotificationEmotion(std::string msg);  // 22165
		void SendNotificationAbuse(std::string msg);  // 22175
		void SendNotificationAbuseForReason(std::string msg, std::string reason);  // 22185
		void SendNotificationOrder(std::string msg);  // 22199
		void SendNotificationMaster(std::string msg1, std::string msg2);  // 22209
		void SendNotificationActionMaster(std::string msg1, std::string msg2);  // 22223
		void SendNotificationOrderMaster(std::string msg1, std::string msg2);  // 22237
		void DegradeRelationship();  // 22253
		void SetExpression(int iexp, int amount);  // 22267
		void ClearExpression();  // 22287
		void LogInfo(const std::string& msg);  // 22296
		void LogTrace(const std::string& msg);  // 22300

		// parts the core calls; arousal is MindSex.cpp, the rest is part 2 (MindInteract.cpp / MindLife.cpp)
		void IncreaseArousal(float amount, float mod);  // 9712 (MindSex.cpp)
		void HandleArousalOnUpdate();                   // 9673 (MindSex.cpp)
		void HandleAlcoholOnUpdate();                   // 12074 (MindLife.cpp)
		void HandlePromiseOnUpdate();                   // 17420 (MindInteract.cpp)
		void HandleShouldHaveFought();                  // 15950 (MindLife.cpp)
		void HandlePunishmentOnUpdate();                // 17614 (MindInteract.cpp)
		int  drunk_level() const { return drunk_level_; }  // 11746
		bool IsPassedOut();                              // 11803
		bool IsPassedOutNotDrunk();                      // 11810
		void MakeSober();                                // 11836 (MindLife.cpp)
		int  GetActorLevel();                            // 16269
		int  ticks_since_last_punished() const { return ticks_since_last_punished_; }  // 17640
		void set_ticks_since_last_punished(int value);
		int  promise_kept() const { return promise_kept_; }  // 17398
		void set_promise_kept(int value);  // 17402 (MindInteract.cpp: DOM04.NotifyKeptPromise)
		int  GetPersonalityIndex();                      // 18470
		void UpdatePersonalityIndex();                   // 18479
		int  ComputePersonalityIndex();                  // 18488 (MindLife.cpp)
		void CheckAndRegisterKink(int the_kink, float w);  // 18334 (MindLife.cpp)
		void TrainAfterShock();                          // 21653 (MindInteract.cpp)
		int  GetNewSexualExperiences();                  // 16808
		void ResetSexLabStats();                         // 16828 - SexLab stats are not touched
		void IntegrateSexLabStats();                     // 16857 - SexLab stats are not read
		void UnequipHandheld();                          // DOM_EquipUtil.UnequipHandheld - Clothes owns the hands
		// life style orders: getters read the Registry factions Clothes and the dialogue write
		bool should_be_naked() const;          // 16630
		bool should_wear_armor() const;        // 16659
		bool should_hold_weapons() const;      // 16692
		bool should_fight_for_player() const;  // 16346
		bool should_be_respectful() const;     // 16383
		bool was_respectful() const;           // 16405
		void set_was_respectful(bool value);   // 16408
		bool should_walk_on_four() const;      // 16416
		bool is_walking_on_four() const;       // 16450
		void set_is_walking_on_four(bool value);  // 16453
		bool should_be_silent() const;         // 16494
		bool should_be_noorgasm() const;       // 16510

		// ----- part: punishment / praise reason bookkeeping (Mind.cpp, 18631-19853) -----
		int  last_toldoff_reason() const { return last_toldoff_reason_; }  // 18664
		void set_last_toldoff_reason(int value);
		int  warn_punishment_reason() const { return warn_punishment_reason_; }  // 18683
		void set_warn_punishment_reason(int value);
		int  WillObeyBecauseWarned(int reason, float modifier = 1.0f);  // 18707
		bool WillObeyBecausePunished(int reason, float modifier = 1.0f);  // 18722
		bool WillObeyBecauseAbuse(int reason, float modifier = 1.0f);  // 18738
		bool WasWarned(int reason);  // 18754
		bool IsEquivalentReason(int reason1, int reason2);  // 18764
		bool WasPunishedFor(int reason);  // 18826
		void ClearLastPunishmentReason();  // 18833
		void AddNextPunishmentReason(int the_reason);  // 18840
		void SetPunishmentReasonsFromFactions();  // 18890
		void AddNextPunishmentReasonInSlot(int slot, int reason);  // 18942
		void RemoveNextPunishmentReasonInSlot(int slot);  // 18978
		bool HasPunishmentReason(int the_reason);  // 19101
		int  GetNextPunishmentReasonByIndex();  // 19135
		bool IsSmallReason(int reason);
		bool IsVeryImportantReason(int reason);
		void SetNextPunishmentReasonSilent(int reason);  // 19286
		void SetNextPunishmentReasonOnceMessage(int reason, std::string the_message);  // 19299
		void SetNextPunishmentReasonForceMessage(int reason, std::string the_message);  // 19315
		bool HasNextPunishmentReason(int the_reason);  // 19342
		void AddNextPraiseReason(int the_reason);  // 19430
		void SetPraiseReasonsFromFactions();  // 19477
		void AddNextPraiseReasonInSlot(int slot, int reason);  // 19529
		void RemoveNextPraiseReasonInSlot(int slot);  // 19564
		void SetNextPraiseReasonSilent(int reason);  // 19675
		void SetNextPraiseReasonOnceMessage(int reason, std::string the_message);  // 19688
		bool HasNextPraiseReason(int the_reason);  // 19801

		// ----- part: moods (MindMoods.cpp): every function a mood state overrides + the top-level functions of 1618-5687
		void StartMood();  // 308
		void EndMood();  // 311
		float GetMoodChance();  // 314
		void OnMoodUpdate();  // 360
		void OnMoodUpdateGameTime();  // 363
		void OnExperiencePain();  // 366
		void OnEndSex(bool had_orgasm);  // 369
		bool IsBrokenToObey();  // 372
		bool IsScaredToObey();  // 376
		bool IsObedient();  // 407
		float MoodReactionFactor();  // 411
		bool IsDevoted();  // 415
		bool IsBrainwashed();  // 419
		bool IsInLove();  // 423
		bool IsHappy();  // 427
		bool IsAngry();  // 459
		bool IsAfraid();  // 463
		bool IsShocked();  // 467
		bool IsAshamed();  // 471
		bool IsSad();  // 475
		bool IsCrying();  // 479
		bool IsShamed();  // 486
		bool IsFeelingAshamed();  // 500
		float getSexMultiplier(bool is_oral, bool is_vaginal, bool is_anal);  // 508
		float getRapeMultiplier();  // 512
		float getPainMultiplier();  // 516
		float getPraiseMultiplier();  // 520
		float getScoldMultiplier();  // 524
		float getFeelingMultiplier();  // 528
		float getEmotionMultiplier();  // 532
		float getArousalBonus();  // 536
		float RunAwayMoodBase();  // 540
		float CallForHelpMoodBase();  // 544
		float StopWaitingMoodBase();  // 548
		float BreakRestraintMoodBase();  // 552
		float StopOrderMoodBase(float training);  // 556
		void ChooseIdle();  // 568
		void ChooseTopic();  // 583
		void SetExpressionByMood();  // 1607
		void SetRelationshipToPlayer();  // 1611
		int GetMoodIndex();  // 1614
		int TrainRandom(float amount);  // 4117
		int TrainForVampireFed(RE::Actor* akAbuser);  // 4139
		void TrainForVampireFeed(RE::Actor* akVictim);  // 4169
		void TrainBroken();  // 4199
		void TrainInLove();  // 4211
		bool MakeStopMasturbate();  // 6607
		bool MakeRunAway();  // 6773
		bool MakeRunAwayGang(float xfriendship = 0.0f);  // 6805
		bool MakeAngryForUnfairness();  // 6954
		bool MakeAngryForInjustice();  // 6968
		bool MakeAshamed();  // 7051
		bool MakeSadForUnfairness();  // 7080
		bool MakeSadForInjustice();  // 7094
		bool MakeAfraid();  // 7142
		bool RecoverFrom();  // 9218
		void OnEndPunishment(float severity);  // 9306
		void OnToldOff(int ireason);  // 9316

		// ----- part: chances (MindChances.cpp): 5687-9248 except the functions a state overrides
		bool IsShamable();  // 5688
		bool IsFreePlayer();  // 5698
		void ChooseDefaultIdle();  // 5708
		bool TryCoverSelf();  // 5736
		bool TryWearClothes();  // 5753
		void TryWarmArms();  // 5766
		void TryRemoveTears(int amount);  // 5787
		void TryFearTears();  // 5793
		void TryShameTears();  // 5803
		void TrySadnessTears();  // 5813
		void TryDistressTears();  // 5819
		bool MoodSwingActive(float amount);  // 5826
		bool MoodSwingPassive(float amount);  // 5859
		bool MoodSwingThree(std::string mood_swing1, float x1, std::string mood_swing2, float x2, std::string mood_swing3, float x3);  // 5929
		bool MoodSwingTwo(std::string mood_swing1, float chance1, std::string mood_swing2, float chance2);  // 5980
		bool MoodSwing(std::string mood_swing, float chance);  // 6000
		void ChooseMoodChange();  // 6018
		bool IsMoodSpontaneouslyPassive(float amount);  // 6121
		bool IsMoodSpontaneouslyActive(float amount);  // 6137
		bool IsMoodSpontaneouslyNeutral(float amount);  // 6152
		bool IsMoodSpontaneouslyCooperative(float amount);  // 6175
		void ChooseMoodSpontaneous(float amount);  // 6357
		void ChooseMoodSpontaneousOnTick(float amount);  // 6442
		void MakeCry();  // 6452
		bool MakeMoodAfraid(float amount);  // 6485
		bool MakeMoodAngry(float amount);  // 6508
		bool MakeMoodSad(float amount);  // 6524
		bool MakeMoodAshamed(float amount);  // 6540
		bool MakeStopPose();  // 6556
		bool MakeStopWait();  // 6658
		bool MakeStopWork();  // 6692
		bool MakeBreakTieup();  // 6721
		bool MakeBreakRestraint(float restraintModifier);  // 6750
		bool MakeAngryForFriend(float base_amount);  // 6831
		void MakeFlatteredForGreed(float base_amount);  // 6873
		void MakeAngryForTaken(float base_amount);  // 6903
		bool MakeAngryForGreed();  // 6937
		void MakeAngryFor(float base_amount);  // 6982
		void MakeAshamedFor(float base_amount);  // 7029
		bool MakeSadForFriend(float base_amount);  // 7065
		void MakeSadFor(float base_amount);  // 7112
		void MakeAfraidFor(float base_amount);  // 7127
		float GetPersonalityCheck(Mind* akOther);  // 7152
		void SetChanceRunAway();  // 7180
		float GetChanceRunAway();  // 7183
		float ChanceRunAway();  // 7187
		void SetChanceRunAwayGang();  // 7254
		float GetChanceRunAwayGang();  // 7257
		float ChanceRunAwayGang();  // 7261
		float ChanceCallForHelp();  // 7321
		float ChanceAngryForGreed();  // 7365
		float ChanceDecayOverTime(float time, float half_life = 60.0f, float max_val = 1.0f, float min_val = 0.0f);  // 7386
		float ChanceRangeHigh(float stat, float stat_min = 0.0f, float stat_max = 100.0f);  // 7390
		float ChanceRangeLow(float stat, float stat_min = 0.0f, float stat_max = 100.0f);  // 7401
		void SetChanceHappy();  // 7417
		float GetChanceHappy();  // 7422
		float ChanceHappy();  // 7426
		void SetChanceAngry();  // 7490
		float GetChanceAngry();  // 7493
		float ChanceAngry();  // 7497
		void SetChanceAngryForUnfairness();  // 7521
		float ChanceAngryForUnfairness();  // 7524
		void SetChanceAngryForInjustice();  // 7546
		float ChanceAngryForInjustice();  // 7549
		void SetChanceDefiant();  // 7571
		float GetChanceDefiant();  // 7574
		float ChanceDefiant();  // 7578
		void SetChanceAfraid();  // 7615
		float GetChanceAfraid();  // 7619
		float ChanceAfraid();  // 7623
		void SetChanceAfraidSpontaneous();  // 7678
		void SetChanceScared();  // 7683
		float GetChanceScared();  // 7686
		float ChanceScared();  // 7690
		void SetChanceTerrified();  // 7729
		float GetChanceTerrified();  // 7732
		float ChanceTerrified();  // 7736
		void SetChanceCrushed();  // 7763
		float GetChanceCrushed();  // 7767
		float ChanceCrushed();  // 7771
		void SetChanceSad();  // 7805
		float GetChanceSad();  // 7808
		float ChanceSad();  // 7812
		void SetChanceSadForUnfairness();  // 7905
		float ChanceSadForUnfairness();  // 7908
		void SetChanceSadForInjustice();  // 7934
		float ChanceSadForInjustice();  // 7937
		void SetChanceProud();  // 7960
		float GetChanceProud();  // 7964
		float ChanceProud();  // 7968
		void SetChanceAshamed();  // 8002
		float GetChanceAshamed();  // 8006
		float ChanceAshamed();  // 8010
		void SetChanceAshamedSpontaneous();  // 8074
		void SetChanceShock();  // 8079
		float GetChanceShock();  // 8082
		float ChanceShock();  // 8086
		void SetChanceBroken();  // 8209
		float GetChanceBroken();  // 8212
		float ChanceBroken();  // 8216
		void SetChanceLoyal();  // 8249
		float GetChanceLoyal();  // 8252
		float ChanceLoyal();  // 8256
		void SetChanceCharmed();  // 8316
		float GetChanceCharmed();  // 8319
		float ChanceCharmed();  // 8323
		void SetChanceInlove();  // 8405
		float GetChanceInlove();  // 8408
		float ChanceInlove();  // 8412
		void SetChanceJealous();  // 8494
		float GetChanceJealous();  // 8497
		float ChanceJealous();  // 8501
		void SetChanceDepressed();  // 8568
		float GetChanceDepressed();  // 8571
		float ChanceDepressed();  // 8575
		void SetChanceInsecure();  // 8640
		float GetChanceInsecure();  // 8643
		float ChanceInsecure();  // 8647
		void SetChanceRecoverFromAngry();  // 8701
		float ChanceRecoverFromAngry();  // 8704
		void SetChanceRecoverFromAfraid();  // 8712
		float ChanceRecoverFromAfraid();  // 8715
		void SetChanceRecoverFromSad();  // 8728
		float ChanceRecoverFromSad();  // 8731
		void SetChanceRecoverFromAshamed();  // 8741
		float ChanceRecoverFromAshamed();  // 8744
		void SetChanceRecoverFromShock();  // 8754
		float ChanceRecoverFromShock();  // 8757
		void SetChanceRecoverFromBroken();  // 8770
		float ChanceRecoverFromBroken();  // 8773
		void SetChanceRecoverFromDepressed();  // 8792
		float ChanceRecoverFromDepressed();  // 8795
		void SetChanceRecoverFromInsecure();  // 8805
		float ChanceRecoverFromInsecure();  // 8808
		void SetChanceRecoverFromJealous();  // 8818
		float ChanceRecoverFromJealous();  // 8821
		void SetChanceRespectful();  // 8835
		float GetChanceRespectful();  // 8838
		float ChanceRespectful();  // 8842
		void SetChanceFightForPlayer();  // 8853
		float GetChanceFightForPlayer();  // 8856
		float ChanceFightForPlayer();  // 8860
		void SetChancePunishedMultiplier();  // 8870
		float ChancePunishedMultiplier();  // 8874
		void SetChanceRecentlyPunished();  // 8884
		float ChanceRecentlyPunishedInverted();  // 8888
		float ChanceRecentlyPunished();  // 8897
		void RegisterForUpdateChanceAngry();  // 8910
		void RegisterForUpdateChanceAfraid();  // 8914
		void RegisterForUpdateChanceTerrified();  // 8918
		void RegisterForUpdateChanceScared();  // 8922
		void RegisterForUpdateChanceAshamed();  // 8926
		void RegisterForUpdateChanceSad();  // 8930
		void RegisterForUpdateChanceShock();  // 8934
		void RegisterForUpdateChanceBroken();  // 8938
		void RegisterForUpdateChanceLoyal();  // 8944
		void RegisterForUpdateChanceInlove();  // 8948 (Papyrus also calls it RegisterForUpdateChanceInLove)
		void RegisterForUpdateChanceJealous();  // 8955
		void RegisterForUpdateChanceDepressed();  // 8959
		void RegisterForUpdateChanceAngryForUnfairness();  // 8963
		void RegisterForUpdateChanceAngryForInjustice();  // 8967
		void RegisterForUpdateChanceSadForUnfairness();  // 8971
		void RegisterForUpdateChanceSadForInjustice();  // 8975
		void RegisterForUpdateChanceRecoverFromAngry();  // 8979
		void RegisterForUpdateChanceRecoverFromAfraid();  // 8983
		void RegisterForUpdateChanceRecoverFromAshamed();  // 8987
		void RegisterForUpdateChanceRecoverFromSad();  // 8991
		void RegisterForUpdateChanceRecoverFromShock();  // 8995
		void RegisterForUpdateChanceRecoverFromBroken();  // 8999
		void RegisterForUpdateChanceRecoverFromJealous();  // 9003
		void RegisterForUpdateChanceRecoverFromDepressed();  // 9007
		void RegisterForUpdateChanceRespectful();  // 9011
		void RegisterForUpdateChanceFightForPlayer();  // 9015
		void RegisterForUpdateChancePunishedMultiplier();  // 9019
		void RegisterForUpdateChanceHappy();  // 9023
		void RegisterForUpdateChanceInsecure();  // 9027
		void RegisterForUpdateChanceRecoverFromInsecure();  // 9031
		void RegisterForUpdateChanceRunAway();  // 9035
		void RegisterForUpdateChanceRunAwayGang();  // 9039
		void RegisterForUpdateChanceProud();  // 9043
		void RegisterForUpdateChanceCrushed();  // 9047
		void RegisterForUpdateChanceDefiant();  // 9051
		void RegisterForUpdateChanceCharmed();  // 9055
		void RegisterForUpdateTrainingStatus();  // 9059
		void RegisterForUpdatePersonalityIndex();  // 9063
		void RegisterForUpdateSlaverStatus();  // 9067
		void UpdateRegistered();  // 9072
		void UpdateRegistered1();  // 9083
		void UpdateRegistered2();  // 9178
		bool RecoverFromSadByComfort();  // 9222
		bool RecoverFromShockByComfort();  // 9235

		// ----- part: training (MindTraining.cpp): 12128-13966 (HEXACO, facets, MOD_*, primary training), 13966-15933
		void CheckFacets(int itrait = -1);  // 12434
		float CheckValueFloat(float value, float max_value = 100.0f);  // 12597
		int CheckValueInt(int value, int max_value = 200000000);  // 12607
		float CheckBase(float value, float base);  // 12617
		void SetHEXACOValues(const std::vector<float>& TraitsArray);  // 12627
		bool SetHEXACOValue(int itrait, float value);  // 12637
		float HEXACO_Honesty();  // 12659
		void set_HEXACO_Honesty(float value);
		float HEXACO_Emotionality();  // 12671
		void set_HEXACO_Emotionality(float value);
		float HEXACO_eXtraversion();  // 12680
		void set_HEXACO_eXtraversion(float value);
		float HEXACO_Agreeableness();  // 12689
		void set_HEXACO_Agreeableness(float value);
		float HEXACO_Conscientiousness();  // 12698
		void set_HEXACO_Conscientiousness(float value);
		float HEXACO_Openness();  // 12707
		void set_HEXACO_Openness(float value);
		float PRISM_Wilfulness();  // 12722
		void set_PRISM_Wilfulness(float value);
		float PRISM_Toughness();  // 12731
		void set_PRISM_Toughness(float value);
		float PRISM_Sensuality();  // 12740
		void set_PRISM_Sensuality(float value);
		float PRISM_Submissivity();  // 12753
		void set_PRISM_Submissivity(float value);
		float PRISM_Boldness();  // 12762
		void set_PRISM_Boldness(float value);
		float PRISM_Smartness();  // 12771
		void set_PRISM_Smartness(float value);
		float MOD_SumAll();  // 12785
		void set_MOD_SumAll(float value);
		float GetDefaultModifiersSum();  // 12793
		float MOD_SkillAll();  // 12800
		void set_MOD_SkillAll(float value);
		float GetDefaultModifiersSkill();  // 12808
		std::string GetPersonalityType();  // 12813
		std::string GetTrainingDifficulty();  // 12820
		std::string GetSlaverProficiency();  // 12824
		bool SetFacetValue(int ifacet, float value);  // 12833
		bool SetInverseFacetValue(int ifacet, float value);  // 12843
		float MOD_Humility();  // 12853
		void set_MOD_Humility(float value);
		void UpdateDependenciesHumility();  // 12864
		float MOD_Mercy();  // 12871
		void set_MOD_Mercy(float value);
		float MOD_Insensitivity();  // 12879
		void set_MOD_Insensitivity(float value);
		void UpdateDependenciesInsensitivity();  // 12890
		float MOD_GreedAvoidance();  // 12894
		void set_MOD_GreedAvoidance(float value);
		float MOD_Greed();  // 12902
		void set_MOD_Greed(float value);
		void UpdateDependenciesGreed();  // 12913
		float MOD_Modesty();  // 12918
		void set_MOD_Modesty(float value);
		void UpdateDependenciesModesty();  // 12929
		float MOD_Sincerity();  // 12941
		void set_MOD_Sincerity(float value);
		void UpdateDependenciesSincerity();  // 12952
		float MOD_Fairness();  // 12957
		void set_MOD_Fairness(float value);
		float MOD_Criminality();  // 12965
		void set_MOD_Criminality(float value);
		void UpdateDependenciesCriminality();  // 12976
		float MOD_Panic();  // 12982
		void set_MOD_Panic(float value);
		void UpdateDependenciesPanic();  // 12993
		float MOD_Fearfulness();  // 12998
		void set_MOD_Fearfulness(float value);
		void UpdateDependenciesFearfulness();  // 13009
		float MOD_Bravery();  // 13016
		void set_MOD_Bravery(float value);
		float MOD_Sentimentality();  // 13025
		void set_MOD_Sentimentality(float value);
		void UpdateDependenciesSentimentality();  // 13036
		float MOD_Reactivity();  // 13041
		void set_MOD_Reactivity(float value);
		void UpdateDependenciesReactivity();  // 13052
		float MOD_Dependence();  // 13057
		void set_MOD_Dependence(float value);
		void UpdateDependenciesDependence();  // 13068
		float MOD_Anxiety();  // 13076
		void set_MOD_Anxiety(float value);
		void UpdateDependenciesAnxiety();  // 13087
		float MOD_Cool();  // 13093
		void set_MOD_Cool(float value);
		float MOD_Liveliness();  // 13104
		void set_MOD_Liveliness(float value);
		void UpdateDependenciesLiveliness();  // 13115
		float MOD_SelfEsteem();  // 13119
		void set_MOD_SelfEsteem(float value);
		void UpdateDependenciesSelfEsteem();  // 13130
		float MOD_Composure();  // 13138
		void set_MOD_Composure(float value);
		float MOD_Naivety();  // 13146
		void set_MOD_Naivety(float value);
		void UpdateDependenciesNaivety();  // 13157
		float MOD_Sociability();  // 13165
		void set_MOD_Sociability(float value);
		void UpdateDependenciesSociability();  // 13176
		float MOD_SocialBoldness();  // 13183
		void set_MOD_SocialBoldness(float value);
		void UpdateDependenciesSocialBoldness();  // 13194
		float MOD_Ingenuity();  // 13199
		void set_MOD_Ingenuity(float value);
		void UpdateDependenciesIngenuity();  // 13210
		float MOD_Gentleness();  // 13221
		void set_MOD_Gentleness(float value);
		void UpdateDependenciesGentleness();  // 13232
		float MOD_Patience();  // 13241
		void set_MOD_Patience(float value);
		float MOD_Impatience();  // 13249
		void set_MOD_Impatience(float value);
		void UpdateDependenciesImpatience();  // 13260
		float MOD_Flexibility();  // 13267
		void set_MOD_Flexibility(float value);
		void UpdateDependenciesFlexibility();  // 13278
		float MOD_Forgiveness();  // 13281
		void set_MOD_Forgiveness(float value);
		void UpdateDependenciesForgiveness();  // 13292
		float MOD_Empathy();  // 13302
		void set_MOD_Empathy(float value);
		void UpdateDependenciesEmpathy();  // 13313
		float MOD_Contentment();  // 13323
		void set_MOD_Contentment(float value);
		float MOD_Resentment();  // 13331
		void set_MOD_Resentment(float value);
		void UpdateDependenciesResentment();  // 13342
		float MOD_Dutifulness();  // 13350
		void set_MOD_Dutifulness(float value);
		void UpdateDependenciesDutifulness();  // 13361
		float MOD_Defiance();  // 13364
		void set_MOD_Defiance(float value);
		float MOD_Diligence();  // 13373
		void set_MOD_Diligence(float value);
		void UpdateDependenciesDiligence();  // 13384
		float MOD_Ease();  // 13391
		void set_MOD_Ease(float value);
		void UpdateDependenciesEase();  // 13402
		float MOD_Perfectionism();  // 13409
		void set_MOD_Perfectionism(float value);
		void UpdateDependenciesPerfectionism();  // 13420
		float MOD_Prudence();  // 13423
		void set_MOD_Prudence(float value);
		void UpdateDependenciesPrudence();  // 13434
		float MOD_Recklessness();  // 13444
		void set_MOD_Recklessness(float value);
		float MOD_Organization();  // 13453
		void set_MOD_Organization(float value);
		void UpdateDependenciesOrganization();  // 13464
		float MOD_Independance();  // 13471
		void set_MOD_Independance(float value);
		float MOD_Authority();  // 13479
		void set_MOD_Authority(float value);
		void UpdateDependenciesAuthority();  // 13490
		float MOD_Inquisitiveness();  // 13496
		void set_MOD_Inquisitiveness(float value);
		void UpdateDependenciesInquisitiveness();  // 13507
		float MOD_Appreciation();  // 13515
		void set_MOD_Appreciation(float value);
		void UpdateDependenciesAppreciation();  // 13526
		float MOD_Discernment();  // 13532
		void set_MOD_Discernment(float value);
		float MOD_Manipulation();  // 13540
		void set_MOD_Manipulation(float value);
		void UpdateDependenciesManipulation();  // 13551
		float MOD_Creativity();  // 13562
		void set_MOD_Creativity(float value);
		void UpdateDependenciesCreativity();  // 13573
		float MOD_Originality();  // 13581
		void set_MOD_Originality(float value);
		float MOD_Discipline();  // 13589
		void set_MOD_Discipline(float value);
		void UpdateDependenciesDiscipline();  // 13600
		float MOD_Vaginal();  // 13609
		void set_MOD_Vaginal(float value);
		void UpdateDependenciesVaginal();  // 13620
		float MOD_Intimidate();  // 13623
		void set_MOD_Intimidate(float value);
		void UpdateDependenciesIntimidate();  // 13634
		float MOD_Oral();  // 13637
		void set_MOD_Oral(float value);
		void UpdateDependenciesOral();  // 13648
		float MOD_Anal();  // 13651
		void set_MOD_Anal(float value);
		void UpdateDependenciesAnal();  // 13662
		float MOD_Controller();  // 13665
		void set_MOD_Controller(float value);
		void UpdateDependenciesController();  // 13676
		float MOD_Pretender();  // 13679
		void set_MOD_Pretender(float value);
		void UpdateDependenciesPretender();  // 13690
		float MOD_Orgasm();  // 13693
		void set_MOD_Orgasm(float value);
		void UpdateDependenciesOrgasm();  // 13704
		float MOD_Combat();  // 13711
		void set_MOD_Combat(float value);
		void UpdateDependenciesCombat();  // 13722
		float MOD_Addict();  // 13725
		void set_MOD_Addict(float value);
		void UpdateDependenciesAddict();  // 13736
		bool SetTrainingValue(int itrain, float value, float max_value);  // 13745
		float submission();  // 13755
		void set_submission(float value);
		void TrainSubmission(float base_amount);  // 13774
		float fear_training();  // 13791
		void set_fear_training(float value);
		void TrainFear(float base_amount);  // 13811
		float humiliation();  // 13823
		void set_humiliation(float value);
		void TrainHumiliation(float base_amount);  // 13842
		float anger_training();  // 13855
		void set_anger_training(float value);
		void TrainAnger(float base_amount);  // 13879
		float resignation();  // 13894
		void set_resignation(float value);
		void TrainResignation(float base_amount);  // 13921
		float respect_training();  // 13933
		void set_respect_training(float value);
		void TrainRespect(float base_amount);  // 13952
		float love_desire();  // 13968
		void set_love_desire(float value);
		float loyal_worship();  // 13983
		void set_loyal_worship(float value);
		float love_fascination();  // 13999
		void set_love_fascination(float value);
		float loyal_absolution();  // 14015
		void set_loyal_absolution(float value);
		float loyal_devotion();  // 14031
		void set_loyal_devotion(float value);
		float love_admiration();  // 14047
		void set_love_admiration(float value);
		float skill_enforcer();  // 14065
		void set_skill_enforcer(float value);
		void TrainSkillEnforcer(float base_amount);  // 14076
		float GetEnforcerModifier();  // 14087
		float skill_persuader();  // 14091
		void set_skill_persuader(float value);
		void TrainSkillPersuader(float base_amount);  // 14102
		float GetPersuaderModifier();  // 14113
		float skill_depraver();  // 14117
		void set_skill_depraver(float value);
		void TrainSkillDepraver(float base_amount);  // 14128
		float GetDepraverModifier();  // 14139
		float skill_predator();  // 14143
		void set_skill_predator(float value);
		void TrainSkillPredator(float base_amount);  // 14154
		float GetPredatorModifier();  // 14165
		float skill_slaver();  // 14169
		void set_skill_slaver(float value);
		void TrainSkillSlaver(float base_amount);  // 14180
		float GetSlaverModifier();  // 14191
		float skill_deceiver();  // 14195
		void set_skill_deceiver(float value);
		void TrainSkillDeceiver(float base_amount);  // 14206
		float GetDeceiverModifier();  // 14217
		float vaginal_training();  // 14223
		void set_vaginal_training(float value);
		void TrainVaginal(float base_amount);  // 14234
		float sex_training();  // 14244
		void set_sex_training(float value);
		float anal_training();  // 14260
		void set_anal_training(float value);
		void TrainAnal(float base_amount);  // 14271
		float oral_training();  // 14280
		void set_oral_training(float value);
		void TrainOral(float base_amount);  // 14291
		float pose_training();  // 14302
		void set_pose_training(float value);
		void TrainPose(float base_amount);  // 14310
		float house_training();  // 14319
		void set_house_training(float value);
		void TrainHouse(float base_amount);  // 14327
		float work_training();  // 14335
		void set_work_training(float value);
		void TrainWork(float base_amount);  // 14343
		float combat_training();  // 14351
		void set_combat_training(float value);
		void TrainCombat(float base_amount);  // 14364
		float timer_for_broken();  // 14378
		void set_timer_for_broken(float value);
		float timer_for_enslaved();  // 14397
		void set_timer_for_enslaved(float value);
		bool SetVirginityValue(int itrain, int value);  // 14424
		int virgin_status_vaginal();  // 14436
		void set_virgin_status_vaginal(int value);
		int virgin_status_gang();  // 14451
		void set_virgin_status_gang(int value);
		int virgin_status_anal();  // 14460
		void set_virgin_status_anal(int value);
		int virgin_status_oral();  // 14475
		void set_virgin_status_oral(int value);
		int virgin_status_same();  // 14490
		void set_virgin_status_same(int value);
		bool SetCounterValue(int itrain, int value);  // 14501
		int number_of_pain();  // 14511
		void set_number_of_pain(int value);
		int number_of_toldoff();  // 14528
		void set_number_of_toldoff(int value);
		int number_of_praise();  // 14546
		void set_number_of_praise(int value);
		int number_of_comfort();  // 14563
		void set_number_of_comfort(int value);
		int number_of_insult();  // 14579
		void set_number_of_insult(int value);
		int number_of_flatter();  // 14598
		void set_number_of_flatter(int value);
		int number_of_threat();  // 14616
		void set_number_of_threat(int value);
		int number_of_promise();  // 14629
		void set_number_of_promise(int value);
		int number_of_bondage();  // 14642
		void set_number_of_bondage(int value);
		int number_of_shame();  // 14658
		void set_number_of_shame(int value);
		int number_of_drug();  // 14674
		void set_number_of_drug(int value);
		int number_of_rape();  // 14690
		void set_number_of_rape(int value);
		int number_of_sex();  // 14710
		void set_number_of_sex(int value);
		int number_of_sexformoney();  // 14726
		void set_number_of_sexformoney(int value);
		int number_of_sexwithothers();  // 14742
		void set_number_of_sexwithothers(int value);
		int number_of_orgasm();  // 14758
		void set_number_of_orgasm(int value);
		int number_of_sexual_experiences();  // 14774
		void set_number_of_sexual_experiences(int value);
		int number_of_kinktrigger();  // 14791
		void set_number_of_kinktrigger(int value);
		int number_of_chat_feelings();  // 14807
		void set_number_of_chat_feelings(int value);
		int number_of_chat_personality();  // 14826
		void set_number_of_chat_personality(int value);
		int number_of_shock();  // 14846
		void set_number_of_shock(int value);
		int number_of_broken();  // 14863
		void set_number_of_broken(int value);
		int number_of_brainwashed();  // 14880
		void set_number_of_brainwashed(int value);
		int number_of_trainee();  // 14900
		void set_number_of_trainee(int value);
		int number_of_trainer();  // 14913
		void set_number_of_trainer(int value);
		int number_of_recruitedslavers();  // 14926
		void set_number_of_recruitedslavers(int value);
		int number_of_whoredslaves();  // 14939
		void set_number_of_whoredslaves(int value);
		int number_of_ransomedslaves();  // 14952
		void set_number_of_ransomedslaves(int value);
		int number_of_capturedslaves();  // 14965
		void set_number_of_capturedslaves(int value);
		int number_of_brokenslaves();  // 14978
		void set_number_of_brokenslaves(int value);
		int number_of_soldslaves();  // 14991
		void set_number_of_soldslaves(int value);
		int number_of_rapedslaves();  // 15004
		void set_number_of_rapedslaves(int value);
		int number_of_player_fling();  // 15017
		void set_number_of_player_fling(int value);
		int number_of_player_chat();  // 15032
		void set_number_of_player_chat(int value);
		int number_of_boughtslaves();  // 15047
		void set_number_of_boughtslaves(int value);
		float total_training();  // 15066
		void set_total_training(float value);
		float TotalTraining();  // 15084
		float total_love_feelings();  // 15089
		void set_total_love_feelings(float value);
		float TotalLoveFeelings();  // 15107
		float total_loyal_feelings();  // 15112
		void set_total_loyal_feelings(float value);
		float TotalLoyalFeelings();  // 15130
		void DisplaySkillMessage(std::string the_skill, float skill_before, float skill_after);  // 15136
		void DisplayTrainingMessage(std::string the_skill, float skill_before, float skill_after);  // 15182
		float GetSkillsDisciplineModifier(float amount);  // 15230
		void IncreaseAnger(float base_amount);  // 15245
		void IncreaseAngerForFriend(float base_amount);  // 15255
		void IncreaseAngerForGreed(float base_amount);  // 15265
		void TrainForWornDevice(float severity, int ireason);  // 15277
		float GetModifierByName(std::string the_mod);  // 15342
		float GetTrainingByName(std::string the_stat);  // 15355
		bool TrainFromArrays(float severity, std::string mod_arousal, const std::vector<std::string>& mod_stats, const std::vector<float>& mod_values);  // 15398
		void TrainForReason(float severity, int reason);  // 15475
		void TrainForKink(float amount, int ikink);  // 15567
		void TrainForPromiseOnEnd();  // 15589
		void TrainForBrokenSlave(RE::Actor* akVictimActor, float amount);  // 15657
		void TrainForRecruitedSlaver(RE::Actor* akVictimActor, float amount);  // 15666
		void TrainForWhoredSlave(RE::Actor* akVictimActor, float amount);  // 15675
		void TrainForCapturedSlave(RE::Actor* akVictimActor, float amount);  // 15684
		void TrainForSoldSlave(RE::Actor* akVictimActor, float amount);  // 15693
		void TrainForBoughtSlave(RE::Actor* akVictimActor, float amount);  // 15702
		void TrainForRansomedSlave(RE::Actor* akVictimActor, float amount);  // 15711
		void TrainForFriend(float amount, int reason, std::string type, std::string friend_name, std::string rel);  // 15720
		void TrainForLeash(float base_amount);  // 15769
		void TrainForfreedom(float base_amount);  // 15775
		void TrainForGreed(float base_amount);  // 15782
		void TrainForBondage(float base_amount);  // 15789
		void TrainForDiscipline(float base_amount);  // 15795
		void TrainAll(float amount);  // 15801
		void TrainAllTrainer();  // 15829
		void TrainTrainer();  // 15858
		void TrainSexTrainer();  // 15883
		void TrainHouseMistress();  // 15908

		// extra members a part needs (each part owns its own file; declarations only)
#include "MindMoods.inl"
#include "MindChances.inl"
#include "MindTraining.inl"
#include "MindInteract.inl"
#include "MindLife.inl"
#include "MindSex.inl"
	};

	// the mind of a captive (nullptr: no mind). Bind sets akRef to a_actor.
	Mind* Find(RE::Actor* a_actor);
}
