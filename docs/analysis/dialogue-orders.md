# Diary of Mine 8.5.6f - dialogue orders: which core functions the dialogue calls

Read-only analysis for the DiaryOfMineNG native port. Machine-readable companion: `inventory/dialogue-orders.json` (per script: records, texts, resolved calls; `targets` map).
Sources: `mods/PAH Diary Of Mine/Scripts/Source/*.psc`, `inventory/esm-vmad.json`, `inventory/esm-dialogue.json`, `inventory/psc-properties.json`. Line numbers refer to the 8.5.6f `.psc` files.

## 1. Summary numbers

| Item | Count |
|---|---|
| Scripts analysed (dialogue + perk + magic effect + quest fragment) | 451 |
| - kind `dialogue-fragment` | 417 |
| - kind `magic-effect` | 29 |
| - kind `perk-fragment` | 4 |
| - kind `quest-fragment` | 1 |
| INFO records carrying any script (all plugins in the dump) | 1055 |
| INFO records carrying one of the analysed scripts | 1041 |
| Dialogue fragment scripts not attached to any record | 17 |
| Scripts with no core call and no core property write | 17 |
| Distinct core targets reached (functions + property writes) | 228 (223 + 5) |
| Scripts whose body is more than a single call | 79 |
| Call expressions the resolver could not type | 11 |

Targets per core script: `DOM_Actor` 81, `DOM_Core` 61, `DOM_Keys` 47, `DOM_Generator` 11, `DOM_Mind` 9, `DOM_PAH` 6, `DOM_SlaverManager` 4, `DOM_Interactor` 4, `DOM_SlaveManager` 2, `DOM_Util` 1, `DOM_Equip` 1, `DOMLeashPointScript` 1.


## 2. Top 100 core targets called from dialogue

Ranked by number of INFO records, then number of scripts. `#S` = scripts calling it (all kinds), `#I` = INFO records behind them. A trailing `=` marks a property write (setter with side effects).

