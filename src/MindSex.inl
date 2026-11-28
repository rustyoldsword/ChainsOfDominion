// Extra members of Mind for MindSex.cpp (included inside struct Mind in MindState.h): Diary of Mine 8.5.6f DOM_Mind
// arousal and orgasm (9623-9757), virginity (9921-9995), events and sex (10011-11739), the undress / redress before
// and after sex and bathing (16530-16627) and bathing (20064-20277); plus the DOM_Actor state of the same alias that
// these read (A 7902-7991, 23400-23720). Contract: docs-sex-contract.md (copy root). Main thread only.
//
// arousal_factor_ / is_aroused_for_ / is_enraptured_for_ / block_orgasm / block_orgasm_player are declared in
// MindState.h (the mood code reads them); they are saved from 'MIND' v4 on.

// ----- DOM_Mind state (10052-10069, 10381-10417, 10951): one scene, not saved ---------------------------------------
bool hadOralSex{ false }, hadAnalSex{ false }, hadVaginalSex{ false };
bool sex_is_non_consensual{ true }, sex_is_dominant{ false }, sex_is_threesome{ false }, sex_is_interracial{ false };
bool sex_with_player{ true }, sex_with_animal{ false }, sex_with_undead{ false }, sex_with_creature{ false }, sex_with_animunculi{ false };
bool sex_with_taboo{ false }, sex_with_inlaw{ false }, sex_with_relative{ false };
bool sex_active{ false };
// had_orgasm_ is DoM's "had_orgasm" (10381); the trailing "_" keeps it apart from OnEndSex's parameter of the same name
bool had_orgasm_{ false }, had_separate_orgasm{ false }, had_handle_orgasm{ false }, had_slso{ false };
bool ostim_driven{ false }, ostim_acts_pending{ false };
int  ostim_thread_id{ -1 };
bool armed_vaginal{ false }, armed_anal{ false }, armed_oral{ false }, armed_same{ false }, armed_gang{ false };
std::vector<std::string> sex_global_tags;
bool sex_orders_saved{ false };  // was_should_* hold the orders of the running scene / bath (see RedressAfterSex)

// ----- DOM_Actor state of the same alias (A 23400-23422, 23402-23417): one scene, not saved --------------------------
bool        act_was_sexlab_started{ false }, act_was_sexlab_ended{ false };
bool        act_has_sex_with_player{ false }, act_has_sex_alone{ false }, act_has_sex_for_money{ false };
bool        act_canAnimateSexlab{ true }, act_canIdleSexlab{ true };  // A 123-146 (the backing variables)
std::array<RE::FormID, 4> act_partners{};  // A 23407 actorPartners: other captives in the scene (their actors)
int         act_nbSexPartners{ 0 };
RE::FormID  act_sexpartner{ 0 };  // A 23416 actor_sexpartner (any actor)
RE::FormID  act_sextrainer{ 0 };  // A 23406 actor_sextrainer (a captive)
bool        act_was_partner_ended{ false };
std::string act_SexlabAnimIn, act_SexlabAnimOut;  // A 23403-23404
bool        act_is_bathing{ false };              // A 21844 __is_bathing (the faction DOMActionBathing mirrors it)

// ----- arousal and orgasm (9625-9757) ------------------------------------------------------------------------------
float arousal_factor() const { return arousal_factor_; }  // 9626
void  set_arousal_factor(float value);                    // 9630
int   is_aroused_for() const { return is_aroused_for_; }  // 9637
void  set_is_aroused_for(int value);                      // 9641
int   is_enraptured_for() const { return is_enraptured_for_; }  // 9652
void  set_is_enraptured_for(int value);                         // 9656
bool  IsAroused();                                               // 9666
void  IncreaseArousalMagic(float amount);                        // 9736

// ----- virginity (9921-9995) ---------------------------------------------------------------------------------------
void RecoverVirginity();  // 9921
void RestoreVirginity();  // 9954

