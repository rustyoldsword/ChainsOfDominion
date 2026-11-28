# Port notes - DOM_Actor's states, loops, escapes and lines (with the DOM_Animator / DOM_Interactor / DOM_Dialogue parts)

Copy: `work\DiaryOfMineNG_wt_actor`. Contract: `docs-actor-contract.md`. Nothing was run in game. Build: DLL MD5 in the
final report; `check_handlers.py` 0 misses, 0 natives handled twice.

## Files

New (this module, `CoD::ActorAlias`):
- `src\ActorAlias.h` - public API (states for the mind and the panel, escapes, comments, panel orders).
- `src\ActorInternal.h` - shared by the Actor*.cpp files (State enum, Slave struct, helpers).
- `src\ActorState.cpp` - per-captive state, co-save record `ACTR` v1, the Captivity extension (the behaviour setter's
  veto / leave / enter / held / combat hooks), the two loops (OnUpdate every ActorUpdateTimer s, OnUpdateGameTime every
  0.04-0.1 + modesty*0.01 game h, both from the main ticker), the alias events.
- `src\ActorBehaviours.cpp` - the 24 DoM states Captivity did not own, Enter* wrappers, Do* pose orders, work / sweep /
  jail finders, trainer and trainees, DOM_Keys orders, panel orders.
- `src\ActorEscapes.cpp` - runaway, gang escape, call for help, escape, struggle ladder, trip, crime faction,
  SetCombatStatus, rival attack.
- `src\ActorComments.cpp` - DOM_Dialogue (all 61 natives) and the ChooseComment* / ChooseAnswer* / ChooseTopic / pain /
  friend / rival / weather / yell lines of DOM_Actor: voiced `Say` of DoM's topics with DoM's timers.
- `src\ActorExtras.cpp` - salute, pricing display, marks / brand, kiss check, friendship, look at me / turn around / come
  here, the order bus (OnOrder*, RegisterForOrder, DoOrder), names and titles, DOM_Animator pose getters.
- `src\ActorMisc.cpp` - property accessors, plain idles, notifications, tie-up entry points with a pose, sacrifice, state
  hooks, DOM_Interactor queries.
- `tools\unhandled.py` - per script, the natives without a handler (parsing shared with check_handlers.py; computed names
  through std::format are counted, other computed names only listed as candidates).
- `docs-actor-contract.md`, `PORT-NOTES-actor.md`.

Changed (merge by hand, 3-way; each change is small):
- `tools\check_handlers.py` - parsing moved into `handler_sites()` / `load_*()` for unhandled.py; new patterns (table rows
  with any field, `std::string("Prefix") + row.field [+ "Suffix"]`, wrappers over tables, `for (const char* x : array)`,
  non-consuming loop matches); natives counted 4931 (accessors only as get:/set:, as Shim.cpp looks them up); new check
  **TWICE** (a native registered twice - Shim::On silently replaced the first handler); `.inl` files read.
- `src\Registry.h` / `src\Registry.cpp` - `Behaviour` gets 10 values at the end (Masturbate, Sweep, Jail, Guard, Travel,
  OnDuty, FollowOther, RunAway, Furniture, Training) and their names. Saved as uint8 in PERS: older saves never carry them.
- `src\Captivity.h` / `src\Captivity.cpp` - `struct Extension` + `SetExtension()`; in `SetBehaviour`: the veto (refused
  change, one log line), the leave hook before `EndBehaviour`, `held` also asks the extension, the default branch first
  offers the state to `enter`, the teammate reset became the `combat` hook (SetCombatStatus). No other line changed.
- `src\Mind.cpp` - the actor_alias stubs now call ActorAlias: aa_canMove (+ CanMove), aa_canRunAway, aa_is_running_away,
  aa_is_trainer, aa_IsStruggling, aa_is_behaviour_pose, aa_GetCurrentTrainer, aa_GetMyRival, aa_Anim_IdleReset,
  aa_Anim_PleaseStop, aa_TryCallForHelp, aa_TryRunAway / Gang (now bool), aa_TurnOffCrimeFaction, aa_UnregisterPose,
  aa_ChooseComment, aa_ChooseAnswer; include ActorAlias.h.
- `src\MindState.h` - aa_TryRunAway / aa_TryRunAwayGang return bool; five comments. `gen_mind_shims.py` still reproduces
  MindShims.cpp byte for byte.
