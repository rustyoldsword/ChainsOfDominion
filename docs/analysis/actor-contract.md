# DOM_Actor (and the DOM_Animator / DOM_Interactor / DOM_Dialogue parts it uses) - contract of the original

Diary of Mine 8.5.6f, `mods\PAH Diary Of Mine\Scripts\Source\`. A = DOM_Actor.psc, AN = DOM_Animator.psc,
I = DOM_Interactor.psc, D = DOM_Dialogue.psc, K = DOM_Keys.psc, M = DOM_Mind.psc, C = DOM_Core.psc, E = DOM_Equip.psc.
Read from the sources (eight read-only passes, one per slice); what was not determined is said so. The port is in
`src\Actor*.cpp` (PORT-NOTES-actor.md).

## 0. Scope, measured

`tools\unhandled.py` (natives of `data\shim-table.json` without a handler, parsing shared with `check_handlers.py`):

| Script | natives | unhandled before | unhandled after |
|---|---:|---:|---:|
| DOM_Actor | 1150 | 988 | 550 |
| DOM_Animator | 201 | 201 | 58 |
| DOM_Interactor | 133 | 125 | 95 |
| DOM_Dialogue | 61 | 61 | 0 |

How DOM_Actor is reached at all (every core script is a shim of natives): (1) the dialogue fragments call
`DOM01.GetActor(x).Fn()` or `DOM_Keys.DOMDo*` (inventory `dialogue-orders.json`, 228 targets); (2) the engine fires the
alias events (OnLoad, OnCellLoad, OnLocationChange, OnActivate, OnHit, OnSit, OnGetUp, OnCombatStateChanged, OnVampireFeed,
OnEnterBleedout, OnGrab, OnObjectEquipped ...); (3) other mods call a few by name (pahcore: getName, setDisplayName,
SetCrimeFaction; BHDOMinterface: EnterOnDuty / ExitOnDuty; PAH: DOM_Animator.ReleaseActor); (4) the ported natives
themselves (the mind's `actor_alias.*` hooks). OnUpdate / OnUpdateGameTime / OnOrder* / OnAnimationEvent / OnGainLOS fire
only after a Papyrus registration, which no ported native makes: the loops are the main ticker's, orders are calls.

## 1. The two loops and the alias events

- **OnUpdate (A 1668)**, every `DOM01.actorUpdateTimer` s (setting ActorUpdateTimer, 3.0): busy -> again in 1 s. Body:
  `if !mind.is_player_slave` { dialogue timers -1, HandleRegenOnUpdate, HandleWeatherOnUpdate, HandleTopicAndIdleOnUpdate };
  UpdateIsMovingOnTick; HandleSlappedOnUpdate; TryRemoveChoke / Spank / SlapBoobs; the state's OnBehaviourUpdate.
- **OnUpdateGameTime (A 1715)**: the state's OnBehaviourUpdateGameTime, HandleDirtOnUpdate, then again in
  `RandomFloat(0.04, 0.1) + MOD_Modesty * 0.01` game hours (busy: 0.05). Nothing in DOM_Actor starts the loops: the
  managers call both after AfterAssign (DOM_SlaveManager 464).
- **HandleRegenOnUpdate (A 3884)**: every `actorRegenTicks` updates `mind.RegenHealth(actorRegenAmount)`.
- **HandleTopicAndIdleOnUpdate (A 7236)**: 3D loaded; not blocked and not gagged: 25 % `ChooseTopic(PlayerRef)`; canIdle: 5 %
  `mind.ChooseIdle()`.
- **UpdateIsMovingOnTick (A 383)**: moved > 10 units; running / sprinting and blindfolded (denominator 15, 10 back cuffs,
  12.5 front) or cuffed (25 back / boxtied / yoke, 35 front / crossed / armbinder): `RandomFloat() * d < MOD_Panic` ->
  `TripAndFall(4 / 2 / 1.5)`.
- **OnLoad (A 462)**: SetProperties, OnBehaviourLoad, game-time update in 0.05 h. **OnCellLoad (A 1977)**: equip pass if
  `cellEquipToggle`, OnBehaviourCellLoad. **OnLocationChange (A 1988)**: equip pass if `locationEquipToggle`,
  UpdateLocation, shamed arousal (sex layer), OnBehaviourLocationChange.
- **OnActivate (A 1878) / HandleDialogueOnActivate (A 12099)**: by the player: SetAlpha 1; in combat: StopCombatAlarm,
  Activate(player, default only).
- **OnSit (A 3742)**: ZaZ furniture keyword (`DOMZaz.hasKeywordFurniture`) -> restrained_in_furniture; doing a favour ->
  pose_in_furniture; SetDoingFavor(false). **OnGetUp (A 3761)**: is_sitting false.
- **OnVampireFeed (A 1909)**: `mind.TrainForVampireFeed(target)`. **OnVampirismStateChanged (A 1901)**: notification.
- **OnEnterBleedout (A 17909)**: bleedout_active only. **OnGrab (A 1888)**: log. **OnActorAction (A 3768)**: unregisters.
- **OnHit (A 1791)**, OnCombatStateChanged (A 3723): already Interactions.cpp's.
- **OnAnimationEvent / OnGainLOS**: in the tied and furniture states: re-pose; owner in sight: with
  `RandomFloat()*100 < fear_training && RandomFloat() < MOD_Fearfulness` "shivers as <owner> is in sight", TrainFear(0.5).

## 2. The behaviour setter and the states (A 18171-22272)

Setter (A 18171): refused when busy, the player, passed out (alive), in a SexLab scene, or **on duty** unless the new value
is do_nothing / wait_in_bag (A 18192). Same value: only if CanResetBehaviour (false in do_nothing, do_nothing_tied,
wait_at_leash_point, wait_in_bag, follow_player, running_away, restrained_in_furniture, bathing). Order: old EndBehaviour ->
SetPrevPoseState (pose marker deleted, pose saved to prev*) -> Anim_IdleReset -> remove DOMActionFleeing -> new
StartBehaviour -> SetCombatStatus (teammate iff canFight && should_fight_for_player, else calmed) -> EvaluatePackage ->
TryWearClothes -> DOM04.NotifyChangeBehaviour -> "BehaviourChange" (not for running_away) -> CheckLeashed.

| State (A line) | Ranks on start | M I F | Start / update / end in short |
|---|---|---|---|
| wait_in_bag 18747 | Waiting 5, InContainer 1 | 0 0 0 | bondage +1, kink 94, "InBag"; end "OutBag" |
| on_duty 18855 | OnDuty 1 (+AygasIgnore) | 1 1 1 | pose marker as vehicle; "is on duty" |
| on_duty_clean 18893 | OnDuty 2, Sweeping 2 | 1 1 1 | the clean_house cycle at the post |
| on_duty_work 19012 | OnDuty 3, Working 1 | 1 1 1 | the work loop at the post (see bugs) |
| on_duty_restrained 19102 | OnDuty 4, Tied 5 | 0 0 0 | struggle, no breaking free |
| on_duty_overseer 19178 | OnDuty 5 | 1 1 1 | every 25 ticks scold or whip the trainees |
| follow_trainer 19405 | Following 2 (+FollowMode) | 1 1 0 | target = trainer; no trainer -> follow player |
| follow_target 19445 | Following 3 (+FollowMode) | 1 1 0 | target = actor_target |
| running_away 19511 | Fleeing 3 | 1 0 0 | target = owner (Flee branch); reason 25; "Runaway" |
| pose 19584 | Posing = poseId | 1 0 1 | StartPose, marker + SetVehicle, kink 74; game time: WillObeyBecauseWarned(15) / MakeStopPose (-> wait, DOMFailedToPose) / praise 2 after pose_threshold |
| masturbate 19694 | Masturbating 1 | 1 0 1 | poseId 1000 / 2000 / 3000 bands; WillObeyBecauseWarned(19) / MakeStopMasturbate; ChooseMasturbateIdle (arousal: sex layer) |
| restrained_in_furniture 20246 | Tied 4 | 0 0 0 | sits in nextTiedInFurniture (Activate), struggle and break free |
| pose_in_furniture 20397 | Posing 2 | 0 0 0 | as above without restraint; the pose loop |
| clean_house 21356 | Sweeping 2 (+WaitMode) | 1 1 1 | 25-tick cycle: 0/9 sweep (1), 8/15 pick up (2, CleanTheMess), 16 sandbox (3); IsBreakingWork -> wait_sandbox |
| work 21956 | Working 1, WorkMode | 1 1 1 | workplace by mode (1 MineOreScript activators, 2 ResourceFurnitureScript furniture, 4 flora, 5 trees), Travel (1) -> Activate + Sandbox (2) -> rest (3); ore up to work_training/4+2 |
| guard 21456 | Guard 0 | 1 1 1 | "will guard this area" |
| travel 21484 | Travel 0 | 1 1 0 | to CampMarker; there: by DOMTravelMode wait / punish / guard / sex training / drop trainees |
| jail_stand 21535 | Jailed 1, JailMode 1 | 1 1 0 | IsBreakingWait -> jail_sandbox |
| jail_sandbox 21567 | Jailed 2, JailMode 2 | 1 1 0 | idle activities |
| jail_restrained 21627 | Jailed 3, Tied 3, JailMode 3 | 0 0 0 | kneeling tie-up pose, struggle, break free -> jail_sandbox |
| jail_travel 21776 | Jailed 0 (+Travel 1) | 1 1 0 | a static with a CWPrisonerMarker1..4 keyword within 2000; arrival < 150 -> EnterJailByMode; 24 ticks -> MoveTo |
| punishing 20733 | Punishing 1 | 1 1 1 | whip; first cycle pose / secure trainees, then fetch the next one |
| fetch_trainee 20664 | Punishing 2 | 1 1 1 | Follow (80) the trainee; < 100 -> punish_trainee; 4 ticks -> teleport |
| punish_trainee 20566 | Punishing 3 | 1 0 1 | a stroke every second update, done after 20 |

Enter* wrappers (A 6078-7096, 18804-18840, 22207-22272): each tests is_on_duty and assigns the behaviour. EnterWork(imode
1..6), EnterSweep, EnterGuard(Msg/Camp), EnterGotoCamp (gather + cuff trainees, travel when the slaver has a camp),
EnterJailByMode (rank 2 sandbox, 3 restrained, 4..9 stand cuffed, else stand), EnterJailTravel(imode), EnterOnDuty*(msg,
title[, work type]), ExitOnDuty (do_nothing, 2 s, follow player), EnterFollowTrainer / Target / PlayerOrTrainer /
PlayerIfNearby / PlayerIfPosing, Enter(Pose|Restrained)InFurniture(+AlreadySitting), EnterMasturbate*, EnterPunish*,
EnterFetchTrainee. DOM_Keys orders: DOMDoWork (K 8229), DOMDoCleanTheMess (K 8206), DOMDoJail (K 8262, jail wheel 0..6),
DOMDoGuard (K 10084), DOMDoSetCamp (K 10024), DOMDoGoToCamp (K 10035), DOMDoEntertain (K 4660), DOMDoDisplay (K 5051),
DOMDoKneel / Attention / Salute (K 6862-6890), DOMDoMasturbate(Menu) (K 4738 / 5779), DOMDoPoseMenu (K 2825), DOMSexyPoseMenu
(K 5466), DOMDoFixMe (K 6637), the trainee orders (K 8940-9000).

## 3. Poses (A 7140-7200, 13722-14180, AN 1166-2210)

poseId: 1 tied, 2 restrained in furniture, 3 pose in furniture, 10 kneel / salute held, 20 drinks, 21 flowers, 30 chair,
99 torch, 100 dance, 101 music, 102 cute / display / DoPose, 103 exercise, 104 cleaning, 105 test, 110 breasts, 111 ass,
112 front, 113 submissive, 1000+ / 2000+ / 3000+ masturbation bands (+20 climax). Do* orders: `WillObey(15, facet,
training)` -> ChooseAnswerNo, else ChooseAnswerYes, SetPose(pose, rank), behaviour pose, TrainSkillPersuader(0.5). Facets:
dance / music / drinks / flowers / light 21,22; exercise / display -36,22; cute / pose 21,3; submissive 21,0; presentations
21,2; chair 21,2 (a DOMFurniChair / DOMFurniStraddle marker as vehicle). DoEntertain maps kneel / attention / salute to
DoSalute, the rest to Do*, cleaning to EnterSweep, favor to wait + SetDoingFavor.

Animations.json: one key `animationsList`, 129 entries `{actors, animations1[, animations2, timers, angles1/2,
descriptions]}`. GetPoseFromArray(actor, list, default): empty -> default; else index `int(n/20 * personality index)` (or
random with alwaysRandomizeAnimations); "GS" -> GetRandomGSPose. Male / female lists by `actorSex % 2`. The getter -> key
table is in ActorExtras.cpp (kGetters / kSlaveGetters). Pose transforms: GetTieupStrugglePose (ZapWriPose<N> ->
ZapWriStruggle<N>, crosses, APCAO), GetTieupEnterPose / ExitPose, GetTieupExteriorPose, IsTiedUpPoseCanKneel.

## 4. Escapes, help, struggling (A 9398-9810, 13454-13760)

- Settings: runawayToggle, escapeToggle, callForHelpToggle, alarmToggleRunaway, friendToggle, rivalryToggle,
  chanceRunAwayMultiplier, runAwayValue (the last two inside the mind's chances).
- Triggers: the mind's mood tick `MakeRunAway()` (M 6773: timer_obedient, chance * multiplier, magic leash -> reason 25)
  -> `actor_alias.TryRunAway()`, or `TryCallForHelp()` when she cannot run; breaking free in tied / chained / restrained /
  furniture (then EnterWait, RemoveCuffs, MakeRunAway); TryRunAwayFriends -> friends' `MakeRunAwayGang(x)`.
- **canRunAway (A 219)**: canMove, not in the hidden cell, not in a bag, not leashed, not jailed, no defeat.
- **TryRunAway (A 9501)**: guards; !canRunAway -> TryCallForHelp(true); trainer within 2000 -> "caught trying to run away",
  help, trainer praise 45 + kink 107; else "<name> is trying to run away", running_away, TryRunAwayFriends.
- **running_away update (A 19531)**: leashed -> follow; !canRunAway -> help; > 15000 from owner (and trainer not with him)
  -> dress, help, TryEscape; running -> panic trip (`RandomFloat()*mod < MOD_Fearfulness`, mod 5 / 1 blindfold, halved if
  warned), help; blindfold / gag off when the hands are free; naked -> dress. Caught: a non-hostile hit (CorrectBehaviour
  -> follow), the leash, Anim_Brand, CheckRunningAway.
- **TryEscape (A 9803)**: escapeToggle -> ReleaseOrDelete(false) (mood released, alias cleared).
- **TryCallForHelp (A 9620)**: throttle `10 * MOD_Anxiety` ticks; passed out / in dialogue / > 72000 from the player:
  nothing; roll `ChanceCallForHelp`; bag: mumbles; leashed: refrains; gagged: garbles (or tries to get rid of the gag);
  else "is yelling for help!" + ChooseAnswerHelp; enemy already: alarm; else TurnOnCrimeFaction + alarm, 2 s, "calls ...
  for help!", 2 s, can't move: "is trying to escape!"; angry: aggression 1, StartCombat(player), ChooseAnswerAttack;
  else calmed, ChooseAnswerWhat. Events "CallForHelp" with inbag / leashed / mumbles / yells / fights.
- **Struggle ladder (A 19831 tied etc.)**: IsBreakingTieup (`MakeBreakTieup`, caught by the trainer) -> warned(7, 0.5):
  TrainForBondage / TrainPose; IsBreakingRestraint (`MakeBreakRestraint(mod)`: 3.0 furniture / chains, 0.1 no cuffs, else
  material) -> reason 24 "managed to break free!", RemoveCuffs, EnterWait, MakeRunAway; else reason 7 silent, struggle
  pose. Quiet: warned -> TrainForDiscipline 0.25 / TrainPose 0.5. After pose_threshold: praise 7 (love interest) / 1.
- Crime faction (A 9398-9470), SetCombatStatus (A 18441), Set/UnSetCombatPackageOverride (A 755 / 770), TryAttackRival
  (A 9982), PushMeAway (A 9054), TripAndFall(ByLeash) (A 9068-9090).

## 5. The lines she starts (A 7236, 12086-12735; D 143-759)

Every line is `akRef.Say(topic, akRef, false)` on a `DOM02TopicAnswer*` topic of quest DOM02Topic; the engine chooses the
INFO by her factions (DOMMood*, DOMTrain*, DOMTrait*, DOMFacet*, DOMIsRespectful, DOMPromised, the player's sex, the
globals DOM_OppositeSexTopics / DOM_SameSexTopics). Nothing is set right before Say except DOMIsRespectful (through
`IsNotRespectful`). Timers: per actor `is_dialogue_blocked_for` (topic 10 ticks, answer 1, weather 20), shared
counters in seconds (topic 10, answer 1, weather 20), DOM_Dialogue.OnUpdate every second.
- CanAnswer (A 12116): answer counter 0, NPC, 3D, actorType 0, answerToggle, not gagged, not passed out. CanTalk (A 12143):
  + local and shared topic counters, not in dialogue. CanMakeSound (A 12154): topicsToggle ... (slap sounds only).
- ChooseTopic (A 12173): friend victim -> friend topic; rival victim -> rival topic; whipped and WillTalkUnderPain -> pain
  topic; > 400 from the player, !WillTalkSpontaneously, WillNotTalk -> nothing; !WillTalkAboutFeelingsOrEmotions ->
  `mind.ChooseTopic()` (the mood's ChooseComment<mood>); else GetMainEmotion -> Submission / Fear / Humiliation / Angry /
  Resignation / Respect.
- ChooseComment<mood> thresholds of IsNotRespectful: Angry 0.4, Defiant 0.6, Afraid 0.6, Terror 0.7, Scared 0.6, Ashamed
  0.6, Proud 0.4, Sad 0.6, Crushed 0.4, Shocked 0.7, Broken 0.8, Loyal 0.9, Happy / Fine 0.9 (say nothing), Love 0.95,
  Charmed 0.9, Depressed 0.9, Insecure 0.95, Jealous 0.95; Idle / SwingWeapon / Collide 0.5 (engine IDLE / SWMW / ACAC
  stub INFOs call them).
- ChooseAnswer<x>: Sorry 0.6, Bad 0.3, Hello / Goodbye 0.5, No 0.4 (+ negative nod), Yes 0.6 (+ positive nod), Thanks 0.6,
  What 0.4, Value 0.5, Strip 0.4, New / Kept promise 0.6, Failed promise 0.4; Help, Attack, Orgasm, Aroused, Touch*: no
  respectful variant.
- ChoosePainTopic (25 %, < 800, subject by Toughness), ChooseFriendTopic / ChooseRivalTopic (DOMActorFriendIsVictim /
  DOMActorRivalIsVictim rank, removed after), ChooseWeatherTopic (naked, weather class 1..3, < 1000), ChooseYellPain
  (DOMSlapMoanSound / DOMSlapGaggedSound).

## 6. Salute, pricing, marks, kiss, friendship (A 10190-17414)

- Salute (A 17186): kneel pose `kneelPose` (ZapLickFeet) / attention (ZapKneelDisplay) / salute (IdleHandsBehindBack);
  tied: only a kneeling pose, with DOMTiedUpSalute; WillObey(13,-36,5); held as pose 10 when kneelPoseOn, else the idle for
  4 s; TrainRespect + Humiliation (kneel) / Submission; kink 12 / 13; DOM04.NotifyStartSalute; "Salute" event. DoSalute
  (A 13838): DOMActionKneeling 1..4 while it lasts, EndSalute after 10 * anim_speed_sec.
- DoDisplay (A 13944): WillObey(15,-36,22); ChooseAnswerValue; display pose 102; `mind.StartPricing` (value, notification,
  DOM04.NotifyEndPricing, "PriceInspection").
- Marks / brand (A 15350-15700): status tattoo (section DoMStatus, area Body, by training status) and forehead brand
  (DOMMarks, Face) through SlaveTats + JContainers; factions DOMActorHasTatsMarks / DOMActorHasTatsBrand; Anim_Brand =
  JSON scene DOMBranding; praise 8, kinks 61 / 62, DOM04.NotifyBrand, "Branded".
- Kiss (I 1783, A 17296-17414): kinds Forced / Dominant / Short / Side / Long / Love (weights 50 .. 400); WillObey(35,-5,0)
  with choose_not = `RandomFloat()*weight > effect`; refusal: ChooseAnswerNo, reason 35; yes: notification by state,
  TrainSubmission, the JSON scene, kink 30 bonus, "unwilling" / OK lines, the abuser's praise 44 + kink 104, Deceiver
  skill, DOM04 end-of-kiss memory, "Kissed". Arousal steps: sex layer.
- Friendship (A 10636-10985): GetFriendship = personality check + gang + relationship + faction, times type / race /
  status, x(1 - n/50); a friend if `x >= friend_threshold` and `RandomFloat() <= x`, in a free slot (max
  MaxNumberOfFriends non-family); both sides, relationship rank 1; checked at assignment and periodically within 2000.

## 7. Factions and globals the dialogue reads (written by this part)

DOMActionWaiting / Following / Fleeing / Tied / Posing / Masturbating / OnDuty / Sweeping / Working / Guard / Travel /
Jailed / Punishing / InContainer / Kneeling, DOMFollowMode / WaitMode / JailMode / WorkMode / TravelMode, DOMIdleNotAllowed,
DOMHasRestrains, DOMFailedToPose, DOMPlayerEnemyFaction, DOMNoCleanCrimeFaction, DOMSlaveHasTrainer, DOMTraineeCount,
DOMSlaverHasCamp, DOMToBeSacrificed, DOMActorHasTatsMarks / Brand, DOMIsRespectful (via the mind), DOMActorFriendIsVictim /
DOMActorRivalIsVictim (read and cleared). No globals are written by DOM_Actor.

## 8. DoM bugs seen (fixed in the port, each commented "DoM bug, fixed" at the site): PORT-NOTES-actor.md lists them.