// ----- events and sex (10013-11739) --------------------------------------------------------------------------------
void RegisterModEvents();        // 10013 (the SexLab / OStim events are one native sink here: nothing to register)
void UnregisterModEvents();      // 10021
void RegisterForSexEvents();     // 10025
void UnregisterForSexEvents();   // 10039
void BlockOrgasm();              // 10071
void BlockPlayerOrgasm();        // 10075
// 10150 handleOnSexStart(controller): what the controller gave DoM, read natively from the scene
void handleOnSexStartImpl(RE::Actor* akOther, bool isVictim, bool hasPlayer, bool hasSexAlone, const std::vector<RE::Actor*>& positions);
void handleSexStart(bool isVictim, const std::vector<std::string>& anim);  // 10221
bool HasArmedAct();             // 10418
void ClearArmedActs();          // 10422
void DemoteUnarmedPendings();   // 10432
void SetOStimDriven(bool value);  // 10450
void BeginOStimThread(int TID);   // 10468
bool HasOStimThread(int TID);     // 10504
void RegisterOStimAct(bool isVaginal, bool isAnal, bool isOral, bool isOralVirginity, bool isSameSex, bool hasPlayer, int TID);  // 10523
bool PromoteVirginity(std::string vtype, bool HasPlayer);  // 10581
void ApplyOStimSexTraining();     // 10653
void FinishOStimThread();         // 10694
void handleSeparateOrgasm(RE::Actor* a_orgasming, bool hasPlayer);  // 10708 handleSeparateOrgasmEvent
void handleSexOrgasm(bool HasPlayer);  // 10741
void SetSexTags(const std::vector<std::string>& anim);  // 10952
std::vector<std::string> GetSexTags();  // 10957
void handleSexEnd(const std::vector<std::string>& anim, bool HasPlayer);  // 10961
void StartSexualAbuse();  // 11322
void TrainAfterSex(float multiplier, float trainCount);  // 11332
bool IsArousedAfterSex(float base_chance);    // 11388
bool IsArousedAfterShame(float base_chance);  // 11429
void IsArousedSpontaneously(float base_chance);  // 11469
bool IsOrgasmingAfterArousal(float base_chance);  // 11502
void SetAllowOrgasm();  // 11708

// ----- undress / redress (16534-16627) -----------------------------------------------------------------------------
void UndressBeforeSex(RE::Actor* akAbuser, bool do_aggro);  // 16534
void RedressAfterSex(RE::Actor* akAbuser);                  // 16566
void UndressBeforeBathing();                                // 16593
void RedressAfterBathing();                                 // 16611

// ----- bathing (20064-20277) ---------------------------------------------------------------------------------------
bool StartBathing(RE::Actor* akAbuser, std::string wash_type);    // 20064
bool StartBathActor(RE::Actor* akAbuser, std::string wash_type);  // 20157
bool StartBathClient(RE::Actor* akAbuser, std::string wash_type); // 20218

// ----- DOM_Actor pieces of the same alias the sex code calls (A 7873-7991, 23424-23720) -----------------------------
bool       aa_canAnimate();        // A 149 canAnimate (3D, not in a SexLab / OStim scene, not mounted, not in a paired animation)
bool       aa_canAnimateSexlab();  // A 136
bool       aa_canIdleSexlab();     // A 124
void       aa_OnSexEnd();                                                      // A 7902
void       aa_OnSexStartAlone();                                                 // A 7909
void       aa_OnSexStart(Mind* akPartner, bool hasPlayer, bool isNotConsensual);  // A 7921 (akPartner: another captive)
void       aa_OnSexStartPlayer(bool isNotConsensual);  // A 7921 with the player as partner (the player has no DOM_Actor here)
void       aa_OnSexStartNPC(RE::Actor* akPartner, bool hasPlayer, bool isNotConsensual);  // A 7951
void       aa_OnSexStartOnNPC(RE::Actor* akPartner, bool hasPlayer, bool isDominant);     // A 7973
void       aa_Anim_Orgasm();                                                     // A 7873
void       aa_SexlabPlayOrgasm(bool isVictim);                                   // A 23708
bool       aa_IsSceneReallyPenetration();                                        // A 23424
int        aa_GetSexPartnerGender();                                             // A 23451
bool       aa_IsSceneReallyInMouth();                                            // A 23464
bool       aa_IsSceneReallySameSex();                                            // A 23497
void       aa_ClearSexPartners();                                                // A 23537
Mind*      aa_GetSexPartner(int idx);                                            // A 23550
Mind*      aa_GetSexTrainer();                                                   // A 23557
RE::Actor* aa_GetCurrentSexTrainer();                                            // A 23561
RE::Actor* aa_GetActorPartner();                                                 // A 11040
void       aa_SetActorPartner(RE::Actor* a_partner);                             // A SetActorPartner
void       aa_AddSexPartner(Mind* akAnotherActor);                               // A 23574
void       aa_SetSexPartner(Mind* akAnotherActor);                               // A 23593
void       aa_SexlabEndSexPartners();                                            // A 23615
void       aa_SexlabEndScene();                                                  // A 23631
void       aa_ResumeBehaviour();                                                 // A ResumeBehaviour (the held pose / the package)
void       aa_TryApplyBlush();   // A 16538 (overlays are not ported: logged)
void       aa_TryRemoveBlush();  // A 16569
void       aa_TryApplyDrool();   // A 16591
void       aa_TryRemoveDrool();  // A 16618
void       aa_ChooseAnswerAroused();  // A ChooseAnswerAroused (alias answers are not ported: logged)