- `src\MindMoods.cpp` - MakeRunAway / MakeRunAwayGang return what TryRunAway answers (DoM M 6795 / 6822), the two
  "not ported" deviations removed.
- `src\Interactions.cpp` - aa_CorrectBehaviour: a running-away slave hit by her owner follows again (B::RunAway counts as
  waiting, A 13480).
- `src\legacy\Actions.cpp` - 9 routes (DOMDoUpkeeping 1-3, DOMDoPoseMenu, DOMSexyPoseMenu, DOMDoStatusMenu 7 = labour and
  jail, DOMDoTrainingMenu 4 / 7, CODMark, CODBrand); the mark / brand buttons point at CODMark / CODBrand; include.
- `src\legacy\Slave.cpp` - the panel's behaviour string is the DoM state name for the new states.
- `src\main.cpp` - include, Define (after Interactions), Install, OnGame, Tick, Save / Revert / Load `ACTR`.

## What is ported (DoM lines)

- States (A 18554-22145): wait_in_bag, on_duty (+clean, work, restrained, overseer), follow_trainer, follow_target,
  running_away, pose, masturbate (pose side), restrained_in_furniture, pose_in_furniture, clean_house, work, guard,
  travel, jail_stand / sandbox / restrained / travel, punishing, fetch_trainee, punish_trainee; their faction ranks, the
  switches (canMove / canIdle / canFight), markers, the update and game-time bodies, the reload re-apply.
- The setter rules (A 18171): on duty refuses all but do_nothing / wait_in_bag; passed out or in a scene refuses;
  CanResetBehaviour; SetCombatStatus after every change (fight-for-player teammate per state).