| # | Target | #S | #I | Where | Meaning | Example player line |
|---|---|---|---|---|---|---|
| 1 | `DOM_Core.GetActor` | 209 | 253 | DOM_Core:2825-2908 | (not read in detail) calls DOM_SlaveManager.GetActor, DOM_SlaverManager.GetActor | You have been a bad slave. |
| 2 | `DOM_Core.DOMInfoNPCFeelings2` | 2 | 84 | DOM_Core:4066-4068 | (not read in detail) calls DOM_Core.DOMInfoTrainingMod | How are you feeling? |
| 3 | `DOM_Core.DOMInfoNPCFeelings3` | 2 | 84 | DOM_Core:4070-4073 | (not read in detail) calls DOM_Core.GetMaxRelationShip, DOM_Core.DOMInfoTrainingMod | Let's discuss how you feel about me. |
| 4 | `DOM_Core.DOMInfoNPCTraits2` | 2 | 52 | DOM_Core:4038-4043 | (not read in detail) calls DOM_Core.DOMInfoTraitsMod | Tell me more about yourself. |
| 5 | `DOM_Core.DOMInfoNPCTraits3` | 2 | 52 | DOM_Core:4045-4051 | (not read in detail) calls DOM_Core.GetMaxRelationShip, DOM_Core.DOMInfoTraitsMod | I'm curious to know more about you! |
| 6 | `DOM_Core.DOMInfoNPCMods2` | 2 | 51 | DOM_Core:4093-4104 | (not read in detail) calls DOM_Core.GetMaxRelationShip, DOM_Core.DOMInfoTrainingMod, DOM_Core.DOMInfoTraitsMod | You're quite easy on the eyes. |
| 7 | `DOM_Core.DOMInfoNPCMods1` | 2 | 50 | DOM_Core:4080-4091 | (not read in detail) calls DOM_Core.GetMaxRelationShip, DOM_Core.DOMInfoTrainingMod, DOM_Core.DOMInfoTraitsMod | I really enjoy talking with you. |
| 8 | `DOM_Core.DOMInfoNPCTraits1` | 2 | 50 | DOM_Core:4033-4036 | (not read in detail) calls DOM_Core.DOMInfoTraitsMod, DOM_Core.SetMinRelationShip | What kind of person are you? |
| 9 | `DOM_Core.DOMInfoNPCFeelings1` | 1 | 47 | DOM_Core:4061-4064 | (not read in detail) calls DOM_Core.DOMInfoTrainingMod, DOM_Core.SetMinRelationShip | How is your day going? |
| 10 | `DOM_Actor.StartPunishing` | 31 | 31 | DOM_Actor:12953-12956 | (not read in detail) calls DOM_Actor.Interact_Punish | You have been a bad slave. |
| 11 | `DOM_Actor.StartPraising` | 30 | 30 | DOM_Actor:12855-12858 | (not read in detail) calls DOM_Actor.Interact_Praise | You have been a good slave. |
| 12 | `DOM_Core.SlaveFamilyCheck` | 1 | 28 | DOM_Core:3205-3233 | (not read in detail) calls DOM_Generator.GetNPCTraits, DOM_SlaveManager.SlaveFamilyCheck | Let's have a serious chat. [Info] |
| 13 | `DOM_Keys.DOMDoEntertain` | 17 | 23 | DOM_Keys:4660-4735 | (not read in detail) calls DOM_Core.GetActor, DOM_Actor.DoEntertain, DOM_Interactor.UnTieActor, DOM_Interactor.SetFollowerWait | Shake your ass! |
| 14 | `DOM_Keys.DOMChainsByIndex` | 20 | 20 | DOM_Keys:8106-8129 | (not read in detail) calls DOM_Animator.GetChainAnimationByIndex, DOM_Core.GetActor, DOM_Actor.EnterChained, DOM_Interactor.TieupActor | Arms up high and spread your legs! |
| 15 | `DOM_Actor.InformIsASlave` | 1 | 16 | DOM_Actor:1480-1482 | (not read in detail) calls DOM_Mind.SendDifficultyMessage | You're a slave now! I own you, do you understand? |
| 16 | `DOM_Actor.StartThreatening` | 12 | 12 | DOM_Actor:12838-12850 | (not read in detail) calls DOM_Mind.StartThreatening, DOM_Actor.ChooseAnswerSorry, DOM_Actor.ChooseAnswerBad, DOM_Mind.CheckAndRegisterKink | Don't ever try to run away, or else... |
| 17 | `DOM_Keys.DOMPostByIndex` | 11 | 11 | DOM_Keys:8148-8171 | (not read in detail) calls DOM_Animator.GetPostAnimationByIndex, DOM_Core.GetActor, DOM_Actor.EnterRestrained, DOM_Interactor.TieupActor | Arms in the back and lift your ass up! |
| 18 | `DOM_Actor.PrepareForSacrifice` | 1 | 11 | DOM_Actor:3860-3874 | (not read in detail) calls DOM_Mind.GetBaseHealth, DOM_Mind.DamageHealth, DOM_Mind.TrainFear, DOM_Mind.TrainSubmission | The time of your sacrifice has come! |
| 19 | `DOM_Keys.DOMDoNPCPlayerHug` | 1 | 11 | DOM_Keys:4327-4338 | (not read in detail) calls DOM_Core.SendNotification, DOM_Util.CalmActorFast, DOM_Interactor.TrainNb | You deserve a hug. |
| 20 | `DOM_Keys.DOMDoSex` | 6 | 10 | DOM_Keys:4340-4380 | (not read in detail) calls DOM_Core.GetActor, DOM_Actor.StartSexWith, DOM_Interactor.AnswerWhatToSex, DOM_Sexlab.StartSexlabWithArrays | I will now honour your tightest hole! |
| 21 | `DOM_Keys.DOMDoSexOstim` | 6 | 10 | DOM_Keys:4382-4430 | (not read in detail) calls DOM_Core.GetActor, DOM_Actor.StartSexWithOstim, DOM_Interactor.AnswerWhatToSex, DOM_Sexlab.StartSexlabWithArrays | I will teach you how to suck until you choke! |
| 22 | `DOM_Keys.DOMDoBeRespectful` | 1 | 10 | DOM_Keys:4801-4829 | (not read in detail) calls DOM_Core.isFleeing, DOM_Core.GetActor, DOM_Actor.SetShouldBeRespectful, DOM_Actor.getName | I want you to call me Master. |
| 23 | `DOM_Core.MoveActorToDOMx` | 1 | 9 | DOM_Core:9851-9884 | (not read in detail) calls DOM_SlaveManager.ReleaseActor, DOM_SlaveManager.AddActor | Come back with the other slaves. [to DOM] |
| 24 | `DOM_Core.NPCFamilyAccept` | 1 | 9 | DOM_Core:8275-8293 | (not read in detail) calls DOM_Core.NPCStopForceGreet, DOM_Mind.IsDevoted, DOM_Core.DOMInfoNPCTrainingAdjust, DOM_Core.TrainSkillDepraver | Feel whatever you want. I hold the power now, and I decide how this plays out. |
| 25 | `DOM_Actor.StartComfortingWith` | 7 | 7 | DOM_Actor:12804-12820 | (not read in detail) calls DOM_Mind.StartComfortingWith, DOM_Actor.ChooseAnswerBad, DOM_Actor.ChooseAnswerSorry, DOM_Actor.ChooseAnswerThanks | I was maybe a bit too harsh, just promise you won't do it again. |
| 26 | `DOM_Keys.DOMTiedUpByIndex` | 7 | 7 | DOM_Keys:7759-7789 | (not read in detail) calls DOM_Core.GetActor, DOM_Keys.GetDOMTieupChoiceMenuNPC, DOM_Keys.GetDOMTieupChoiceMenu, DOM_Actor.getName | On the floor, hog tied! let's see if you escape! |
| 27 | `DOM_Keys.DOMDoInsult` | 6 | 7 | DOM_Keys:4202-4259 | (not read in detail) calls DOM_Core.GetActor, DOM_Actor.StartInsultingWith, DOM_Generator.GetFacetValueByName, DOM_Interactor.TrainFactionWithFacetByName | You're just a brainless fuck hole to me! |
| 28 | `DOM_Actor.StartPromising` | 6 | 6 | DOM_Actor:12822-12836 | (not read in detail) calls DOM_Mind.StartPromising, DOM_Actor.ChooseAnswerNewPromise | ...and you will be free by tomorrow. |
| 29 | `DOM_Keys.DOMCrossByIndex` | 6 | 6 | DOM_Keys:3697-3720 | (not read in detail) calls DOM_Animator.GetCrossAnimationByIndex, DOM_Core.GetActor, DOM_Actor.EnterRestrained, DOM_Interactor.TieupActor | You'll be tied and spread to the X-cross! |
| 30 | `DOM_Keys.DOMDoDrink` | 6 | 6 | DOM_Keys:4526-4528 | (not read in detail) calls DOM_Interactor.Interact_Drink | You need to loosen up, have a drink! |
| 31 | `DOM_Keys.DOMDoWearCuffs` | 6 | 6 | DOM_Keys:7619-7637 | (not read in detail) calls DOM_Core.isFleeing, DOM_Core.GetActor, DOM_Actor.HasCuffs, DOM_Actor.EnterCuffed | Let's try this armbinder. |
| 32 | `DOM_Core.NPCFamilyFree` | 1 | 6 | DOM_Core:8580-8599 | (not read in detail) calls DOM_Core.NPCStopForceGreet, DOM_Core.DOMInfoNPCTrainingAdjust, DOM_Core.TrainSkillPersuader, DOM_Actor.ReleaseOrDelete | I'll set her free, and we'll put all of this behind us. |
| 33 | `DOM_Core.NPCFamilyRansomPay` | 1 | 6 | DOM_Core:8538-8578 | (not read in detail) calls DOM_Generator.getActorPrice, DOM_PlayerAlias.GetPersuaderModifier, DOM_Generator.GetNPCWealth, DOM_Core.NPCStopForceGreet | Handle the gold to me and I will release her. |
| 34 | `DOM_Core.SlaveFamilyRansom` | 1 | 6 | DOM_Core:3235-3258 | (not read in detail) calls DOM_SlaveManager.SlaveFamilyRansom | How much do you value your <Relationship.rSlave=rFamily> <Alias=rSlave>? |
| 35 | `DOM_Actor.Dialogue_StartSexWith` | 5 | 5 | DOM_Actor:13014-13026 | (not read in detail) calls DOM_Mind.WillObey, DOM_Actor.ChooseAnswerNo, DOM_Actor.GetCurrentTrainer, DOM_Actor.ChooseAnswerYes | It's your turn to rape another slave! |
| 36 | `DOM_Keys.DOMDoKiss` | 5 | 5 | DOM_Keys:5103-5105 | (not read in detail) calls DOM_Interactor.Interact_Kiss | I want to swallow your tongue. |
| 37 | `DOM_SlaverManager.GetActor` | 5 | 5 | DOM_SlaverManager:87-119 | (not read in detail) | Fight for me and protect the merchandise. |
| 38 | `DOM_Keys.DOMDoFlatter` | 4 | 5 | DOM_Keys:4152-4200 | (not read in detail) calls DOM_Core.GetActor, DOM_Actor.StartFlatteringWith, DOM_Generator.GetFacetValueByName, DOM_Interactor.TrainFactionWithFacetByName | It's insane how much I want to fuck you! |
| 39 | `DOM_Keys.DOMDoGrab` | 3 | 5 | DOM_Keys:5099-5101 | (not read in detail) calls DOM_Interactor.Interact_Grab | A bit of choking to start with should teach you a lesson! |
| 40 | `DOM_Actor.Dialogue_StartSexJoin` | 4 | 4 | DOM_Actor:13028-13108 | (not read in detail) calls DOM_Core.GetActor1ToJoinSexlab, DOM_Actor.getName, DOM_Core.GetActor2ToJoinSexlab, DOM_Core.GetActor3ToJoinSexlab | Report to your sex trainer! |
| 41 | `DOM_Actor.EnterGotoCamp` | 4 | 4 | DOM_Actor:7096-7114 | (not read in detail) calls DOM_Actor.GatherTrainees, DOM_Actor.CuffTrainees, DOM_Actor.SetCamp | Wait there for more orders. |
| 42 | `DOM_Core.ResetDOMActor1ToJoinSexlab` | 4 | 4 | DOM_Core:10357-10369 | (not read in detail) calls DOM_Util.RemoveFromFaction | I couldn't find a suitable partner, forget it. |
| 43 | `DOM_Keys.DOMCageByIndex` | 4 | 4 | DOM_Keys:8181-8204 | (not read in detail) calls DOM_Animator.GetCagedAnimationByIndex, DOM_Core.GetActor, DOM_Actor.EnterRestrained, DOM_Interactor.TieupActor | Caged and tied on your knees! |
| 44 | `DOM_Keys.DOMDoMasturbate` | 4 | 4 | DOM_Keys:4738-4799 | (not read in detail) calls DOM_Core.GetActor, DOM_Actor.DoMasturbate, DOM_Interactor.UnTieActor, DOM_Interactor.SetFollowerWait | On your knees and touch yourself! |
| 45 | `DOM_Keys.DOMPilloryByIndex` | 4 | 4 | DOM_Keys:3730-3753 | (not read in detail) calls DOM_Animator.GetPilloryAnimationByIndex, DOM_Core.GetActor, DOM_Actor.EnterRestrained, DOM_Interactor.TieupActor | Get on the wooden horse! |
| 46 | `DOM_Keys.DOMWheelByIndex` | 4 | 4 | DOM_Keys:3763-3786 | (not read in detail) calls DOM_Animator.GetWheelAnimationByIndex, DOM_Core.GetActor, DOM_Actor.EnterRestrained, DOM_Interactor.TieupActor | The wheel is for you! |
| 47 | `DOM_Keys.DOMDoPutInBagActor` | 3 | 4 | DOM_Keys:11077-11122 | (not read in detail) calls DOM_Core.GetActor, DOM_Actor.IsInTraining, DOM_Core.isASlave, DOM_Keys.isRescuedByWitness | Get in that bag! |
| 48 | `DOM_Core.NPCStartFollowMe` | 1 | 4 | DOM_Core:6334-6343 | (not read in detail) | Follow me, I need to show you something. |
| 49 | `DOM_Core.NPCStartWaitSandbox` | 1 | 4 | DOM_Core:6356-6365 | (not read in detail) | Wait here, I'll be back soon. |
| 50 | `DOM_Core.NPCStopFollowAndWait` | 1 | 4 | DOM_Core:6367-6373 | (not read in detail) calls DOM_Util.RemoveFromFaction | You can go back to your duties now. |
| 51 | `DOM_Keys.DOMDoChoke` | 1 | 4 | DOM_Keys:5095-5097 | (not read in detail) calls DOM_Interactor.Interact_Punish | I thought I told you to call me mistress! |
| 52 | `DOM_Core.DoActorToJoinSexlab` | 6 | 3 | DOM_Core:10397-10454 | (not read in detail) calls DOM_Core.GetActor1ToJoinSexlab, DOM_Generator.IsWillingToHaveSexWith, DOM_Actor.StartSexWith3ANP, DOM_Actor.StartSexWithNPC | Would like to defile one of my slaves? |
| 53 | `DOM_SlaveManager.Capture` | 5 | 3 | DOM_SlaveManager:305-396 | (not read in detail) calls DOM_PAH.isPAHPlayerSlave, DOM_SlaveManager.LockActor, DOM_SlaveManager.MakeActorPlayerFriend, DOM_SlaveManager.AnimActor | Maybe, but first I promised your aunt to teach you a lesson. [Enslave] |
| 54 | `DOM_Actor.Anim_OStim` | 3 | 3 | DOM_Actor:7993-8000 | (not read in detail) calls DOM_Core.GetActor, DOM_Actor.Anim_OStimWithNPC, DOM_Actor.Anim_OStimWithActor | I'll ram your ass until you cry! |
| 55 | `DOM_Actor.EnterFollow` | 3 | 3 | DOM_Actor:6983-6989 | (not read in detail) calls DOM_Actor.EnterFollowTarget, DOM_Actor.EnterFollowPlayerOrTrainer | Your services are no longer required. |
| 56 | `DOM_Actor.StartPunishingWithTag` | 3 | 3 | DOM_Actor:12944-12951 | (not read in detail) calls DOM_Actor.Anim_Sexlab, DOM_Actor.Interact_Punish | I'll ram your ass until you cry! |
| 57 | `DOM_Core.NPCFamilyAbduct` | 2 | 3 | DOM_Core:8618-8635 | (not read in detail) calls DOM_Core.NPCStopForceGreet, DOM_Core.TrainSkillDeceiver, DOM_Core.DOMInfoNPCTrainingAdjust, DOM_Keys.DOMActorAbduction | You're wrong. |
| 58 | `DOM_Keys.DOMDoOpenInventory` | 2 | 3 | DOM_Keys:6443-6467 | (not read in detail) calls DOM_Keys.isADOMActor, DOM_Core.GetActor, DOM_Actor.OpenInventory, DOM_PAH.isPAHPlayerSlave | Shut up and put this on, quick! |
| 59 | `DOM_Mind.TrainRespect` | 2 | 3 | DOM_Mind:13952-13964 | (not read in detail) calls DOM_Mind.DisplayTrainingMessage, DOM_Mind.IsInLove, DOM_PlayerAlias.GetDeceiverModifier, DOM_Mind.IncreaseArousal | Maybe, but first I promised your aunt to teach you a lesson. [Enslave] |
| 60 | `DOM_Actor.UnprepareForSacrifice` | 1 | 3 | DOM_Actor:3876-3881 | (not read in detail) calls DOM_Mind.RestoreHealth | Sorry, we have to postpone your sacrifice. |
| 61 | `DOM_Core.NPCFamilyKeep` | 1 | 3 | DOM_Core:8251-8273 | (not read in detail) calls DOM_Core.NPCStopForceGreet, DOM_Mind.IsDevoted, DOM_Core.TrainSkillPredator | You had one chance to walk away. Now you bleed. |
| 62 | `DOM_Keys.DOMDoNPCDressUp` | 1 | 3 | DOM_Keys:4273-4298 | (not read in detail) calls DOM_Equip.HasEquippedClothes, DOM_Equip.TransferOutfitIfUnique, DOM_Equip.EquipOutfit, DOM_Equip.EquipInventory | Put your clothes back on! |
| 63 | `DOM_Keys.DOMDoNPCUnDress` | 1 | 3 | DOM_Keys:4300-4325 | (not read in detail) calls DOM_Equip.HasEquippedClothes, DOM_Equip.TransferOutfitIfUnique, DOM_Equip.EquipOutfit, DOM_Equip.EquipInventory | Undress now! |
| 64 | `DOM_Util.SendMessage2` | 7 | 2 | DOM_Util:510-542 | (not read in detail) calls DOM_Util.SendMessage, DOM_Util.FindSplitPoint | Enjoying your new life? |
| 65 | `DOM_Mind.should_be_silent=` | 4 | 2 |  | (not read in detail) | You can talk freely now. |
| 66 | `DOM_Actor.EnterOnDutyWork` | 2 | 2 | DOM_Actor:18818-18824 | (not read in detail) calls DOM_Actor.SendNotificationAction | I can pay you <Global=VSVGLO_FH> gold. |
| 67 | `DOM_Actor.Interact_Punish` | 2 | 2 | DOM_Actor:17090-17183 | (not read in detail) calls DOM_Actor.Anim_Sexlab, DOM_Actor.StartScolding, DOM_Actor.StartPunishingByActor, DOM_Core.GetJSONPunishmentTypeIndexByName | Don't ever try that again, understood? |
| 68 | `DOM_Actor.ReleaseOrDelete` | 2 | 2 | DOM_Actor:1296-1354 | (not read in detail) calls DOM_Actor.ExitCuffed, DOM_Util.CalmActorFast, DOM_Mind.SetMoodReleased, DOM_Core.ReleaseAlias | Go now! Before i change my mind. |
| 69 | `DOM_Actor.SetShouldBeNaked` | 2 | 2 | DOM_Actor:17967-18030 | (not read in detail) calls DOM_Mind.WillObey, DOM_Mind.SetNextPunishmentReasonForceMessage, DOM_Mind.SetShouldBeNakedSoft, DOM_Actor.ChooseAnswerNo | You're not allowed to wear any clothes! |
| 70 | `DOM_Actor.SetTrainer` | 2 | 2 | DOM_Actor:11011-11019 | (not read in detail) calls DOM_Actor.SeparateFromTrainer, DOM_Actor.AddTrainer, DOM_Actor.AddTrainee | I'm looking to hire a steward for my plantation. Interested? |
| 71 | `DOM_Actor.UnsetShouldBeNaked` | 2 | 2 | DOM_Actor:18032-18046 | (not read in detail) calls DOM_Actor.CheckInventoryBag, DOM_Actor.SendOrderEquipInventory, DOM_Actor.ChooseAnswerThanks | Put your clothes back on! |
| 72 | `DOM_Core.GetFeeForRecruiting` | 2 | 2 | DOM_Core:1037-1053 | (not read in detail) | You've got the look of one who enjoys the raid as much as the spoils. |
| 73 | `DOM_Core.NPCStatsMessage` | 2 | 2 | DOM_Core:6022-6030 | (not read in detail) calls DOM_Core.isAnActorOrASlave, DOM_Core.DOMStatsMessage, DOM_Core.ActorStatsMessage | Enjoying your new life? |
| 74 | `DOM_Keys.DOMDoEquipPlug` | 2 | 2 | DOM_Keys:4595-4628 | (not read in detail) calls DOM_Core.GetActor, DOM_Actor.EnterPlugged, DOM_ZAZ.GetPlugVaginal, DOM_Interactor.TrainFactionWithFacetByName | This plug will go up your ass. |
| 75 | `DOM_Keys.DOMDoRemovePlug` | 2 | 2 | DOM_Keys:4630-4658 | (not read in detail) calls DOM_Core.GetActor, DOM_Actor.ExitPlugged, DOM_ZAZ.GetPlugVaginal, DOM_ZAZ.GetPlugAnal | Let's unplug your ass, I need the room. |
| 76 | `DOM_Keys.DOMDoWalkOnFour` | 2 | 2 | DOM_Keys:5018-5049 | (not read in detail) calls DOM_Core.isFleeing, DOM_Core.GetActor, DOM_Actor.SetShouldWalkOnFour, DOM_Actor.getName | From now on, you will walk like a dog. |
| 77 | `DOM_Keys.DOMDoWork` | 2 | 2 | DOM_Keys:8229-8260 | (not read in detail) calls DOM_Core.isFleeing, DOM_Core.GetActor, DOM_Actor.EnterWork, DOM_Keys.DOMDoWaitMenu | Find a wood chopping block and cut as much wood as you can. |
| 78 | `DOM_Mind.should_be_noorgasm=` | 2 | 2 |  | (not read in detail) | You may only come if I allow you! |
| 79 | `DOM_Mind.should_fight_for_player=` | 2 | 2 |  | (not read in detail) | Fight for me and protect the merchandise. |
| 80 | `DOM_Actor.DemoteFromSlaveMaster` | 1 | 2 | DOM_Actor:22177-22203 | (not read in detail) calls DOM_Actor.ChooseAnswerYes, DOM_Actor.GetCurrentTrainer, DOM_Actor.UnloadAllTrainees, DOM_Actor.EnterFollowPlayer | You don't need to train others anymore. |
| 81 | `DOM_Actor.SetOldOutfit` | 1 | 2 | DOM_Actor:14596-14617 | (not read in detail) calls DOM_Equip.OutfitIsToBeCleared | Forget about your outfit but keep your stuff. |
| 82 | `DOM_Actor.SetShouldBeRespectful` | 1 | 2 | DOM_Actor:17916-17929 | (not read in detail) calls DOM_Mind.WillObey, DOM_Actor.ChooseAnswerNo, DOM_Actor.SendNotificationOrderMaster, DOM_Actor.GetOwnerObjective | You call me Master when you address me! Understood? |
| 83 | `DOM_Actor.StripMaybeDropArmor` | 1 | 2 | DOM_Actor:14811-14818 | (not read in detail) calls DOM_Actor.StripAndDropArmor, DOM_Actor.StripMoreArmor | Protective armors are not for you! |
| 84 | `DOM_Actor.StripMaybeDropWeapons` | 1 | 2 | DOM_Actor:14802-14809 | (not read in detail) calls DOM_Actor.StripAndDropWeapons, DOM_Actor.StripMoreWeapons | You won't need any weapon for now! |
| 85 | `DOM_Actor.StripMaybeDropWeaponsAndArmor` | 1 | 2 | DOM_Actor:14820-14828 | (not read in detail) calls DOM_Actor.StripAndDropWeaponsAndArmor, DOM_Actor.StripMoreWeaponsAndArmor | No weapons, no armor for you! |
| 86 | `DOM_Actor.TryRunAway` | 1 | 2 | DOM_Actor:9501-9539 | (not read in detail) calls DOM_Actor.TryCallForHelp, DOM_Util.IsTogetherWithFast, DOM_Actor.SendNotification, DOM_Actor.getTitle | You have earned your freedom as a slave Master. |
| 87 | `DOM_Actor.UnsetShouldBeRespectful` | 1 | 2 | DOM_Actor:17931-17939 | (not read in detail) calls DOM_Mind.IsObedient, DOM_Actor.ChooseAnswerThanks, DOM_Actor.ChooseAnswerWhat, DOM_Actor.SendNotificationOrderMaster | You don't have to call me Master anymore. |
| 88 | `DOM_Core.GetSlave` | 1 | 2 | DOM_Core:2950-3007 | (not read in detail) calls DOM_SlaveManager.GetActor | You have earned your freedom as a slave Master. |
| 89 | `DOM_Core.NPCFamilyRansomOffer` | 1 | 2 | DOM_Core:8512-8536 | (not read in detail) calls DOM_Generator.getActorPrice, DOM_PlayerAlias.GetPersuaderModifier, DOM_Generator.GetNPCWealth, DOM_Actor.getName | How much do you value your <Relationship.fSlave=fFamily> <Alias=fSlave>? |
| 90 | `DOM_Core.NPCStartAbduction` | 1 | 2 | DOM_Core:6375-6380 | (not read in detail) calls DOM_Core.NPCStopFollowAndWait, DOM_Core.TrainSkillDeceiver, DOM_Keys.DOMActorAbduction | Surprise! You're mine! |
| 91 | `DOM_Equip.CheckAndTransferOutfit` | 1 | 2 | DOM_Equip:2765-2795 | (not read in detail) calls DOM_Equip.SaveCurrentEquipment, DOM_Equip.RestoreCurrentEquipment | Forget about your outfit but keep your stuff. |
| 92 | `DOM_Keys.DOMActorEnslave` | 1 | 2 | DOM_Keys:10798-10858 | (not read in detail) calls DOM_Keys.TieupActorAbduction, DOM_Interactor.SendAnimation, DOM_SlaveManager.Capture, DOM_Mind.TrainSubmission | I want you to be my slave! |
| 93 | `DOM_Keys.DOMDoEquipBlindfold` | 1 | 2 | DOM_Keys:4545-4570 | (not read in detail) calls DOM_Core.GetActor, DOM_Actor.EnterBlindfolded, DOM_ZAZ.GetBlindfold0, DOM_EquipUtil.EquipItemTight | With a blindfold you won't try to escape. |
| 94 | `DOM_Keys.DOMDoNPCShower` | 1 | 2 | DOM_Keys:4261-4263 | (not read in detail) calls DOM_Interactor.Interact_Bathing | You look like you could use a little refresh. |
| 95 | `DOM_Keys.DOMDoOpenInventoryBag` | 1 | 2 | DOM_Keys:6469-6483 | (not read in detail) calls DOM_Keys.isADOMActor, DOM_Core.GetActor, DOM_Actor.OpenInventoryBag, DOM_Keys.DOMDoOpenInventory | Let me see what's in your bundle. |
| 96 | `DOM_PAH.GetResignationFromFaction` | 1 | 2 | DOM_PAH:870-875 | (not read in detail) calls DOM_PAH.GetTrainingFromFaction | You have earned your freedom as a slave Master. |
| 97 | `DOM_PAH.GetSubmissionFromFaction` | 1 | 2 | DOM_PAH:841-847 | (not read in detail) calls DOM_PAH.GetTrainingFromFaction | You have earned your freedom as a slave Master. |
| 98 | `DOM_SlaveManager.SetActiveFurniture` | 1 | 2 | DOM_SlaveManager:700-707 | (not read in detail) | Maybe, but first I promised your aunt to teach you a lesson. [Enslave] |
| 99 | `DOM_SlaverManager.AddActor` | 1 | 2 | DOM_SlaverManager:329-399 | (not read in detail) calls DOM_SlaverManager.GetActorAlias, DOM_SlaverManager.GetEmptyAliasIndex, DOM_PAH.isPAHPlayerSlave, DOM_PAH.ReleaseSlave | You have earned your freedom as a slave Master. |
| 100 | `DOM_Core.NPCDialogueFeelings` | 2 | 1 | DOM_Core:4580-4589 | (not read in detail) calls DOM_Core.NPCFeelingsVerboseMessage, DOM_Core.NPCFeelingsMessage, DOM_Util.SendMessage2 | How are you feeling, exactly? |

