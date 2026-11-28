# The mind of a captive - behaviour contract (Diary of Mine 8.5.6f DOM_Mind)

Source of every rule: `mods\PAH Diary Of Mine\Scripts\Source\DOM_Mind.psc` (22304 lines; M = DOM_Mind, A = DOM_Actor,
C = DOM_Core, G = DOM_Generator, U = DOM_Util, K = DOM_Keys). Port: `src\Mind*.cpp` (line numbers in every comment).

## 1. What DOM_Mind is

`DOM_Mind extends ReferenceAlias` and sits on the same alias as DOM_Actor (slave001..128). It keeps the captive's whole
inner state in script variables and Papyrus **states**: one state per mood (21 + the Auto State `empty_minded`), each
overriding up to 30 functions (M 1618-5687). The mood string `__mood` (M 268) and the Papyrus state are two things:
`mood = x` (setter M 273) writes `__mood`, runs `EndMood()` in the OLD state, `GoToState(x)`, resets the swing counter
and runs `StartMood()` of the new state. AfterAssign (M 627-635) writes `__mood` without changing the state.

Update chain (no own registration): DOM_Actor re-registers the alias for `OnUpdate` every `actorUpdateTimer` s
(A 1711) and for `OnUpdateGameTime` every 0.04-0.1 game hours + 0.01 x MOD_Modesty (A 1745); every script on the
alias receives both events, so DOM_Mind.OnUpdate (M 9251) and OnUpdateGameTime (M 9280) run on that clock.

- OnUpdate: `UpdateRegistered` (recompute the chances whose inputs changed), punishment tick (ticks_since_last_punished
  +1, resilience), walking on four, `HandleMindTimers` (timer_obedient, timer_warned), `OnMoodUpdate` (idles by mood).
- OnUpdateGameTime: enslaved time, `OnMoodUpdateGameTime` (per state: run away, recover from the mood, tears,
  spontaneous mood change after `mood_swing_max` ticks).

## 2. State (port: `struct Mind`, `src\MindState.h`; saved in co-save record `'MIND'` v1)

| DoM variable (line) | Type, default | Here |
|---|---|---|
| `name`, `title`, `actorSex`, `actorType`, pronouns, `actorLevel` (249-260) | strings/ints | fields, rebuilt by SetProperties |
| `__mood` (268) / Papyrus state | string "just_captured" / `empty_minded` | `mood_` / `state_` (enum `Mood`, GetMoodIndex numbering 0-21) |
| `mood_swing_ticks`, `mood_swing_max` (263-264), `canChangeMood` (266), `mood_is_busy` | 0, 30, true, false | fields |
| `__chance_*` (7179-8883, 43 floats), `registered_updates1/2` (8907) | 0.0, 0x7fffffff | fields |
| `__HEXACO_Traits[12]`, `__HEXACO_Base[12]`, `__HEXACO_Facets[45]`, `__HEXACO_InverseFacets[45]` (12362-12392) | float arrays | `std::array` fields; traits also in the DOMTrait*/DOMFacet* factions |
| `MOD_*` (12853-13736) | = Facets[i] / InverseFacets[i] (0..5) | getters over the arrays; `__MOD_SumAll/SkillAll` fields |
| `__TRAINING_Stats[28]` (12402): 0-5 primary, 6-11 love/loyal, 12-17 slaver skills, 18-25 sex/pose/house/work/combat, 26-27 timers | float | field; each set also writes `GetTrainingFactionByIndex(i)` rank (M 13745) |
| `__TRAINING_Virginity[5]`, `__TRAINING_Counter[35]` | int | fields + DOMVirgin* / DOMNb* factions |
| `__total_training`, `__total_love_feelings`, `__total_loyal_feelings` (15065-15111) | float | fields |
| `is_slave`, `is_slaver`, `is_freed_slave`, `is_player_actor`, `is_player_slave`, `is_love_interest` (9351-9480) | bool | fields (+ DOMIsLoveInterest) |
| `actor_owner*` (9454-9465) | Actor, strings, int -1 | fields (owner as FormID) + DOMActorOwnerGender |
| `timer_obedient` (16908), `training_status(_name)`, `slaver_status(_name)` (17041-17063) | 0, "freshly captured", 0, "rookie" | fields |
| `__ticks_since_last_punished` (17639) 1000, `time_last_abused`, `time_last_resilience`, `ticks_since_last_hit` | | fields |
| punishment / praise reason slots `[8]`, `last_*`, `warn_*`, `timer_warned`, `reason_warned` (18633-19428) | | fields + DOMPunishmentReason0-7 / DOMPraiseReason0-7 |
| `__should_*` life style flags (16345-16689) | bools | **not copied**: the getters read DOMShouldBe* / DOMShouldWearArmor / ... (Clothes and dialogue own them) |
| arousal (`__is_aroused_for` ...), drinking (`__drunk_level` ...), promises, kinks, memories | | defaults only (blocks not ported) |
| `default_aggression/confidence/assistance/morality` (1016) | | fields, taken from Captivity's originals |

