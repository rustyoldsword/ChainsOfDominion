# docs-core-contract - DOM_Core, DOM_Keys, DOM_SlaveManager, DOM_PlayerAlias (Diary of Mine 8.5.6f)

Every function of the four scripts that had no native handler on 27.11, with its DoM lines (C = DOM_Core.psc, K = DOM_Keys.psc,
SM = DOM_SlaveManager.psc, P = DOM_PlayerAlias.psc), who calls it in 8.5.6f (fragments, effects, perks, other scripts, other mods)
and what it routes to natively. Port notes: PORT-NOTES-core.md. Source: mods\PAH Diary Of Mine\Scripts\Source.

## DOM_Core, library part (C 700-7555) - Fork C (src\CoreLib.cpp, src\CoreInfo.cpp)

Callers: "frag" = pass-through fragment / other mod's script (runs in game), "int" = only DoM's own (now native)
scripts, "eng" = engine event. Route = what the native does.

| Function(s) | C lines | Callers | Route |
|---|---|---|---|
| OnInit, OnPlayerLoadGame, OnGameReload, OnBootstrap, OnPlayerLoadInit, OnPlayerLoadReInit, Initialize | 1218-1800 | eng, other mods (bh_mcm, Apropos2), int | CoreLib::Initialize (soft forms, HSH/AYGAS/Leash globals, hose keyword, alcohol list, slap tool, spells, followers); also from main OnGame |
| OnUpdate | 1559 | eng | Quiet (re-registration only) |
| OnMenuOpen / OnMenuClose | 1262 / 1268 | eng | close of RaceSex Menu -> DOM_PlayerAlias.UpdatePlayerIdentity (+ native menu sink) |
| DisplayGameMessage, isOnDOMInit, ReCheck, ClearAliases, GetVersion | 1287-1556, 1214 | int | no box / false / forwards once / alias clears forwarded / DOM_Version |
| SetFollowCounters, SetFollowersMainGenderType, AddSlaveFollower, RemoveSlaveFollower | 717-776 | int (DOM_Actor) | recount following captives -> DOM_FollowersMainGenderType (also every 2 s) |
| PlayerHasSold/SoldAtAuction/Bought/BoughtAtAuction | 782-797 | int | Papyrus call DOM_PlayerAlias.Has* on the player alias |
| RetrieveSkill* (6) | 805-822 | int (DOM_PlayerAlias) | Mind::player_GetSkills |
| GetFeeForRecruiting | 1037 | frag DOMThugHire, DOMThugOffer | relationship + DOMPotentialSlaverFaction |
| IsWeaponCaptureAllowed | 1055 | frag DOMMagicSpellBound | keywords + Forbid*/Weapons* settings |
| Get*FactionByIndex (4), SetFilterKink, get:kinksFilterFemale/Male | 1111-1158 | int (DOM_Mind, MCM) | DOMList*Factions; filter arrays |
| GetActorType, GetActorRace, GetActorGender, GetActorGenderByString | 1573-1674 | int | keywords, Personality::RaceIndexOf, Sex::GetGender, DOMActorGender |
| GetJSON* (86: kink / punishment / praise reasons and types), SetJSON* (4) | 1897-2626 | int | Mind.cpp reason tables (+ReasonIndexByKey), Interactions::JsonTypes, no-op fillers |
| RegisterSpells, RegisterPerks, UnregisterPerks, CheckPlayersEquipment | 2628-2721, 3260 | int (MCM) | the player's spells / perks / slap tool per settings |
| GetSlaveManagerIndex, AddSlaveManager, get:DOMExtraMng | 2724-2745 | other mods | remembered quests; None |
| GetMindFromActor, GetActorMind, ClearSelectedActor, GetActorFromBase, GetSlaver | 2747-2823, 3009 | int | DOM_Mind / DOM_Actor objects of the alias slots |
| CheckDistanceToCell | 2772 | none | Quiet |
| DOMToHSH, DOMToHSHome, HSHToDOM, HSHToPAH, ReleaseFromCart | 2910-2948, 3105 | frag DOMSlaveTransferToHSH(ome), DOMSlaveBackToDOM/PAH | Home Sweet Home / slave cart scripts by name (soft) |
| ReleaseActor, ReleaseSlave, ReleaseSlaver, ReleaseNotPlayerSlave, Release*Alias (4) | 3032-3201 | frag DOMQuestEndSlave, other mods (BB, Sucubus, Fellglow, wseffect) | Captivity::Release; DOM_SlaverManager.ReleaseAlias; DOM_PAH.ReleaseSlave; HSH PAHOCampOps |
| IsWithPlayer, IsObjectWithPlayer, IsTogetherWith, isInDungeon, isInCity, isAJail, IsWorkplaceBusy | 3296-3430 | int | distances, location / reference keywords, ActorAlias workplaces |
| IsANarcotic, FindAlcoholInInventory, GetFormAlcoholLevel, UpdateAlcoholList, hasWaterKeyword | 3432-3551 | int | forms / names / AlcoholicDrinksExtendedList / water keywords |
| isAPlayerSlave ... isASlaverNotPlayer (10), GetSlaveType | 3553-3754 | frag DOMTrainingInfoEffectScript (GetSlaveType), int | DoM factions + PAH / ZaZ / HSH / AYGAS factions (soft) |
| DOMBasicInfo, DOMMoodInfo | 3796-3840 | frag DOMMoodInfoEffect | CoreInfo message builders, mind chances |
| GetMaxRelationShip, SetMinRelationShip, IncrementRelationShip | 3842-3882 | int (+ Interactions DOMInfoNPCTraits1/Feelings1) | mind relationship or own base only |
| DOMInfoNPCTraitsAdjust, DOMNPCTrainingRandom, DOMInfoNPCTrainingAdjust | 4128-4553 | int; Interactions ChatTraits/ChatFeelings fallback (frag DOMInfoNPC*/DOMInfoSlave*) | NPC without a mind: trait / training factions, chat counters, relationship |
| GetPersonalityIndexNPC + 12 trait helpers, GetDifficultyLevel, GetPersonalityType, GetTrainingDifficulty, GetSlaverProficiency, DifficultyMessage | 3884, 4806-5143 | int (DOM_Animator, DOM_Mind) | Personality traits / facets, Descriptions.json |
| DOMTrainingMessage, NPCTrainingMessage, GetTrainingMessage | 4657-4804 | frag DOMTrainingInfoEffectScript | the training report |
| GetStatusMessage, GetBehaviourMessage, GetRaceMessage*, GetMoodMessage, GetMood | 5146-5473 | int | DoM factions, ActorAlias trainer/target |
| GetNPCFeelMessage, GetFeelMessage, GetTraitMessage, SetStrMessagesFromFile | 5525-5672 | int | Diary::detail::Data() text tables |
| ActorMoodMessage, DOMTrainingCounterMessage, ActorStatsMessage, date-in-days (6), DOMTrainingStatsMessage, DOMFeelingStatsMessage, GetTraitsMessage, GetKinkMessage, GetFriendMessage, TraitsVerboseMessage, Check*ModifiersToString, TraitsSlaveMessage | 5964-7107 | int | counters, Util feelings lines, mind kinks, ActorAlias friends, facets |
| SendNotification* (6), DisplayMessage | 7109-7196 | int (many) | HUD line gated by MessageLevel0..5 |
| InitMessageWidgets, ClearWidgetSections, FindWidget, UpdateAllWidgetPositions, UpdateWidgetPosition, GetReferencePos, GetOffsetPos | 7202-7552 | int (MCM) | Quiet: no message widget drawn |