Remaining 128 targets (not in the top 100) are in the JSON `targets` map; they are: `DOM_Core.NPCMoodMessage`, `DOM_Generator.GetNPCTraits`, `DOM_SlaverManager.Recruit`, `DOM_Actor.ChooseAnswerGoodbye`, `DOM_Actor.ChooseAnswerHello`, `DOM_Actor.ChooseCommentCollide`, `DOM_Actor.ChooseCommentIdle`, `DOM_Actor.ChooseCommentSwingWeapon`, `DOM_Actor.CleanCrimeFaction`, `DOM_Actor.CleanFactions`, `DOM_Actor.EnterFollowPlayer`, `DOM_Actor.EnterFollowTrainer`, `DOM_Actor.EnterGuard`, `DOM_Actor.EnterOnDutyOverseer`, `DOM_Actor.EnterPunishing`, `DOM_Actor.EnterSexTraining`, `DOM_Actor.EnterWait`, `DOM_Actor.GatherTrainees`, `DOM_Actor.HoldNoWeapons`, `DOM_Actor.HoldWeapons`, `DOM_Actor.InformIsCaptured`, `DOM_Actor.InformIsCapturedAndFollow`, `DOM_Actor.InformIsCapturedAndTieUp`, `DOM_Actor.InformIsCapturedAndWait`, `DOM_Actor.Interact_Brand`, `DOM_Actor.Interact_Mark`, `DOM_Actor.Interact_Strip`, `DOM_Actor.Interact_unbrand`, `DOM_Actor.Interact_Undress`, `DOM_Actor.Interact_UndressNoAnim`, `DOM_Actor.Interact_Unmark`, `DOM_Actor.ListTraineeNames`, `DOM_Actor.LoadTrainee`, `DOM_Actor.PromoteToSlaveMaster`, `DOM_Actor.RestrainTraineesInFurniture`, `DOM_Actor.SecureTrainees`, `DOM_Actor.SeparateFromTrainer`, `DOM_Actor.SetCamp`, `DOM_Actor.SetTrainerFromDialogue`, `DOM_Actor.SetTravelMode`, `DOM_Actor.SitOnSlave`, `DOM_Actor.StartScolding`, `DOM_Actor.UnloadAllTrainees`, `DOM_Actor.WearArmor`, `DOM_Actor.WearNoArmor`, `DOM_Core.CommandDoCombat`, `DOM_Core.CommandNoLongerDoCombat`, `DOM_Core.DOMDialogueFeelings`, `DOM_Core.DOMDialogueTraits`, `DOM_Core.NPCDialogueTraits`, `DOM_Core.NPCFamilyForgetIt`, `DOM_Core.NPCFamilyOffer`, `DOM_Core.NPCFamilyPay`, `DOM_Core.NPCFamilyRecruit`, `DOM_Core.NPCFamilyRecruitOffer`, `DOM_Core.ReCloneActor`, `DOM_Core.ResetActorToJoin`, `DOM_Core.ResetDOMActor2ToJoinSexlab`, `DOM_Generator.getActorPrice`, `DOM_Interactor.DoEquipGag`, `DOM_Interactor.DoRemoveGag`, `DOM_Keys.DOMDoCleanTheMess`, `DOM_Keys.DOMDoDisplay`, `DOM_Keys.DOMDoFixMe`, `DOM_Keys.DOMDoFollowMe`, `DOM_Keys.DOMDoLeash`, `DOM_Keys.DOMDoRemoveBlindfold`, `DOM_Keys.DOMDoStandStill`, `DOM_Keys.DOMDoUnleash`, `DOM_Keys.DOMDoUntie`, `DOM_Keys.DOMDoVampireKiss`, `DOM_Keys.DOMDoWaitSandbox`, `DOM_Mind.CancelPromise`, `DOM_SlaverManager.ReleaseActor`, `DOM_PAH.isPAHPlayerSlave`, `DOM_Actor.Alter_Mood`, `DOM_PAH.GetSlaveAlias`, `DOM_Actor.Alter_Persona`, `DOM_Actor.leash_point=`, `DOM_Core.clearing_leash_point=`, `DOM_Core.NPCTraitsMessage`, `DOM_Generator.Alter_Persona`, `DOM_Keys.DOMActorAbduction`, `DOMLeashPointScript.ClearAndRemove`, `DOM_Actor.Alter_Lust`, `DOM_Actor.Alter_Pain`, `DOM_Actor.Alter_Training`, `DOM_Actor.Alter_Virginity`, `DOM_Actor.EnterRestrainedInFurniture`, `DOM_Actor.OnLeashEffect`, `DOM_Actor.Restore_Persona`, `DOM_Actor.StartSlapping`, `DOM_Core.DOMMoodInfo`, `DOM_Core.DOMOpenDiary`, `DOM_Core.DOMOpenPlayerDiary`, `DOM_Core.DOMToHSH`, `DOM_Core.DOMToHSHome`, `DOM_Core.DOMTrainingMessage`, `DOM_Core.GetSlaveType`, `DOM_Core.HSHToDOM`, `DOM_Core.HSHToPAH`, `DOM_Core.IsWeaponCaptureAllowed`, `DOM_Core.MoveActorToDOM`, `DOM_Core.MoveActorToPAH`, `DOM_Core.NPCFeelingsMessage`, `DOM_Core.NPCTrainingMessage`, `DOM_Core.SummonAllFollowers`, `DOM_Core.SummonRunnerSlaves`, `DOM_Core.SummonSlaves`, `DOM_Generator.Alter_Lust`, `DOM_Generator.Alter_Pain`, `DOM_Generator.Alter_Training`, `DOM_Generator.Alter_Virginity`, `DOM_Generator.EraseMemoryActor`, `DOM_Generator.ReadActorJSON`, `DOM_Generator.Restore_Persona`, `DOM_Generator.WriteActorJSON`, `DOM_Interactor.TieupActor`, `DOM_Interactor.UnTieActor`, `DOM_Keys.DOMDoCallMenu`, `DOM_Keys.DOMDoTakeOutOfBag`, `DOM_Keys.TieupActorAbduction`, `DOM_Mind.EraseMemory`, `DOM_Mind.TrainAnger`, `DOM_Mind.TrainFear`, `DOM_Mind.TrainResignation`, `DOM_PAH.MoodInfo`, `DOM_PAH.TrainingMessage`.