- Tied / chained / restrained (Captivity's): their game-time struggle ladder (A 19831, 19990, 20144) with breaking free.
- Enter* (A 6078-7096, 18804-18840, 22207-22272), Do* (A 13722-14180), DoEntertain (A 13796), DoFavor (A 13862),
  EnterJailByMode / Travel (A 6094 / 6139), SetCamp / SetTravelMode (A 11481 / 6344), the trainer system (A 10994-11950,
  22150-22200: set / separate / promote / demote / list / gather / secure / pose / dance / display / scold / whip).
- Work (A 21899-23290): MineOreScript veins, ResourceFurnitureScript blocks, flora, trees, busy places, ore production;
  cleaning (A 22673-22800): references by type, delete / container / keep, MoveToMyEditorLocation, the pick-up pose.
- Escapes (A 9501-9810), help (A 9620), struggle (A 13454-13760), trips (A 383, 9054-9090), crime faction (A 9398-9470),
  rival attack (A 9982).
- Lines (A 7236, 12086-12735, D 143-759): all ChooseComment* / ChooseAnswer*, the spontaneous topic, pain, friend, rival,
  weather, yell sounds, CanTalk / CanAnswer / CanMakeSound, the three shared counters, ResetDialogue; DOM_Dialogue's 61
  natives. Interactions' existing `m.aa_ChooseAnswer(...)` calls now speak.
- Salute (A 13838, 17186-17283), display / pricing (A 13944, M 19940), marks / brand (A 15402-15463), kiss check (I 1783,
  A 17296-17414, non-arousal part), friendship creation and clearing (A 10636-10985), look at me / turn around / come here
  (I 1728-1780), the order bus (A 2314-3640) as direct calls, names / titles, sacrifice (A 3860 / 3876).
- DOM_Animator (AN 1166-2595): 52 pose getters (+ 37 NPC variants), the 10 Is*Pose tests, the six *AnimationByIndex,
  struggle / enter / exit / exterior transforms, masturbation lists, GetFurniturePose, GetRandomGSPose, LockActor /
  ReleaseActor / ClearActor (other mods call ReleaseActor).
- DOM_Interactor: names / pronouns, GetBehaviour / SetBehaviour, CheckRunningAway, ActorIsInCity, HasTraining,
  IsDevoted(NPC), IsBrokenNPC, IsScaredToObeyNPC, TrainNb, SendAnimation, PlayIdleReset, CanAnimateActor, Interact_Kiss,
  Interact_LookAtMe / TurnAround / ComeHere / Display.

## DoM bugs fixed (each commented "DoM bug, fixed: <what DoM did>" with the source line)

1. A 1694: the dialogue timers, regeneration, weather and spontaneous topics ran only when `!mind.is_player_slave` - a
   player's captive never spoke on her own and her timers never ran down. ActorState.cpp
2. A 3744: OnSit logged the furniture's name before the None check. ActorState.cpp
3. A 7001: following her trainer, she ignored a target that was set. ActorBehaviours.cpp
4. A 18804: EnterOnDuty* set the title and told so before the on-duty refusal.
5. A 6235: EnterGuardMsg set the title before the state change whose EndBehaviour cleared it.
6. A 6143-6161 / 6094-6136: the jail menu's three cuffed choices became stand / sandbox / restrained, cuffs taken off.
7. A 6108: EnterJailRestrained got `true` as its enter pose and no cuffs.
8. A 19046: on_duty_work read the name of a None workplace and never looked for one.
9. A 19088-19099: on_duty_work kept the pickaxe and the changed hold-weapons order.
10. A 18936: on_duty_clean's break called a refused EnterWaitSandbox.
11. A 22745: CleanMess did nothing unless the behaviour was clean_house (on duty cleaning never cleaned).
12. A 19199: the overseer's `RandomInt(1,4) == 0` never held - never scolded.
13. A 22064: `isOreProduced(...) == 16` on a bool - nothing was ever produced.
14. A 22789-22841: greed rolls with RandomInt() (0..100) as if 0..1.
15. A 22996: a slave without DOMWaitMode searched work in a radius of 0.
16. A 22962 / 23062: Flora / TreeObject casts without None check.
17. A 23304: the last jail search looked at Misc items (no prisoner marker possible).
18. E 2007-2013: EquipPick's loop never ended when she already had a tool.
19. A 20268 / 20426: furniture poseId overwritten by StartPose.
20. A 14505: a refusal in a city fell through to masturbating anyway.
21. A 14433: EnterMasturbateStanding tested the laying range.
22. A 6971: EnterPoseInFurniture without None check.
23. A 13796: "exercise" and "sexy" missing for slaves (present for strangers).
24. A 12155: the "Slave topics" toggle only silenced slap sounds; it now silences her comments.
25. M 9493-9529: IsNotRespectful left DOMIsRespectful at 1 when she did not have to be respectful - the plain lines,
    which want 0, never matched (fixed at the call site, Respectful() in ActorComments.cpp).
26. A 12185 / 12245: WillTalkUnderPain rolled twice.
27. D 740: the shared weather counter was increased (+=) instead of set.
28. D 171: the weather counter capped with the topic delay.
29. A 12095: one slave's ResetDialogue zeroed everyone's shared counters.
30. A 9404 / 9585 / 9588: a slave with no crime faction never raised an alarm; the witness test only logged.
31. A 13712 (and 13671 / 13694): the trainer's mind used without None check.
32. A 9678: two help messages back to back for a gagged immobile slave.
33. A 9737-9749: "charges you" told before the anger test; aggression left at 1.
34. A 9068: the leash trip pushed nobody.
35. A 9534 / 9577: TryRunAway answered true and started the friends' escape when the setter refused the runaway.
36. A 9633: the help throttle collapsed to every second call with MOD_Anxiety < 0.1.
37. A 20314: restrained_in_furniture went on with its update after breaking free.
38. A 17250: salutePoseOn never read (the kneel switch decided for every salute).
39. A 10580: the friendship race check compared actorType with the other's race.
40. A 10354: a removed friend's strength and type stayed in the slot.
41. A 15402-15463: marks / brand told, praised and kinked without SlaveTats or on a creature.
42. AN 2013: the cleaning default differed between slave and stranger.
43. AN 1627: the armbinder aroused pose read the yoke list.
44. AN 1790: the head-down default was a chair idle for a slave.
45. AN 2397-2595: every Is*Pose looped `while i < 0` and answered false.
46. AN 2353: GetLastAnimation's second actor measured the first actor's list.
47. A 12036 / 11970: RestartBehaviour / SpecialReset re-ran StartBehaviour without EndBehaviour (doubled side effects).

## Deviations (and why)

- Escape: DoM dropped the slave silently (`ReleaseOrDelete(false)`); here Captivity::Release runs (AI values back, diary
  release line, "Released" event).
- The latent `Wait()`s (help sequence, ExitOnDuty, salute end) are `Later()` steps in the ticker; the 1 s waits before a
  stop-posing message and the furniture sit polling are dropped (the next tick checks again).
- Workplace: the nearest free one (DoM took the first of PO3's array order). The broom is not given (DoM's `broom01`
  property is empty in the plugin). Cooking / crafting (modes 3, 6) have no finder in DoM either.
- Marks / brand: SlaveTats' `simple_add_tattoo` / `simple_remove_tattoo` (DoM's own JSON sections), no glow colour.
- Masturbate: the poses go round the band's list; the climb by arousal, climax and moans are the sex layer's.
- Kiss: the effect is `GetDegradedEffect` for every kind; oral / sensual / vaginal / arousal steps are the sex layer's.
- Friendship: family types (lover, spouse ...) and the gang / faction terms are not derived; only friends of type 0.
- The panel has no sub-wheel: pose = cute, sexy pose = submissive, attention = kneel, masturbation = DoM's "random".
- The order bus: OnOrder<X> and RegisterForOrder call the C++ directly (DoM's `sendDOMOrders` off); 65 orders.
- punish_trainee: a stroke is Interactions::Punish every second update (DoM called OnHit with the trainer's weapon).
- wait_at_leash_point (legacy leash point, set by nothing in 8.5.6f): WaitAtLeashPoint = EnterWait.

## Not ported (tools\unhandled.py after the port)

DOM_Actor 550 of 1150 (before 988): ~160 sex / bath / arousal / slap-tattoo (the other agent's), ~120 equip / clothes /
device natives that Clothes and Devices do natively through other entry points (EquipInventory*, Strip*, has_* of
clothes ...), 15 drinks (DrinkAlcohol, the potions), the rest: friendship internals and getters returning DOM_Actor script
objects (GetFriend, GetTrainer, GetMyRival ...) or arrays, old friends, TrainWitness / TrainForFriend events,
StartJSONAnimation / PlayDualAnimation (Animator's), the bag (DOMDoPutInBag*, DOM_BurlapSack), the legacy leash, the
JContainers tattoo maps, DoClear / ClearValues / SetProperties internals, abduction animations, hugs, Alter_* spells.
DOM_Animator 58 of 201 (before 201): the watchdog, free camera, heels, dual-animation primitives (Animator.cpp's scenes),
description / timer / angle arrays. DOM_Interactor 95 of 133 (before 125): 55 sex / bath, the Answer*ToSex / flatter /
insult answers for strangers, WillObey for strangers, follower poses. DOM_Dialogue 0 of 61.

## Log lines that prove it in game (ChainsOfDominion.log)

- start: `actor alias: 24 DoM states native (...), 0 required form(s) missing`
- every state: `actor alias: <name> <id> enters <state>`; refused: `captivity: <name> <id> <old> -> <new> refused (<why>)`
- `captivity: <name> <id> <old> -> <new> (<why>)` names the new behaviours (sweep, jail, running away, ...)
- escape: `actor alias: <name> <id> escaped`; help alarm: `actor alias: <name> raises the alarm for <faction>`
- friendship: `actor alias: <a> and <b> are friends (0.xx)`
- lines: with the setting VerboseTopics on, `dialogue: <name> says DOM02TopicAnswer<...>`
- load: `actor alias: N captive state(s) loaded`; an unknown record version: `actor alias: co-save record version ...
  skipped`
- orders not native: `actor alias: order '<x>' for <name> is not native (...)`

## Risks for the first test

- Spoken lines now come from many places (every Interactions answer, the mood comments, the 25 % spontaneous topic every
  3 s when the counters allow): if she talks too much, VerboseTopics shows who says what; TopicsToggle silences comments.
- The on-duty veto also refuses the panel's follow / wait while she is on duty (as DoM); ExitOnDuty is the only way out.
- The veto calls `mind.IsPassedOut()`, which consumes DoM's one-shot drugged flag (DoM bug 12 of the comments contract).
- Pose markers and the chair furniture are placed references (PlaceAtMe) deleted on the next behaviour change; a crash
  between leaves one marker.
- Break-free and runaway now really happen (DoM's defaults: runaway, escape and call for help on): a captive left tied
  can get free, run, call guards and fight. Test with the settings first.
- Work scans references in up to 5x the radius once per game-time tick until a place is found; jail and cleaning scan
  1-3 radii. A slow cell with many references will show it.
- `Say` is queued as a Papyrus call; an actor that is not loaded or in a scene says nothing (no error).
- Co-save `ACTR` v1 is new: older saves load without it (states start empty).