## DOM_Core 7555-11029 and DOM_SlaveManager (src\CoreFamily.cpp)

| Function (DoM line) | Callers in 8.5.6f | Routed to |
|---|---|---|
| HasSpouse/HasLover/HasFamily/IsFamily/IsFriend/IsLover/IsCourting/IsCourted/IsSpouse/Is<kin> (C 7558-7776) | DOM_Actor, DOM_Generator, DOM_Diary, DOM_Sexlab (native) | BGSRelationship records of the bases, association = DOM_Core pXxx property |
| GetFriendshipType (C 7778) | DOM_Actor, DOM_Diary, DOM_Generator, DOM_Sexlab, SM 731 | same, types 0-22 as DoM |
| FillNearbySlavesAndActors, ActorHasFamilyNearby, SlaveHasFamilyNearby, mightHaveFamilyOrFriend, isFamilyOrFriend, IsToCheckForFamily, IsFollower, IsWaitingForPlayer, Add/RemoveFromFollowersList (C 7866-8197) | DOM_Core itself, DOM_MCM | native lists in CoreFamily (player's cell) |
| get:nearby_actors / nearby_followers / all_followers / nearby_family | DOM_MCM | Actor[] from the native lists |
| get:nearby_slaves / nearby_slaves_pwf / nearby_actors_family | nobody | None |
| CheckForFamilyAround, NPCClear/Start/Stop/CheckForceGreet (C 8200, 8637-8686) | DOM_Mind (native stub), DOM_Core | fSlave / fFamily aliases + ActorUtil override DOMFamilyForceGreet |
| NPCFamilyKeep/Accept/Fear/RecruitOffer/Recruit/Offer/Pay/RansomOffer/RansomPay/Free/ForgetIt/Abduct (C 8251-8635) | fragments DOMInfoFamily*, DOMNPCFamilyAbductRespectful | CoreFamily (gold, history ranks, Mind mood / skills, DOMInfoNPCTrainingAdjust by name, Captivity::Release, Capture::Try, DOM_Keys.DOMActorEnslave by name, DOM_SlaverManager.Recruit by name) |
| SlaveFamilyCheck / SlaveFamilyRansom (C 3205 / 3235, SM 720 / 746), SlaveFamilyAdjustRelationShip (SM 781) | fragments DOMSlaveFamilyCheck / DOMSlaveFamilyRansom, DOM_Keys | slave_tmp / family_tmp aliases, DOMFamilyRansomMessage |
| ReCheckFollowFriendships / ReCheckDistantFriendships (C 8689 / 8753) | DOM_Core | ActorAlias::FriendshipTick |
| TrainWitnesses (C 8809) | DOM_Actor | DOM_Actor.TrainWitness by name |
| CloneOrNot / CloneActor / CloneAndCopyActor / ReCloneActor / prepareClone / copy* / transferNode / cleanActor (C 8846-9345, 9720-9760, 9990) | SM, slaver manager, fragment DOMSlaveReclone | no clones: original kept (clean steps only) |
| GetPreviousOccupation, GetOBodyPreset, SetOBodyPreset, NameGenerator, GetValidActorBase, IsSimilarActorBase, CheckSameActorBase, CheckNiOverride | DOM_MCM, SucubussLayerMainScript, DOM_Core | native |
| Read/WriteSaveFactions, SaveFactions1/2, RestoreFactions, RemoveFromEnemyFactions, IsEnemyFaction, CleanFactions, SetMoodFaction, PrintAllFactions, CheckGender (C 9136, 9349-9850, 10203) | DOM_Actor, DOM_Core, SM | native (SaveFactions.json) |
| MoveActorToDOMx / MoveActorToPAH / MoveActorToDOM / MoveNPCToDOM / AddSlave / AddSlaver (C 9851-9950, 10559) | fragments DOMSlaveMoveTo*, other mods (BB_Access_DOM, wseffect*, SucubussLayer*) | SM AddActor = Captivity::Enslave; DOM_PAH / DOM_SlaverManager by name |
| CommandDoCombat / CommandNoLongerDoCombat (C 9952) | fragments DOMSlaveOrderFight / DontFight | Mind should_fight_for_player |
| VictimState, isVampire, GetWeatherType, GetActorToJoin, DoActorToJoinSexlab (C 9962-10454) | fragments DOMInfoSexWith*, DOMInfoRapeWith, DOMPAHSlave*; DOM_Actor | native; join slot from Sex.cpp; StartSexWithNPC / 3ANP by name |
| ResetPoseMarkers, IsLeashPointInUse, LeashPointInUse, ClearLeashPoint (C 10568-10640) | DOM_MCM, DOMLeashPointScript | ActorAlias pose markers; leash points never in use |
| SummonSlaves / Slavers / RunnerSlaves / FollowerSlaves / FollowerSlavers / Followers / AllFollowers, IsToBeSummoned, IsARunner (C 10643-10827) | magic effects DOMMagicSummon* | MoveTo; DOM_PAH summons by name |
| SendDOMOrder, HudNotification, LogInfo, LogTrace, LogAnim, DoLocationChange (C 10829-10864) | DOM_Actor, DOM_Keys, DOM_PlayerAlias | DOM_SendEvt by name; log; CoreFamily::DoLocationChange |
| OnLeashPulled / OnLeashRagdollPulled, Register*/Unregister* events (C 10950-11029) | LeashFramework mod events | native ModCallbackEvent sink; registrations Quiet |
| DOM_SlaveManager: Initialize, RegisterForBootstrap, GetActorCount, GetMaxActorCount, ClearAliases, GetActorByIndex, GetActorFromBase, GetActorIndex, GetAliasIndex, GetActorAlias(Forced), GetEmptyAliasIndex, Lock/UnlockActor, MakeActorPlayerFriend, AnimActor, AddActor, ReleaseActor, ReleaseAlias, CheckActorAliases, UpdateActorArray, ReCheck, SetNewOwner, Set/GetActiveFurniture, CheckSlaveNames, Log*, HudNotification (SM 41-882) | DOM_Core, DOM_Keys, DOM_Diary, DOM_MCM, DOM_PAH, DOM_Sexlab, DOM_Actor (native); fragments DOMQuestKimliEnslave (SetActiveFurniture), DOMQuestEndSlave / bb_hookerFree_tif / other mods (ReleaseActor, AddActor) | Captivity's 128 slots, Registry, co-save CFAM |

## DOM_Keys (Diary of Mine 8.5.6f DOM_Keys.psc, 11379 lines; K <line>) - src\CoreKeys.cpp

DOM_Keys sits on DOM02Topic (0ED87C) next to DOM_SlaveManager, DOM_Interactor, DOM_Dialogue. All its functions are natives.
Callers outside the core scripts (fragments that stay Papyrus): DOMMagicAbuseMenu -> DOMDoCallMenu; DOMSlavePunishNotRespectful
-> DOMDoChoke; DOMSlaveDrinkAlcohol / LashPotion / LustPotion / MindPotion / Narcotic / Potion -> DOMDoDrink(type);
DOMSlaveGrabBack / Floor / Front -> DOMDoGrab(type); DOMSlaveOrderLeash -> DOMDoLeash; DOMSlaveOrderUnLeash -> DOMDoUnleash;
DOMNPCHug -> DOMDoNPCPlayerHug; DOMInteractionPerk / DOMNPCInBag / DOMSlavePutInBag -> DOMDoPutInBagActor;
DOMBodyBagPerk -> DOMDoTakeOutOfBag; DOMSlaveKissVampire -> DOMDoVampireKiss. Everything else is reached from DOM_Keys itself
(menus, hot keys), from other core scripts (all native) or from the slave panel (legacy\Actions.cpp routes).

| DoM function (K line) | What it does | Routes to |
|---|---|---|
| OnKeyDown 465 (Quiet in Capture.cpp) | hot keys | 36 Input::Bind in CoreKeys (+ the 5 bound by Captivity / Clothes / Capture) |
| Initialize 207, registerKeys 292, refreshKeys 421, Register/UnRegister For Tieup/Untie AnimationEvent 11000-11045 | Papyrus registrations | log / Quiet |
| ClearAliases 236 | SlaveSelectTarget aliases holding the actor | alias Clear |
| GetCurrentCrosshairActor 426, GetCurrentCrosshairBurlapSack 453 | crosshair with HUD line | crosshair pick |
| isADOMSlave 764, isADOMTrainer 771, isADOMActor 781 | faction tests | Registry |
| DOMDoCall{,Slave,Trainer,Slaver,NPC,Group}Menu 793-1140 + Show 823-1118 | the call wheels | menu engine |
| DOMDoOrderMenu 1142 / ShowDOMOrderMenu 1199 | inventory, follow, stand, wait, favor, bag/untie, tie-up, pose | DOM_Keys orders (Captivity / ActorAlias), BagOrder, FavorOrder |
| DOMDoAbuseMenu 1303, DOMDoNPCAbuseMenu 1346 + Show 1370-1571 | punish, upkeep, insult, threaten, praise, comfort, flatter, promise / feed, hug, walk on four | the sub menus below |
| DOMDoStatusMenu 1573 + 1626, ShowDOMTaskMenu 1699 | traits, feelings, mood, status, respectful, silent, fight, task | Diary, DOM_Keys (Interactions, ActorBehaviours) |
| DOMDoTrainingMenu 1830, DOMDoNPCTrainingMenu 1876 + 1902 | clothes, rape, sex, orgasm, attention, kiss, inspect, masturbate | sub menus, Sex, ActorBehaviours |
| DOMAll{Status,Order,Abuse,Training,Attention,Upkeeping}Menu 1987-2293 + Show 2019-2410 | group wheels | group orders |
| ShowDOMPunishmentMenu 2562 / PraiseMenu 2699 / *TypeMenu 2444-2527, selectPunishmentReason / selectPraiseReason, Clear/AlreadyIn* 2539-2697 | reasons from the mind, types from JSON | Mind (MindState.h), Interactions::JsonTypes |
| DOMDoPunishingMenu 3877, DOMDoPraisingMenu 3915 | reason + type wheels | DOM_Interactor.Interact_Punish / Interact_Praise |
| GetThreatenReasonByIndex 2777, ShowDOMDoThreatenMenu 2798, DOMDoThreatenMenu 5594, DOMAllThreatenMenu 5609 | threats | Interactions::Threaten / slot StartThreatening / group "Threaten" |
| DOMDoPromiseMenu 5617, DOMAllPromiseMenu 5644, ShowDOMDoPromiseMenu 5661 | promises | Interactions::Promise / slot / group |
| DOMDoComfortMenu 5699 + 5726, DOMDoFlatterMenu 5820 + 5849, DOMDoInsultMenu 5881 + 5918 | chats | Interactions (captive), slot (slaver), DOM_Keys.DOMDoFlatter / DOMDoInsult (stranger) |
| ShowDOMPoseMenu 2856, ShowDOMSexyPoseMenu 2895, DOMAllPoseMenu 5494, DOMAllSexyPoseMenu 5541 | poses | group order Do<pose> / DoPose |
| DOMDoInspectMenu 5804 + 2934 | grab front/back/floor, display | DOM_Interactor.Interact_Grab, DOMDoDisplay |
| ShowDOMMasturbateMenu 2966 | stand / kneel / lay | DOM_Keys.DOMDoMasturbate |
| DOMDoClothesMenu 6180 + 2996, DOMAllClothesMenu 6212 + 3079, DOMDoRipOff/Undress/UndressAll/Strip/StripAll/BeNaked/WearAll/HoldWeapons/WearArmor 6666-6832 | clothes | Clothes (captive), slot (slaver), DOM_PAH, DOMDoNPCUnDress |
| ShowDOMSexMenu 3119, DOMDoRapeMenu 5331, DOMDoSexMenu 5401, DOMDoKinkyMenu 5262 / KinkyJobs 5303 + 5111-5205, FillKnownKinkTags 5207 | scenes | DOM_Interactor.Interact_PunishWithTag / Interact_Sex, slot StartSexOnActor* / StartPunishmentOn, DOM_Sexlab.DefaultSexlabExtraTags |
| DOMDoNPCMenu 3984 + 3171 | info, inventory, praise, comfort/flatter, dismiss / ransom, abduction, recruit | Diary, DOM_Keys, DOMRansomManage, DOMDoDismiss, DOMDoRecruit |
| DOMDoNPCSlaveMenu 4046 + 3257, ShowDOMNPCSlaveSelectMenu1-3 9616-9911 | an NPC with the player's slaves | DOM_Generator.IsWillingToHaveSexWith, Interact_Sex, slot StartSexWith3ANP / 3AAN / 4AANP / 4AAAN, DOMDoNPCDressUp / UnDress |
| ShowDOMSlaveSelectMenu/2/3 9174-9614, ShowDOMActorSelectMenu 9272, IsAlreadySelected 9162, selectArray | pick slaves (and slavers) near the target | registry captives, slaver slots, SlaveSelectTarget |
| DOMDoKissMenu 6235 + 3332, DOMDoVampireKiss 5107 | kisses | DOM_Keys.DOMDoKiss, DOM_Interactor.Interact_VampireKiss |
| DOMDoUpkeeping 6055 + 6002, ShowDOMBathingMenu 5954, DOMDoDrinkThis 6160 + 6100, DOMDoDrink 4526, DOMDoNPCBathClient/Actor 4265-4271 | upkeep | DOMDoNPCShower, Interact_BathActor/Client, Interact_LookAtMe/TurnAround/ComeHere, DOMDoFollowTarget, Interact_Drink, slot Interact_Mark/Brand |
| DOMDoTieUpMenu 3649 + 3371, DOMDoRestrainMenu 3673 + 3410, DOMTieUp/Chains/Post/Cage/Cross/Pillory/Wheel + Show*ChoiceMenu 7791-8096, GetDOMTieupChoiceMenu(NPC) 7673-7749, GetDOMCageNeedsCuffs 8131 | restraints | Captivity DOM<kind>ByIndex, Animations.json |
| DOMDoPlugsMenu 3796 + 3564, DOMDoBlindfoldMenu 3813 + 3524, DOMDoCuffsMenu 3830 + 3449 | devices | Devices, DOMDoWearCuffs / DOMDoUncuff |
| DOMAllTieUpMenu 8502, DOMAllRestrainMenu 8617, DOMAllGagAndBlindfoldMenu 8730 + 8306-8500 | group restraints | group orders TieUp*/Chain*/Post*/Cage*/Cross*/Pillory*/Wheel*, Add/Remove Gag/Plug/Blindfold/Cuffs |
| DOMDoFollowMenu/2 7406-7493, DOMDoStandMenu 7495, DOMDoWaitMenu/2 7530-7617 + 6989-7323 | distances, cuffs, walk on four, leash | slot SetFollowMode / SetWaitMode, faction for others |
| DOMDoLeashMenu 4831 + 6913 / 6957, DOMDoAttachLeash 4859, DOMDoLeash 4983, DOMDoUnleash 5006, DOMDoLeashMe 4953, DOMDoUnLeashMe 4930 | Leash Framework | LeashFramework (soft), DOM_ZAZ.GetLeashCollarByType, DOM_EquipUtil |
| ShowJailMenu 7325, ShowDOMTravelMenu 7370 | jail / travel modes | group GoToJail, slot SetTravelMode + EnterGotoCamp |
| DOMDoTrainerManagementMenu 8942 + 9000, DOMDoTrainerAbuseMenu 8969 + 9060, ShowDOMTraineeSelectMenu 9110, ShowDOMSlaveNotTraineeSelectMenu 9913, DOMDoAdd/UnloadTraineeMenu 10120-10154, DOMDo{Masturbate,Tieup,Rape,Orgy}Trainees 10178-10264 | trainers | DOM_Keys trainer orders (ActorBehaviours), slot SetTrainer / SeparateFromTrainer / SecureTrainees / ... |
| DOMAllOrder{Slaves,DefaultSlaves,Slavers,SlavesAndSlavers,Bags,DefaultBags} 8747-8938, DOMRegisterForOrder 8882 | group order bus | slot DOM_Actor.RegisterForOrder (ActorExtras Order), DOM_SendEvt.SendDOMOrder |
| DOMDoFavor 6547, DOMDoAction 6570 / Actor 6589 / Group 6610, DOMDoTestPose 6622, SpecialReset 6637, DOMDOMoveBone / DOMDOMorph 6419-6441 | misc orders | slot DoFavor / DoOrder / DoTest / MoveBone, DOM_PAH.DoFavor |
| DOMDoNPCTraits(Verbose) / Feelings(Verbose) 6341-6399 | info boxes | Diary::ShowTraits / ShowFeelings |
| DOMRansomManage 6257, DOMDoDismiss 6270, DOMDoRecruit 6282 | family ransom, slavers | DOM_Core.SlaveFamilyRansom / ReleaseSlaver, DOM_SlaverManager.AddActor / Recruit, Captivity::Release |
| DOMSetFollowerSandbox 10925 | follower relax | WaitingForPlayer, AFT factions |
| DOMDoPutInBag 11067, DOMDoPutInBagActor 11077, DOMDoPutInBagInPlace 11124, DOMPickUpBag 11174, DOMDoTakeOutOfBag 11179, DOMDoSackMenu 4032 + 3302 | the burlap sack | native placement and moves; DOM_BurlapSack Set/GetVictim, Set/GetBehaviour; DOM_PAH bag functions |
| DOMDoClearActorSpells 11299, DOMDoClearActorBaseSpells 11328 | spells off | native |
| isRescuedByWitness 10268, TryActorSendAssaultAlarm 10363, TryFactionSendAssaultAlarm 10374, isOverwhelmed 10385, isUnaware 10427 | alarms and capture rolls | DOMFW::Prey::Witness, Personality::Ensure |
| Anim_Aggressor* 10453-10506, AnimKnockout 10508, Anim_VictimTieUp 10909, DOMActorCaptureFront 10539, SendCaptureAnimationEvent 10948, Send/On Tieup/Untie AnimationEvent 10983-11063, UnequipFeetAndHands 10860, AddAndEquipItem 10893 | animations | native, DOM_SlaveManager.Capture, DOM_Dialogue.ChooseAttackAnswer, player slot SendOrderAnimateAbduction* |
| HudNotification / LogInfo / LogTrace / LogAnim 11358-11379 | messages | native |

## DOM_PlayerAlias (P <line>) - src\CorePlayer.cpp / .h (namespace CoD::CorePlayer)

| Function (P line) | Callers in 8.5.6f | Routed to |
|---|---|---|
| OnInit 90, OnPlayerLoadGame 41, Initialize 82, InitializePlayer 621, PreInitializePlayer 540, ResetInitializePlayer 535 | engine / DOM_Core.OnPlayerLoadInit | Quiet: main.cpp OnGame is the start-up; the player's mind is made on first use (MindLife.cpp PlayerMind), the ledger by Diary.cpp |
| RetrieveSkills 823 | DOM_Core.ReCheck, InitializePlayer (CoreLib forwards it) | no-op: the legacy DOM_Core.__skill_* are 0 on a new game |
| InitializeEvts 139, PlayerIsEnslaved 392, SetPlayerNewOwner 457, PlayerIsTied / UnTied / Stripped / Freed 495-517, CheckMood 610 | the Simple Slavery / Submissive Lola events (already Quiet), DOM_API | Quiet: the player as a slave is not part of this mod |
| OnLocationChange 661 | engine | SetPlayerLocationType + CoreFamily::DoLocationChange (C 10858) |
| OnSpellCast 58 | engine | DoM's info / mood / diary / menu spell aimed at nothing -> cast on the player (one self-cast per spell and second) |
| OnVampireFeed 1143 | engine | predator skill +2, Mind::TrainForVampireFed (captive) or CoreLib::NpcTrainingRandom(5) (anyone else), HUD line |
| UpdatePlayerIdentity 94 | DOM_Core.OnMenuClose (race menu), CoreLib | base name back on the player (not "Prisoner"), the player mind's name |
| GetDiaryBook 129 | DOM_Core.DOMOpenPlayerDiary (Diary.cpp has its own path) | the DiaryLedgerPlayer book's DOM_DiaryBook object |
| GetPlayerTitle(IfRespectful) 671/694, Possessive / Objective / Pronoun / BeVerb / HaveVerb / Sex 698-718, SetPlayerStrings 725, SetPlayerGenderByString 678, SetPlayerTitleByString 683 | DOM_Mind / DOM_Diary texts, DOM_MCM | CorePlayer's own words (sex override from the gender string, DOMActorGender rank, title with DoM's trailing space) |
| GetPlayerLocationType / SetPlayerLocationType 687 / 739 | DOM_Mind, DOM_Diary | location keywords (isInDungeon / isInCity of DOM_Core) |
| RemoveTears / RemoveBlush / RemoveDrool 589-603 | PlayerIsFreed | DOM_Actor.TryRemoveTears(10) / TryRemoveBlush / TryRemoveDrool on the player's alias (queued) |
| HasBroken 899, HasRecruited 910, HasWhored 921, HasCaptured 933, HasSold(AtAuction) 945/959, HasBought(AtAuction) 973/987, HasRansomed 1001 | DOM_Core.PlayerHas* (CoreLib forwards), CoreFamily (ransom), DOM_Mind, PAH | player skill (Mind::player_TrainSkill), the player mind's counter, the slave's kink, TrainSlavers / TrainSlaves |
| HasFlingWith 1013, HasSexWith 1037, HasChatWith 1064 | DOM_Mind / DOM_Sexlab | DOM_Actor.IncrementFling / IncrementRape / IncrementChat on the slots of the captives nearby (in love for fling / chat) |
| TrainSlavers 1088, TrainSlaves 1116 | the Has* above | DOM_Actor.TrainForSlaver(slave, amount, 0, type) on the attentive slaves / slavers within 2000 units (all for public_humiliation / to be sacrificed) |
| HudNotification / LogInfo / LogTrace 1177-1191 | all of the above | HUD line / log (LogTrace only with VerboseMode) |
| Get*Modifier / GetSkill* / TrainSkill* 842-897 | everyone | already Interactions.cpp's (the player's mind) |