## 3. Functions in scope (DoM line -> what it does -> who calls it)

Callers counted over the 526 other scripts (`mind.X` / `akMind.X`); 303 of the 672 members are called from outside.

**Setup and teardown (586-1351)**
- `AfterAssign(isSlave,newActor,playerOwned)` 603 - ClearValues, owner = player, `__mood` = just_captured/afraid, SetProperties,
  SetPersonality, SetLoveInterest, `mood = "just_captured"` (new) or ResetMood, SetRelationshipToPlayer. Caller: DOM_SlaveManager.AddActor 457-460 (Capture: newActor = true).
- `SetPersonality(newActor)` 1072 - AVs, traits (G.GetNPCTraits), base traits, CheckFacets, training stats from factions
  (G 6853), life style flags from factions, virginity, punishment/praise reasons from factions, kinks, CheckMood, CheckFactions.
- `ResetMood` 712 (A 1490 InformIsCaptured, A 12032), `CheckMood` 1038, `CheckFactions` 1046, `ClearValues` 848,
  `SetProperties` 823, `SetGender` 738, `SetLoveInterest` 992, `ReCheck` 1021 (A 543), `BeforeClear` 1234 (A 1277),
  `SetObedientTimer` 691 (A x9), `ApplyPredatorBonusAtCapture` 702 (A 1496), `SendDifficultyMessage` 685, titles 1301-1347.
