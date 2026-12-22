// Extra members of Mind for MindInteract.cpp (included inside struct Mind in MindState.h): DOM_Mind 8.5.6f
// interactions, praise and punishments (19938-21212), train after event (21212-21757), punishments (17609-17654),
// the rest of the reason functions (18631-19853), promises (17393-17609) and the weather (21757).

// ----- state (co-save 'MIND' v2) ---------------------------------------------------------------------------------
int         whipping_pain_damage{ 0 };    // 18650
int         cane_pain_damage{ 0 };        // 18651
int         slap_pain_damage{ 0 };        // 18652
int         whip_pain_damage{ 0 };        // 18653
std::string whipping_type{ "hit" };       // 18655
std::string current_punishment_type;      // 18658
bool        correct_cover_self{ true };   // 19363
std::array<float, 16> before_training{};  // 21214 (verbose trace only)

// ----- DOM_Core helpers (Mind.cpp: they read the reason tables) ----------------------------------------------------
static int                      core_GetJSONPunishmentReasonIndexByName(std::string_view a_reason);  // DOM_Core 2331
static int                      core_GetJSONPraisingReasonIndexByName(std::string_view a_reason);    // DOM_Core 2503
static int                      core_GetJSONNumberOfPraisingReasons();
static std::string              core_GetJSONPraisingTrainingCheckByIndex(int a_index);
static std::string              core_GetJSONPraisingArousalModifierByIndex(int a_index);
static std::vector<float>       core_GetJSONPraisingTrainingValuesByIndex(int a_index);
static std::vector<std::string> core_GetJSONPraisingTrainingStatsByIndex(int a_index);
// DOM_Core 963-1028: the aggressor's skill modifiers (player: its own mind, a captive: its mind, else its skill faction)
float core_GetPersuaderModifier(RE::Actor* a_abuser);
float core_GetDepraverModifier(RE::Actor* a_abuser);
float core_GetSlaverModifier(RE::Actor* a_abuser);
float core_GetDeceiverModifier(RE::Actor* a_abuser);
// DOM_Core 824-962: TrainSkill<skill>(akAbuser, amount); a_skill = training index 12 enforcer .. 17 deceiver
void core_TrainSkill(RE::Actor* a_abuser, int a_skill, float a_amount);
static float core_GetTrainingSpeed(RE::Actor* a_abuser);  // DOM_Core 1030
static std::string core_text(std::string_view a_member);   // a DOM01 string property (DefaultPunishmentType, ...)

// the pattern every interaction ends with: the aggressor's mind trains its skill and notes a praise reason and a kink;
// an aggressor without a mind (the player, another NPC) trains through DOM_Core
void TrainAggressor(RE::Actor* akAbuser, int a_skill, float a_amount, int a_praise, int a_kink, float a_kinkWeight);
Mind* OtherMind(RE::Actor* a_actor) const;  // DOM01.GetActorMind (nullptr for the player and for this captive itself)

// DOM_Actor pieces the interactions call on the same alias (Interactions.cpp)
void        aa_SetAsVictim(int type);   // A 9948 -> DOM_Core.SetAsVictim 10462
void        aa_UnsetAsVictim();         // A 9952
void        aa_CorrectBehaviour(RE::Actor* akAbuser, int reason, bool do_follow);  // A 13470
std::string aa_GetBehaviourString() const;  // A 18251 and the state overrides
float       aa_GetBehaviourModifier() const;
bool        aa_TrainFriends(int reason, std::string_view type, float base_amount);  // A 9908 (friends are not ported)
bool        aa_is_whipped() const;
bool        aa_is_slapped() const;
bool        aa_is_caned() const;
void        aa_HasChatWith();  // DOM_PlayerAlias.HasChatWith (lovers nearby: not ported, logged)
void        aa_Anim_Stagger();  // A 8344
void        aa_Anim_GetPlayerHug();  // A 8996 (not ported: logged)
void        aa_EndPunishmentState();
void        aa_HandleWeatherOnUpdate();  // A 3925 (from OnUpdate)  // A 12961-12964: is_slapped / is_whipped / is_caned / pain_giver cleared

