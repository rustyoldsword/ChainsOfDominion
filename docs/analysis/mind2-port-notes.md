# Mind part 2 - notes for the merge

Diary of Mine 8.5.6f `DOM_Mind`, second half (interactions, praise and punishments, train after event, promises,
kinks, memories, drinking, combat and health, life style orders, poses by personality, weather, player skills) plus
the DOM_Actor / DOM_Keys / DOM_Interactor / DOM_Core / DOM_Animator entry points that drive it. Contract:
`docs-mind2-contract.md`. Not here: arousal / orgasm / sex / OStim / bathing (next block), the diary (other agent).

Build: `BUILD OK build\windows\x64\releasedbg\ChainsOfDominion.dll 3100672 bytes, MD5 BA98D26BA68B3929D320E57B0583AE71`,
0 warnings from project files (every touched .cpp recompiled). `python -I tools\check_handlers.py`: 1266 handlers,
0 misses (1019 before). `gen_mind_shims.py`: 1011 DOM_Mind handlers (824 before), 9 quiet, 48 left (all sex /
arousal / OStim / bathing / virginity, plus the two bool[] memory getters). DLL scanned for user / machine / path
strings (ASCII + UTF-16): none. Nothing was run in game.

## Files (merge by hand; the main tree has the diary changes in the same files since this copy was made)

New: `src\MindInteract.cpp` + `src\MindInteract.inl`, `src\MindLife.cpp` + `src\MindLife.inl`, `src\Animator.cpp/.h`,
`src\Interactions.cpp/.h`, `docs-mind2-contract.md`, this file.

Changed (all LF):
- `src\MindState.h`: `#include "MindInteract.inl"` / `"MindLife.inl"` after MindTraining.inl inside `struct Mind`; the
  comments of the former stand-ins (HandleAlcohol/Promise/PunishmentOnUpdate, HandleShouldHaveFought, MakeSober,
  ComputePersonalityIndex, CheckAndRegisterKink, TrainAfterShock) now name their new files.
- `src\MindCore.cpp`: those eight stand-in bodies removed (main has them unchanged - delete them there too);
  `OnUpdate` calls `aa_HandleWeatherOnUpdate()` after `HandleWalkingOnUpdate()`.