**Moods (1351-5687)** - `mood` setter 273 (A x9, C x5), `SetMoodReleased` 1358 (A 1304-1334), `CheckMoodFactions` 1383,
`SetMoodFaction` 1495, `GetMoodByFaction` 1545; per state: StartMood / EndMood (mood factions, notification, expression,
relationship rank), OnMoodUpdateGameTime, OnMoodUpdate, OnExperiencePain, OnEndPunishment, OnEndSex, RecoverFrom, the
`get*Multiplier` family, `*MoodBase`, ChooseIdle / ChooseTopic, IsObedient / IsScaredToObey / IsBrokenToObey /
IsDevoted / IsBrainwashed / IsInLove / IsHappy / IsAngry / IsAfraid / IsShocked / IsAshamed / IsSad / IsCrying,
MoodReactionFactor, GetMoodIndex, SetRelationshipToPlayer. IsDevoted: A x25, Diary x25, C x5.
**Mood independent / swing / events (5687-7177)** - ChooseMoodChange 6018, ChooseMoodSpontaneous(OnTick) 6357/6442,
MoodSwing* 5826-6000, MakeMood* 6485-6540, MakeStop* / MakeBreak* 6556-6750 (A), MakeAngryFor / MakeAshamedFor /
MakeSadFor / MakeAfraidFor (A x6/x5/x2/x1), TryWearClothes 5753 (A 18122, 18147), TryCoverSelf, tears helpers.
**Chances (7177-9216)** - `SetChanceX` caches `ChanceX()`; `GetChanceX` returns the cache (C x25 for the status panel);
`RegisterForUpdateChanceX` sets a bit, `UpdateRegistered1/2` (9083/9178) recompute the flagged ones.
**Recover (9216)** RecoverFromSadByComfort / RecoverFromShockByComfort. **Events (9248)** OnUpdate, OnUpdateGameTime, OnToldOff.
**Counters and flags (9349-9623)** - owner (SetSlaveOwner 9401, DOM_SlaveManager), IsNotRespectful 9493 (A x39),
IsWalkingOnFour 9570, HandleWalkingOnUpdate 9613.
**HEXACO and training (12128-15933)** - CheckFacets 12434, SetHEXACOValue 12637, MOD_* getters, SetTrainingValue 13745,
Train{Submission,Fear,Humiliation,Anger,Resignation,Respect} 13774-13952 (fragments: DOMAbductionMagicEffect TrainAnger,
DOMAbductionPerk TrainResignation, DOMMagicSpellBound TrainFear, DOMQuestKimliEnslave / SBCDOMEnslave TrainRespect),
love/loyal 13966, slaver skills 14063, sex training 14221, counters 14501-15052, totals 15062, Display*Message 15136/15182,
untraining 15243, TrainForReason 15475, TrainForWornDevice 15277, TrainFor*Slave 15657-15711, TrainForFriend 15720, TrainAll 15801, trainer training 15829-15933.
**Response to orders (16894-17393)** - `WillObey(reason, ifacet, itraining, strength, do_msg, choose_not)` 16909 (A x43,
DOM_Interactor x6): obedient mood -> yes; else chance = facet x (1 - training/100) x strength against a roll (or the 0.5
threshold); "not in the mood" = chance x MoodReactionFactor; then punished / warned memories; refusal notes a punishment
reason with a message. HandleMindTimers 16896, training status 17024-17270 (Diary x49), Get*Effect 17325-17389 (DOM_Interactor).
**Is feeling (19853)** StartGuilt, IsComforted, IsAVirgin. **Talking (21779)** WillNotTalk (A x5), WillTalk* (A),
Get*TopicSubject, GetMainEmotion, CheckPotentialSlaverFaction 21994, SetDefault/BaseTraits, SetVirginStatus.
**Notifications (22076)** GetOwner*, SendNotification* (DOM_Core 7109-7185: message levels 0-5).
**Reasons (18631-19853, needed by WillObey and the moods)** WillObeyBecauseWarned / Punished / Abuse, WasWarned,
IsEquivalentReason, WasPunishedFor, Add/Remove*ReasonInSlot, SetNextPunishmentReason{Silent,OnceMessage,ForceMessage},
AddNextPraiseReason, SetNextPraiseReason*.
**Clothes call sites** - A 17972 `SetShouldBeNaked`: `WillObey(2,-15,2,1.0,false)` or naivety or humiliation roll;
refusal: punishment reason 2 (17 when already naked) + MakeAngryFor(10). A 16990 `Interact_Strip`: `StartUndressing`
M 19995. A 16938 `Interact_Undress`: `StartUndressingForced` M 19968. A 18100/18128 `TryEquipInventory` /
`TryWearClothes`: `mind.TryWearClothes()` M 5753 = `!WillObey(2,12,2,1.0,false)` -> forced dress-up + "covering self".

## 4. What the content reads (dialogue / packages / effects conditions, `docs\dialogue-conditions.md`)

| Faction | Conditions | Written by the mind |
|---|---:|---|
| DOMMoodAfraid / Angry / Inlove / Sad / Loyal / Broken / Ashamed / Neutral / Shock / JustCaptured / Happy | 225 / 197 / 159 / 128 / 112 / 103 / 101 / 63 / 61 / 34 / 3 | StartMood / EndMood, CheckMoodFactions, SetMoodFaction |
| DOMIsRespectful | 167 | was_respectful setter |
| DOMVirginVaginal / Same / Oral / Anal | 90 / 69 / 14 / 12 | SetVirginStatus, virgin_status_* setters |
| DOMShouldBeRespectful, DOMShouldWalkOnFour, ... | 82, 2 | read only here (life style orders not ported) |
| DOMPunishmentReason0-7, DOMPraiseReason0-7 | 29-30 each | reason slots |
| DOMHistoryFaction | 28 | BeforeClear |
| DOMTrain* / DOMLove* / DOMLoyal* / DOMNb* (DOMTrainSubmission 206) | | SetTrainingValue / SetCounterValue / CheckFactions |
| DOMPotentialSlaverFaction, DOMIsLoveInterest, DOMActorOwnerGender, DOMTobeComfortedFaction | 4, -, -, 1 | CheckPotentialSlaverFaction, love interest, owner, tears |
| relationship rank to the player (GetRelationshipRank, 129 INFO) | | SetRelationshipToPlayer per mood, SetRelationshipReleased |
