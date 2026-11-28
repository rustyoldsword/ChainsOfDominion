# The mind of a captive, part 2 - contract (Diary of Mine 8.5.6f)

Source: `mods\PAH Diary Of Mine\Scripts\Source\` (M = DOM_Mind, A = DOM_Actor, K = DOM_Keys, I = DOM_Interactor,
C = DOM_Core, G = DOM_Generator, P = DOM_PlayerAlias, N = DOM_Animator, U = DOM_Util). Part 1 (moods, chances, training
values, WillObey, reason bookkeeping): `docs\analysis\mind-contract.md` of the main tree. Not here: arousal, orgasm, sex,
OStim, bathing (next block), the diary (other agent), escapes / calls for help, trainers and rivals.

## 1. State added to `struct Mind` (co-save 'MIND' v2; a v1 record still loads, the new fields keep their defaults)

| DoM variable (line) | Default | Notes |
|---|---|---|
| `whipping_pain_damage`, `cane_/slap_/whip_pain_damage`, `whipping_type`, `current_punishment_type` (M 18650-18658) | 0, "" | pain punishment counters |
| `correct_cover_self` (M 19363) | true | RemoveNextPunishmentReason skip once |
| `__should_*` life style flags (M 16343-16726) | false (armor true) | stay as Registry factions (DOMShould*), read by dialogue |
| `__was_should_be_naked/_hold_weapons/_wear_armor` (M 16525) | false | Undress/Redress before bathing/sex (next block uses them) |
| `promiseTimer`, `promiseOath`, `__promise_kept` (M 17395) | 0, "nothing", 0 | + faction DOMPromised rank 1-6 (105 dialogue conditions) |
| kinks: `effect_kinks_slot[128]`, `effect_kinks_nb/max/idx`, `hidden_kinks_slot[8]`, `hidden_kinks_nb` (-1), `known_kinks_slot[8]`, `known_kinks_nb` (M 17657-17727) | | + DOMHiddenKink0-7 / DOMKnownKink0-7 ranks; filled from Personality::Profile at capture |
| memories: capture block + `memory_entries`, 128 x {time, category, mood, level, ntimes, respectful, flag, location, type, reason, txt}, `ncat[128]` (M 2849-2992) | | storage only; the diary writes into it |
| drinking: `drunk_traits_save*`, `intake_alcohol*`, `blood_alcohol*` (M 11776-11789) | 0 | + DOMDrunkLevel rank |
| `drunk_level`, `drunk_passedout`, `drugged_passedout` (M 11743) | 0 | |
| `personality_index` -1, `Sum_HEXACO`, `Sum_PRISM` (M 18466) | | poses by personality |
| `before_training[16]` (M 21214) | | verbose trace only |
| player's skills: a Mind of the player (P `actor_mind`): TRAINING_Stats 12-17, P `skills_difficulty` | 0, setting PlayerSkillsSpeed | replaces the neutral 1.0 stand-ins |

DOM_Actor state the interactions need (kept per captive in the interactions module, not saved): `is_whipped/is_slapped/
is_caned` (A 12847), `pain_giver`, `prehit_health` (A 3790), `interact_is_busy` (A 12740), victim (C `currentVictim`).

## 2. Functions (DoM line -> callers)

**Interactions (M 19938-21212)**: StartPricing 19940 (A 13959), StartComfortingWith 20279 (A 12804, K 5710), GetBestFlatter
20382, StartFlatteringWith 20403 (A 12742/12759, K 4152/5839), GetMinimalTraining 20486, GetBestInsult 20541,
StartInsultingWith 20562 (A 12773/12790, K 4202/5904), StartInsultCrying 20673, StartThreatening 20695 (A 12838,
K 5594), StartChattingPersonality 20721 / StartChattingFeelings 20846 (C 4271 DOMInfoTraitsAdjust / DOMInfoTrainingAdjust,
dialogue), StartScolding 20934 (A 12918, K 6531), StartPraising 20980 (A 17026 Interact_Praise), StartPunishing 21008 /
StartPunishingByIndex 21026 (A 12935 StartPunishingByActor), EndPunishing 21116 (A 12958, M HandlePunishmentOnUpdate).
**Train after event (21212-21757)**: PrintTrainingBefore/After 21223/21251, TrainAfterPunished 21311, TrainAfterScold
21457, TrainAfterPraise 21531, TrainAfterShock 21653 (moods: shock StartMood), TrainForWeather 21759 (A 3943).
**Punishments (17609-17654)**: HandlePunishmentOnUpdate 17614 (whipping ends one tick after the last hit),
HandlePunishmentOnHit 15935 (A 3781 from A OnHit 1791).
**Reasons (18631-19853, rest)**: GetNumberOf(Next|Extra)PunishmentReasons, HasExtraPunishmentFor*, GetNextPunishmentReason,
GetAnyPunishmentReason, Get(VeryImportant|Major|Any)NextPunishmentReason, GetNextPunishmentReasons, IsPunishingFor,
RemoveNextPunishmentReason, Get*ReasonString, the praise twins, GetNextPraiseReasonByIndex, RemoveNextPraiseReason.
**Promises (17393-17609)**: PromiseWasKept, HandlePromiseOnUpdate (mind tick), TrainForPromiseOnUpdate, StartPromising
(A 12822, K 5617, fragments DOMPromise1-6), SetPromise, ClearPromise, ChangePromise, RenewPromise, CancelPromise.
**Kinks (17654-18464)**: counters/lists, ResetKinks, SetHidden/KnownKinksFromFactions, SetKinks, AddHidden/KnownKink(InSlot),
HasHidden/KnownKink, CheckAndRegisterKink (A x40, M x30), RegisterEffectKink, DiscoverHiddenKink, CheckRestrainedKinks,
SaveKnownKinks / RestoreKnownKinks / RestoreHiddenKinks / ClearKinks. Generation stays in Personality.
**Memories (2838-3287)**: ClearMemories, HasMemory, FreeSome*, MergeMemories, CollapseMemory, StoreNewMemory,
LastMemoryIsCat, Reset(Text|All)Memories, RegisterNewMemory (mod event: dropped).
**Drinking (11741-12128)**: drunk_level setter, GetDrunkLevel, GetBloodAlcohol, IsDrunkPassedout, MakeSober,
Save/RestoreTraits*, IngestNarcotic, IngestAlcohol, HandleAlcoholEffects, HandleAlcoholOnUpdate (mind tick).
**Combat & health (15933-16331)**: HandleShouldHaveFought (mind tick), TrainAfterFailedToFight, TrainAfterCombat,
(Un)RegisterCombatEvents, UpdateCombatActorValues, UpdateCombatStrength, SetBaseActorValue, RegenHealth, RestoreHealth,
DamageHealth, GetBaseHealth, UpdateHealth/Stamina/Magicka/Skill, UpdateCombatStrengthToPlayerLevel; UpdateIsFighting
(A 3723 OnCombatStateChanged), CheckIsFighting.
**Life style (16331-16808)**: (Un)SetShouldFightForPlayer (K 8280), should_fight_for_player / should_be_respectful /
should_walk_on_four / should_be_silent / should_be_noorgasm setters, IsRespectfulWritings, (Un)SetShouldBeSilent (K 6834),
should_be_naked / wear_armor / hold_weapons setters (-> Clothes), SetShouldBeNakedSoft, GetShouldHoldWeaponsOverride,
was_fighting_for_player, CheckWasAllowedToOrgasm. DOM_Actor (Un)SetShouldBeRespectful / (Un)SetShouldWalkOnFour (K 4801/5018).
**Poses by personality (18464-18631)**: Get/Update/ComputePersonalityIndex with C 4833-5044; N GetPoseFromArray 1166 and
GetCovering/Shamed/ShockedPose 1487-1510 (Anim_CoverSelf / Anim_Shamed / Anim_Shocked, A 8788-8838).
**Misc**: IncreasePainForced 9759 (A 17622), IncreasePersonaForced 9773, EraseMemory 9789, RestorePersonality 9997,
HEXACO_* / TRAINING_* / memory_* array accessors, Get(Persuader|Depraver|Slaver)Modifier of other actors (C 963-1028).

## 3. DOM_Actor / DOM_Keys / DOM_Interactor / DOM_Core entry points ported here

A: StartPunishing, StartPunishingByActor, StartPunishingWithTag (non-sex types), EndPunishing, StartWhipping, EndWhipping,
StartSlapping, Interact_Punish (types pain / scold / JSON punishment types; rape -> next block), Interact_Praise, StartPraising,
StartScolding, StartThreatening, StartComfortingWith, StartFlattering(With), StartInsulting(With), StartPromising,
Interact_Price (-> StartPricing), SetShouldBeRespectful / UnsetShouldBeRespectful, SetShouldWalkOnFour /
UnsetShouldWalkOnFour, CorrectBehaviour, GetBehaviourString / GetBehaviourModifier, SetAsVictim / UnsetAsVictim,
OnHit (whipping by the player), OnCombatStateChanged, Anim_CoverSelf / Anim_Shamed / Anim_Shocked / Anim_Stagger.
K: DOMDoFlatter, DOMDoInsult, DOMDoPraise, DOMDoScold, DOMDoBeRespectful, DOMDoBeSilent, DOMDoFightForMe, DOMDoWalkOnFour.
I: Interact_Punish, Interact_Praise, Interact_PunishWithTag (captives only). C: DOMInfoTraitsAdjust / DOMInfoTrainingAdjust
(captives), SetAsVictim / UnsetAsVictim, GetEnforcer/Persuader/Depraver/Predator/Slaver/DeceiverModifier, TrainSkill*.
Panel (src\legacy\Actions.cpp): Treat tab punish / threaten / insult / praise / comfort / flatter / promise, Nature tab
respectful / silent / fight for me, Orders tab walk on all fours.

## 4. JSON animations (N / A 7255-7560)

`Animations.json` key -> `actors`, `animations1/2` (event per scene), `angles1/2`, `timers` (x `anim_speed_sec`). Pair:
both actors at the slave's spot, actor angles + angle1/2, `IdleForceDefaultState` at the end. Punishment types
(PunishmentTypes.json: name, animation1 / animation2 = bounded, tat1 / tat2) and praise types (PraisingTypes.json).

## 5. What the content reads (dialogue / packages)

DOMPromised (105 INFO, rank 1 freedom .. 6 sacrificed), DOMIsRespectful (167), DOMShouldBeRespectful (82),
DOMPunishmentReason0-7 / DOMPraiseReason0-7 (29-30 each), DOMActorIsVictim (16, QuestAlias; rank 1 pain, 2 sexual,
3 verbal), DOMShouldFightForPlayer (4), DOMShouldBeSilent (2), DOMShouldWalkOnFour (2), relationship rank to the player.
Written but not read by content: DOMFailedToFight, DOMDrunkLevel, DOMHiddenKink0-7, DOMKnownKink0-7, DOMIsWalkingOnFour,
DOMSkill* (also the player's). No global variable is written by this block.