- `src\Mind.cpp`: `#include "Animator.h"`; `UpdateCombatStrength` stand-in removed; player_* skill functions answer from
  the player's mind; `core_TrainSkill` (all six skills) replaces the body of `core_TrainSkillDeceiver`; new
  `core_GetPersuader/Depraver/Slaver/DeceiverModifier`, `core_GetTrainingSpeed`, `core_text`, `core_GetJSON*ReasonIndexByName`,
  `core_GetJSONNumberOfPraisingReasons`, `core_GetJSONPraising{TrainingCheck,ArousalModifier,TrainingValues,TrainingStats}ByIndex`,
  free `SkillModifier` / `TrainSkill`; `aa_Anim_CoverSelf/Shamed/Shocked` play the pose of DoM's list; new `aa_PlayIdle`,
  `aa_IdleEvent`, `aa_PushMeAway`, `aa_SetUnconscious`, `aa_TripAndFall`, `aa_SetCombatPackageOverride`; co-save
  `'MIND'` v2 (`FieldsV2` after the v1 fields of each mind, then the player's six skills; v1 still loads);
  `Revert` resets the player's mind; `OnCaptured` adopts the kinks of the profile and runs DOM_PlayerAlias.HasCaptured.
- `src\Mind.h`: `SkillModifier`, `TrainSkill`; Save comment v2.
- `src\MindShims.cpp`: regenerated (keep the generator's output, not a hand merge).
- `tools\gen_mind_shims.py`: reads the two new .inl; array parameters / returns as vectors; Faction / Form parameters;
  DOM_Actor / DOM_Mind script-object parameters (`ScriptActor`, `Other`); array property getters (`ARRAY_FIELDS`);
  MigrateCounters / MigrateHEXACO / ResetActorRef quiet.
- `src\Personality.cpp/.h`: public `AllowKink`, `GetHidden/KnownKinksNumber`, `GetHidden/KnownKink`,
  `GetRaceSexMultiplier`, `GetActorPrice` (after `GetNumberOfKinks`).
- `src\Clothes.cpp/.h`: `EquipNow(actor, anim, why)` (the plain equip pass of the current orders).
- `src\legacy\Actions.cpp`: `#include "../Interactions.h"`; routes DOMDoAbuseMenu 0/2-7 and DOMDoBeRespectful /
  DOMDoBeSilent / DOMDoFightForMe / DOMDoWalkOnFour (inserted before the `CODRelease` route); the seven Treat tooltips.
  Main added the DOMDoStatusMenu diary routes in the same table - keep both.
- `src\main.cpp`: `#include "Animator.h"`, `"Interactions.h"`; `Animator::Tick()` after `Mind::Tick()`;
  `Animator::OnGame()` + `Interactions::OnGame()` after `Mind::OnGame()`; `Animator::Install()` +
  `Interactions::Install()` after `Mind::Install()`; `Interactions::Define()` after `Mind::Define()`.

Diary hooks for the merge: DoM's DOM04 calls dropped here (the diary agent can hook them): NotifyEndPricing (M 19952),
NotifyEndComforted (20374), NotifyEndFlatter (20478), NotifyEndInsult (20665), NotifyStartThreat (20713), NotifyEndChat
(20840 / 20928), NotifyEndScold (20959), NotifyEndPraise (21002), NotifyEndPunishment (21441 / 21445), NotifyKeptPromise
(17408), NotifyStartPromise (17483), NotifyDrunk (11767), NotifyAddicted / NotifyDrugged (11898 / 11901),
NotifyTeasingKink / NotifyAcquiredKink / NotifyDiscoverKink (18381 / 18390 / 18418), NotifyRespect (16397 / 16399),
NotifyWalkOnFour (16440 / 16442), NotifySilent (16484 / 16490), NotifyOrgasmControl (16523 / 16525), NotifyChangeCombat
(16372). The memory storage (StoreNewMemory & co.) is in MindLife.cpp: if the diary keeps its own, keep one.

## What is ported (DoM lines in every comment)

- **Interactions** (M 19938-21212): StartPricing, StartComfortingWith (guilt, insult, threat, pain, care; rape / sex only
  their bookkeeping), GetBestFlatter, StartFlatteringWith, GetMinimalTraining, GetBestInsult, StartInsultingWith,
  StartInsultCrying, StartThreatening, StartChattingPersonality, StartChattingFeelings, StartScolding, StartPraising,
  StartPunishing(ByIndex), EndPunishing; the aggressor's skill / praise / kink tail of each (another captive's mind, else
  DOM_Core's TrainSkill).
- **Train after event** (21212-21757): TrainAfterPunished, TrainAfterScold, TrainAfterPraise (JSON check, stats and
  values of PraisingReasons.json), TrainAfterShock, TrainForWeather, the verbose before/after trace.
- **Punishments** (17609-17654, 15935): pain punishment by hits - the first hit starts the whipping, strokes counted by
  weapon (whip: leather / WeapTypeWhip keywords, slap: unarmed, cane: wood), the whipping ends one tick after the last
  stroke (HandlePunishmentOnUpdate) and trains; DOM_Actor.OnHit (A 1791), HandleHealthOnHit, HitIsHostile,
  HandleAlarmOnHit, IsAllowedToPunish (C 3274), StartSlapping.
- **Reasons** (18631-19853): every getter / counter / remover the core did not need (punishment and praise).
- **Promises** (17393-17609) with the DOMPromised rank (1 freedom .. 6 sacrificed) the dialogue reads; HandlePromiseOnUpdate.
- **Kinks** (17654-18464): slots from the capture profile, CheckAndRegisterKink (now live: ~40 call sites), effects,
  teasing, acquiring, discovering, restrained kinks, Save/Restore known kinks, RestoreHiddenKinks.
- **Memories** (2838-3287): the 128-entry store and its merge / free / collapse logic (texts: the diary).
- **Drinking** (11741-12128): drunk levels with traits, narcotics, alcohol absorption and elimination by game time.
- **Combat & health** (15933-16331): HandleShouldHaveFought, train after (failed) combat, combat actor values,
  UpdateCombatStrength(ToPlayerLevel) (setting UpdateCombatStrength, off by default), health helpers, UpdateIsFighting
  from DOM_Actor.OnCombatStateChanged, CheckIsFighting, DOMFailedToFight.
- **Life style** (16331-16894): fight for the player (DOMShouldFightForPlayer, DOMActionFighting, dunPrisonerFaction,
  teammate when following), respectful, walk on four, silent, no-orgasm order, IsRespectfulWritings; the clothing setters
  forward to Clothes; DOM_Actor (Un)SetShouldBeRespectful / (Un)SetShouldWalkOnFour with their refusals.
- **Poses by personality** (18464-18631, C 4833-5044) and DOM_Animator.GetPoseFromArray: cover self / shamed / shocked
  pick their pose of Animations.json by the personality index.
- **JSON pair animations** (Animator.cpp): the punishment types choke / public humiliation / slap face / slap boobs /
  spank and the praise types (pat head / cheek, hold chin, grope ass, kisses) play their scenes (both actors at the
  slave's spot, angles and timers of the file, x anim_speed_sec); a held slave only for a bounded variant.
- **Player skills**: the player's own mind (DOM_PlayerAlias.actor_mind) trains enforcer .. deceiver x PlayerSkillsSpeed,
  answers every Get*Modifier (DOM_Core, DOM_PlayerAlias), writes the DOMSkill* ranks of the player (Capture's Predator
  roll reads them), shows DoM's skill milestone lines (PlayerSkillsMessageToggle); HasCaptured on every new capture.
- **Entry points**: DOM_Actor StartPunishing / Interact_Punish / StartPunishingWithTag / StartPunishingByActor /
  EndPunishing / StartWhipping / EndWhipping / StartSlapping / HandlePunishmentOnHit / StartPraising / Interact_Praise /
  StartScolding / StartThreatening / StartComfortingWith / StartFlattering(With) / StartInsulting(With) / StartPromising /
  Alter_Pain / (Un)SetShouldBeRespectful / (Un)SetShouldWalkOnFour / CorrectBehaviour / GetBehaviourString / Modifier /
  (Un)SetAsVictim / HandleWeatherOnUpdate / Anim_CoverSelf / Anim_Shamed / Anim_Shocked / Anim_Stagger / OnHit /
  OnCombatStateChanged; DOM_Keys DOMDoFlatter / DOMDoInsult / DOMDoPraise / DOMDoPraisingTell / DOMDoScold /
  DOMDoBeRespectful / DOMDoBeSilent / DOMDoFightForMe / DOMDoWalkOnFour; DOM_Interactor Interact_Punish / Interact_Praise
  / Interact_PunishWithTag (captive targets); DOM_Core DOMInfoNPCTraits1-4 / Feelings1-4 / Mods1-2 / Traits(Mod|Adjust)
  / Training(Mod|Adjust) (captives), SetAsVictim / UnsetAsVictim, IsAllowedToPunish, GetTrainingSpeed, Get*Modifier,
  TrainSkill*; DOM_PlayerAlias Get*Modifier / GetSkill* / TrainSkill*.
- **Panel**: Treat tab punish / threaten / insult / praise / comfort / flatter / promise and Nature tab respectful /
  silent / fight for me, Orders tab walk on all fours run natively (no reason / type wheel: DoM's defaults).

## DoM bugs fixed (each commented "DoM bug, fixed" at the site)

1. TrainAfterScold `if reason != "no reason"` (M 21508): int against string, always true - now `reason > 0`.
2. TrainAfterPraise computed `multiplier` (anger, MOD_SumAll, 0.1 in shock) and never used it (M 21561-21566): applied.
3. TrainAfterPraise `RandomFloat() < xcheck` (M 21599) and `RandomFloat() < respect_training` (M 21619): 0-1 vs 0-100.
4. TrainAfterShock reduced the chats with the praise weight `wz` (M 21687) but divided by `wy`.
5. StartComfortingWith: "doesn't want to be comforted" (M 20329) set broken = 0 and comforted all the same - now refuses.
6. The whipping that ends on the update (M 17626) left DOM_Actor's is_whipped / is_slapped / is_caned / pain_giver set.
7. HandleAlcoholOnUpdate's time step `last_time - time` (M 12078 / 12099) was 0: no drunkenness ever before the
   4-hour sober-up - the step is the game time since the last update.
8. EraseMemory cleared number_of_soldslaves twice, never number_of_rapedslaves (M 9840-9841).
9. SetHidden/KnownKinksFromFactions `kink > 1` (M 17825 ...) dropped kink 1 (as fixed in the generator in part 1).
10. DOM_Animator IsPose* loops `while i < 0` (N 2403 ...): never searched their lists - CheckRestrainedKinks searches them.
11. ComputePersonalityIndex `x_hex > 34.0 || x_hex < 66.0` (M 18531) always true: no sum personality ever.
12. GetPoseFromArray scaled the 29 personality indices by nmax/20 (N 1190): all above 19 got the last pose.
13. MergeMemories stopped one entry early (M 3044); CollapseMemory did not move memory_abuse_ntimes and could not remove
    a single memory; StoreNewMemory `idx > 1` (M 3234) never merged the second memory into the first.
14. DOM_Actor.OnCombatStateChanged `if akTarget != akRef` (A 3724): UpdateIsFighting never ran.
15. CorrectBehaviour "not walking on four" re-noted reason 30 "being a bad worker" (A 13607) - now 32.
16. Animations.json events with trailing blanks ("DoMLeitoBendOver2  " in DOMButtSlap) - names trimmed.
17. prehit_health started at 100 for everyone (A 3790): the first hit on a slave above 100 health was not counted.
18. getActorPrice counted a missing training faction as -2 (G 8383-8396) - as 0.

## Deviations (and why)

1. **Mind logic first, animation after**: DoM ran EndPunishing between the second and third scene of Interact_Punish and
   waited for each scene (Utility.Wait); here the mind's outcome is computed at once and the scenes play from the main
   ticker (Animator::Tick). A new tell / praise / punishment is refused while the slave's scene still plays
   (SingleTellToggle), as DoM's interact_is_busy did.
2. **Trainers are not ported**: whipping_by_trainer is always false, so every whipping ends on the update.
3. **The player's mind has neutral traits** (50): DoM generated a personality for the player; here nothing is written
   to the player's trait factions. Its skills start at 0 (DoM's DOM_Core.__skill_* import from settings: not ported).
4. **Panel defaults**: punish = DefaultPunishmentType ("pain": the whipping waits for your strokes), reason = her next
   reason; praise = DefaultPraiseType; threaten = her next reason or "didnt obey"; comfort = care; flatter / insult =
   GetBestFlatter / GetBestInsult; promise = renew, else freedom.
5. **Pair animation placement**: the partner is moved onto the slave's spot and heading (SetPosition / SetAngle) and
   movement-locked; no position markers, vehicles, heel removal or scaling. A held slave returns to her Captivity pose.
6. **Array property getters** return copies (a script writing into the returned array changes only its copy).
7. **DOM_Mind.StartUndressing** called by content returns the mind's answer only; the strip itself stays with Clothes'
   Interact_Strip.
8. HandleShouldHaveFought does not ask Papyrus IsAlarmed (combat only); IsAlarmed of DOM_Actor.HandleAlarmOnHit is the
   DOMPlayerEnemyFaction test, as DoM.

## Not ported (logged or "not ported yet")

Sex / rape / arousal / orgasm / OStim / bathing (next block: comfort "rape" / "sex", punish "rape", the shower on
water hits); trainers, trainees, friends, rivals, witnesses (TrainFriends, TrainWitnesses, SetTraineesToFight);
SlaveTats marks of the punishment types (TryApplyChoke / Spank / Slap / SlapBoobs); DOM_Actor drink orders
(OrderDrink*, potions: the panel "Drink this" stays grey) - the mind's IngestAlcohol / IngestNarcotic are ported and
answer content calls; pose display / pricing pose (DoDisplay); dialogue lines the alias starts (ChooseAnswer* /
ChooseTopic / ChoosePainTopic, logged with VerboseMode); the chats of an NPC without a mind (DOMInfoNPC*Adjust);
SetMinRelationShip; RegisterNewMemory's mod event; the hug animation; the reason / type wheels of the panel.

## Log lines that prove it in game (`ChainsOfDominion.log`)

- data load: `animator: 129 animation(s) read from Animations.json`, `interactions: 8 punishment type(s), N praise type(s)`.
- load: `mind: N mind(s) loaded (record v2); player skills enforcer ...`.
- capture: the player's Predator line in the HUD (skill milestone) and `mind: ... has a mind ...`.
- scold / threaten / praise / flatter / insult: `mind: <Name> <id> scolded for '<reason>' (reason N) in mood <m> -> sorry|defiant`,
  `... threatened for ...`, `... praised (<type>) for ...`, `... flattered with ...`, `... insulted with ...`.
- whip a slave (player hits her outside combat): `mind: ... punishment 'pain' for '<reason>' (reason N) started in mood ...`,
  then ~2 updates after the last stroke `mind: ... punishment 'pain' for '<reason>' ended (strokes K) - mood ..., submission ... fear ... respect ...`.
- JSON punishments / praise: `animator: scene DOMPunishChoke started on <id> (2 scene(s), slave animated, partner animated)` and `animator: scene ... ended`.
- promises: `mind: ... promised 'freedom' -> believes it (DOMPromised 1)`; later `... no longer believes the promise of ...`.
- orders: `mind: ... respectful order: true`, `... walk on all fours order: true`, `... fights for the player: true`.
- kinks: `mind: ... acquired the kink '...'`, `... discovered the kink '...'`; drinking: `mind: ... drinks alcohol ...`.

## Risks for the first test

1. Hitting a captive now starts a pain punishment (DoM does): any stroke by the player outside combat, or by a follower /
   slave when fHitToggle / sHitToggle (both on by default). The whipping ends ActorUpdateTimer x 2-3 after the last hit.
2. Pair animations move the player onto the slave's spot and lock the NPC's movement for the scene; if an event is
   missing (Pandora not run for DoM's animations) the actors just stand for the timers.
3. The fight-for-player order writes DOMActionFighting, dunPrisonerFaction and the teammate bit; Captivity's release
   restores the AI values, but check that a released former fighter is no longer a teammate.
4. Kinks are live now: CheckAndRegisterKink runs from ~40 sites; teasing / discovery lines appear in the HUD
   (MessageLevel settings).
5. Drinking now really makes slaves drunk (bug 7): drunk idles (IdleDrunkStart) and trip-and-fall pushes.
6. PlayerSkillsSpeed is read as the factor itself (schema default 1.0); a value set in the menu above 10 would be x100.
7. 'MIND' v2: a save made with this build cannot be read by an older build (new game only, as agreed).