// ----- interactions (19938-21212) ----------------------------------------------------------------------------------
void        StartPricing(RE::Actor* akAbuser);                              // 19940
int         StartComfortingWith(RE::Actor* akAbuser, std::string type);     // 20279
std::string GetBestFlatter();                                               // 20382
bool        StartFlatteringWith(RE::Actor* akAbuser, std::string type);     // 20403
int         GetMinimalTraining();                                           // 20486
std::string GetBestInsult();                                                // 20541
bool        StartInsultingWith(RE::Actor* akAbuser, std::string type);      // 20562
bool        StartInsultCrying();                                            // 20673
bool        StartThreatening(RE::Actor* akAbuser, std::string the_reason);  // 20695
void        StartChattingPersonality(RE::Actor* akAbuser, RE::TESFaction* contrl_faction, int itrait, float base_amount);  // 20721
void        StartChattingFeelings(RE::Actor* akAbuser, RE::TESFaction* contrl_faction, int itrait, float base_amount);     // 20846
bool        StartScolding(RE::Actor* akAbuser, std::string the_reason);                    // 20934
bool        StartPraising(RE::Actor* akAbuser, std::string the_reason, std::string type);  // 20980
bool        StartPunishing(RE::Actor* akAbuser, std::string the_reason, std::string type); // 21008
bool        StartPunishingByIndex(RE::Actor* akAbuser, int ireason, std::string type);     // 21026
void        EndPunishing(RE::Actor* akAbuser, std::string type);                           // 21116
// a "rape" / "sex" punishment whose scene never started: EndPunishing's resets without its training (MindInteract.cpp)
void        CancelPunishing(RE::Actor* akAbuser);
bool        StartUndressing(RE::Actor* akAbuser) { return StartUndressingImpl(akAbuser); }  // 19995 (the mind's answer; Clothes strips)
bool        StartUndressingForced(RE::Actor* akAbuser)                                      // 19968
{
	StartUndressingForcedImpl(akAbuser);
	return false;
}

// ----- train after event (21212-21757) -----------------------------------------------------------------------------
void PrintTrainingBefore(std::string type, float severity, std::string reason);  // 21223
void PrintTrainingAfter(std::string type, float severity, std::string reason);   // 21251
void TrainAfterPunished(RE::Actor* akAbuser, float severity, int reason, std::string type);  // 21311
void TrainAfterScold(RE::Actor* akAbuser, float amount, int reason);  // 21457
bool TrainAfterPraise(float amount, int praise_reason, std::string type);  // 21531
void TrainForWeather(int weatherType);  // 21759

// ----- punishments and hits ----------------------------------------------------------------------------------------
void HandlePunishmentOnHit(RE::Actor* akAbuser, RE::TESForm* akSource);  // 15935

// ----- reasons (18631-19853, the part not in the core) -------------------------------------------------------------
int         GetNumberOfNextPunishmentReasons();   // 19011
int         GetNumberOfExtraPunishmentReasons();  // 19029
int         HasExtraPunishmentForBad();           // 19043
bool        HasExtraPunishmentForPosture();       // 19065
bool        HasExtraPunishmentForCrying();        // 19078
bool        HasExtraPunishmentForAngry();         // 19091
std::string GetNextPunishmentReason(int islot);   // 19115
int         GetAnyPunishmentReason(std::string the_reason);  // 19120
int         GetVeryImportantNextPunishmentReason();  // 19198
int         GetMajorNextPunishmentReason();          // 19213
int         GetAnyNextPunishmentReason();            // 19228
std::string GetNextPunishmentReasons();              // 19243
bool        IsPunishingFor(int ireason);             // 19332
void        RemoveNextPunishmentReason(int old_reason);  // 19365
std::string GetLastPunishmentReasonString();  // 19399
std::string GetLastToldOffReasonString();     // 19403
std::string GetWarnPunishmentReasonString();  // 19407
int         GetNumberOfNextPraiseReasons();   // 19598
int         GetNumberOfExtraPraiseReasons();  // 19613
int         HasExtraPraiseForGood();          // 19621
bool        HasExtraPraiseForCrying();        // 19643
bool        HasPraiseReason(int the_reason);  // 19656
std::string GetNextPraiseReason(int islot);   // 19670
int         GetNextPraiseReasonByIndex();     // 19704
int         GetVeryImportantNextPraiseReason();  // 19734
int         GetMajorNextPraiseReason();          // 19749
int         GetAnyNextPraiseReason();            // 19764
std::string GetNextPraiseReasons();              // 19779
void        RemoveNextPraiseReason(int old_reason);  // 19821

// ----- promises (17393-17609) --------------------------------------------------------------------------------------
bool PromiseWasKept();                         // 17413
void TrainForPromiseOnUpdate(std::string oath);  // 17440
bool StartPromising(RE::Actor* akAbuser, std::string oath);  // 17467
bool SetPromise(std::string oath);               // 17490
void ClearPromise();                             // 17514
bool ChangePromise(std::string new_oath);        // 17522
bool RenewPromise();                             // 17554
void CancelPromise();                            // 17587