## 3. Specs

## 4. Fragment scripts with a non-trivial body

A body counts as non-trivial when, after dropping `None`/child guards, the alias lookup and traces, more than one statement remains. 79 of 451 scripts qualify; the other 372 are a single call (see JSON `call_sites` for the arguments).

| Script | Kind | Records | What the body does |
|---|---|---|---|
| `DOMAbductionMagicEffect` | mgef | 1 | calls DOM_SlaveManager.Capture, DOM_Mind.TrainAnger |
| `DOMAbductionPerk` | perk | 1 | calls DOM_SlaveManager.Capture, DOM_Mind.TrainResignation |
| `DOMBodyBagPerk` | perk | 1 | calls DOM_Keys.DOMDoTakeOutOfBag |
| `DOMFarmHand2Dismiss` | dialogue | 1 | calls DOM_Core.GetActor, DOM_Actor.EnterFollow |
| `DOMFarmHandRecruitOverseer` | dialogue | 1 | calls DOM_Core.GetActor, DOM_Actor.EnterOnDutyOverseer, DOM_Actor.SetTrainer |
| `DOMFarmHandsDismissOverseer` | dialogue | 1 | calls DOM_Core.GetActor, DOM_Actor.EnterFollow |
| `DOMFarmHandsRecruit` | dialogue | 1 | calls DOM_Core.GetActor, DOM_Actor.EnterOnDutyWork |
| `DOMFarmHandsRecruitSlave` | dialogue | 1 | calls DOM_Core.GetActor, DOM_Actor.EnterOnDutyWork, DOM_Actor.SetTrainer |
| `DOMFarmhandsDismiss` | dialogue | 1 | calls DOM_Core.GetActor, DOM_Actor.EnterFollow |
| `DOMInfoFamilyAbduct` | dialogue | 1 | calls DOM_Core.GetActor, DOM_Core.NPCFamilyAbduct |
| `DOMInfoFamilyAccept` | dialogue | 9 | calls DOM_Core.GetActor, DOM_Core.NPCFamilyAccept |
| `DOMInfoFamilyFree` | dialogue | 6 | calls DOM_Core.GetActor, DOM_Core.NPCFamilyFree |
| `DOMInfoFamilyKeep` | dialogue | 3 | calls DOM_Core.GetActor, DOM_Core.NPCFamilyKeep |
| `DOMInfoFamilyOffer` | dialogue | 1 | calls DOM_Core.GetActor, DOM_Core.NPCFamilyOffer |
| `DOMInfoFamilyPay` | dialogue | 1 | calls DOM_Core.GetActor, DOM_Core.NPCFamilyPay |
| `DOMInfoFamilyRansomOffer` | dialogue | 2 | calls DOM_Core.GetActor, DOM_Core.NPCFamilyRansomOffer |
| `DOMInfoFamilyRansomPay` | dialogue | 6 | calls DOM_Core.GetActor, DOM_Core.NPCFamilyRansomPay |
| `DOMInfoFamilyRecruit` | dialogue | 1 | calls DOM_Core.GetActor, DOM_Core.NPCFamilyRecruit |
| `DOMInfoFamilyRecruitOffer` | dialogue | 1 | calls DOM_Core.GetActor, DOM_Core.NPCFamilyRecruitOffer |
| `DOMInfoStats` | dialogue | 1 | calls DOM_Core.NPCStatsMessage, DOM_Util.SendMessage2 |
| `DOMInfoTraitsScript` | dialogue | 0 | calls DOM_Core.NPCTraitsMessage, DOM_Util.SendMessage2 |
| `DOMInteractionPerk` | perk | 1 | calls DOM_Interactor.UnTieActor, DOM_Interactor.TieupActor, DOM_Keys.TieupActorAbduction, DOM_Keys.DOMActorAbduction |
| `DOMKidnappingMagicEffect` | mgef | 1 | calls DOM_Keys.DOMActorAbduction |
| `DOMMagicAbuseMenu` | mgef | 1 | calls DOM_Keys.DOMDoCallMenu |
| `DOMMagicBrokenEffect` | mgef | 2 | calls DOM_Core.GetActor, DOM_Actor.Alter_Mood |
| `DOMMagicEraseMemory` | mgef | 1 | calls DOM_Core.GetActor, DOM_Mind.EraseMemory, DOM_Generator.EraseMemoryActor |
| `DOMMagicLeashEffect` | mgef | 1 | calls DOM_PAH.isPAHPlayerSlave, DOM_PAH.GetSlaveAlias, DOM_Core.GetActor, DOM_Actor.OnLeashEffect |
| `DOMMagicLeashToEffect` | mgef | 1 | calls DOM_PAH.isPAHPlayerSlave, DOM_PAH.GetSlaveAlias, DOM_Core.GetActor, DOMLeashPointScript.ClearAndRemove |
| `DOMMagicLeashToExplosion` | mgef | 1 | calls DOM_PAH.isPAHPlayerSlave, DOM_PAH.GetSlaveAlias, DOM_Core.GetActor, DOMLeashPointScript.ClearAndRemove |
| `DOMMagicLoveEffect` | mgef | 2 | calls DOM_Core.GetActor, DOM_Actor.Alter_Mood |
| `DOMMagicLustEffect` | mgef | 2 | calls DOM_Core.GetActor, DOM_Actor.Alter_Lust, DOM_Generator.Alter_Lust |
| `DOMMagicOpenDiary` | mgef | 1 | calls DOM_Core.DOMOpenPlayerDiary, DOM_Core.DOMOpenDiary |
| `DOMMagicPainEffect` | mgef | 2 | calls DOM_Core.GetActor, DOM_Actor.Alter_Pain, DOM_Generator.Alter_Pain |
| `DOMMagicPersonaBoost` | mgef | 1 | calls DOM_Core.GetActor, DOM_Actor.Alter_Persona, DOM_Generator.Alter_Persona |
| `DOMMagicPersonaRestore` | mgef | 1 | calls DOM_Core.GetActor, DOM_Actor.Restore_Persona, DOM_Generator.Restore_Persona |
| `DOMMagicPersonaShrink` | mgef | 1 | calls DOM_Core.GetActor, DOM_Actor.Alter_Persona, DOM_Generator.Alter_Persona |
| `DOMMagicPose` | mgef | 2 | calls  |
| `DOMMagicShockEffect` | mgef | 1 | calls DOM_Core.GetActor, DOM_Actor.Alter_Mood |
| `DOMMagicSpellBound` | mgef | 1 | calls DOM_Core.IsWeaponCaptureAllowed, DOM_SlaveManager.Capture, DOM_Mind.TrainFear |
| `DOMMagicStunEffect` | mgef | 1 | calls  |
| `DOMMagicSubjugationEffect` | mgef | 1 | calls DOM_Core.GetActor, DOM_Actor.Alter_Training, DOM_Generator.Alter_Training |
| `DOMMagicSummonFollowers` | mgef | 1 | calls DOM_Core.SummonAllFollowers |
| `DOMMagicSummonRunners` | mgef | 1 | calls DOM_Core.SummonRunnerSlaves |
| `DOMMagicSummonSlaves` | mgef | 2 | calls DOM_Core.SummonSlaves |
| `DOMMagicVirginRestore` | mgef | 1 | calls DOM_Core.GetActor, DOM_Actor.Alter_Virginity, DOM_Generator.Alter_Virginity |
| `DOMMoodInfoEffect` | mgef | 1 | calls DOM_PAH.isPAHPlayerSlave, DOM_PAH.MoodInfo, DOM_Core.GetActor, DOM_Core.DOMMoodInfo |
| `DOMNPCFamilyAbductRespectful` | dialogue | 2 | calls DOM_Core.GetActor, DOM_Core.NPCFamilyAbduct |
| `DOMQuestEnd1` | dialogue | 1 | calls  |
| `DOMQuestEnd2` | dialogue | 1 | calls  |
| `DOMQuestEnd3` | dialogue | 1 | calls  |
| `DOMQuestEnd4` | dialogue | 1 | calls  |
| `DOMQuestEndKeep` | dialogue | 1 | calls  |
| `DOMQuestEndSlave` | dialogue | 1 | calls DOM_Generator.getActorPrice, DOM_SlaverManager.ReleaseActor |
| `DOMQuestFollowKimli` | dialogue | 6 | calls  |
| `DOMQuestKimliEnslave` | dialogue | 2 | calls DOM_SlaveManager.SetActiveFurniture, DOM_SlaveManager.Capture, DOM_Mind.TrainRespect |
| `DOMQuestPreStart` | dialogue | 1 | calls  |
| `DOMQuestReleaseKimli` | dialogue | 1 | calls  |
| `DOMQuestStage20` | dialogue | 1 | calls  |
| `DOMQuestStage40` | dialogue | 4 | calls  |
| `DOMQuestStart` | dialogue | 1 | calls  |
| `DOMRecruitThugPerk` | perk | 1 | calls DOM_Generator.GetNPCTraits, DOM_SlaverManager.Recruit |
| `DOMSlaveInfoFeelingsScript` | dialogue | 0 | calls DOM_Core.NPCFeelingsMessage, DOM_Util.SendMessage2 |
| `DOMSlaveInfoMood` | dialogue | 1 | calls DOM_Core.NPCMoodMessage, DOM_Util.SendMessage2 |
| `DOMSlaveInfoStats` | dialogue | 1 | calls DOM_Core.NPCStatsMessage |
| `DOMSlaveInfoTraitsScript` | dialogue | 0 | calls DOM_Core.NPCTraitsMessage, DOM_Util.SendMessage2 |
| `DOMSlavePraise10` | dialogue | 1 | calls DOM_Core.GetActor, DOM_Actor.StartPraising |
| `DOMSlavePraise13` | dialogue | 1 | calls DOM_Core.GetActor, DOM_Actor.StartPraising |
| `DOMSlavePunish10` | dialogue | 1 | calls DOM_Core.GetActor, DOM_Actor.StartPunishing |
| `DOMSlaveRestrainInFurniture` | dialogue | 0 | calls DOM_Core.GetActor, DOM_Actor.EnterRestrainedInFurniture |
| `DOMSlaveStripNew` | dialogue | 1 | calls DOM_Core.GetActor, DOM_Actor.Interact_UndressNoAnim, DOM_Actor.SetShouldBeNaked |
| `DOMSlaveTransferOutfit` | dialogue | 2 | calls DOM_Equip.CheckAndTransferOutfit, DOM_Core.GetActor, DOM_Actor.SetOldOutfit |
| `DOMThugGotoCamp` | dialogue | 1 | calls DOM_Core.GetActor, DOM_Actor.SetTravelMode, DOM_Actor.EnterGotoCamp |
| `DOMThugHire` | dialogue | 1 | calls DOM_Core.GetFeeForRecruiting, DOM_SlaverManager.Recruit |
| `DOMThugOffer` | dialogue | 1 | calls DOM_Generator.GetNPCTraits, DOM_Core.GetFeeForRecruiting |
| `DOMThugSlaveHire` | dialogue | 2 | calls DOM_PAH.GetResignationFromFaction, DOM_PAH.GetSubmissionFromFaction, DOM_SlaverManager.AddActor, DOM_Core.GetSlave |
| `DOMThugSlaveOffer` | dialogue | 1 | calls  |
| `DOMTrainingInfoEffectScript` | mgef | 1 | calls DOM_PAH.isPAHPlayerSlave, DOM_PAH.TrainingMessage, DOM_Core.GetActor, DOM_Core.DOMTrainingMessage |
| `QF_DOM03Quest_0835D5CB` | quest | 1 | calls  |
| `SBCDOMEnslave` | dialogue | 1 | calls DOM_SlaveManager.Capture, DOM_Mind.TrainRespect |

## 5. Unknown

## Appendix B. Forms named above (script property -> record)

Resolved from the VMAD property bindings of the quest scripts (first script that binds the name).

| Property | EditorID | Type | FormID6 | Plugin | Bound on |
|---|---|---|---|---|---|

