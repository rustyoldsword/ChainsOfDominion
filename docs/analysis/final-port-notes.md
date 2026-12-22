# Port notes: the last 106 natives (DOM_Actor 38, DOM_Generator 32, DOM_Interactor 35, DOM_Diary 1)

Copy: `work\DiaryOfMineNG_wt_final`. Build: `powershell -NoProfile -File tools\build.ps1` - BUILD OK,
`build\windows\x64\releasedbg\ChainsOfDominion.dll`, 7 447 040 bytes, MD5 74A27BDFECCD39179DDEE68870067D40. No errors;
the only warnings are in `lib\SKSE-Menu-Framework-3-API\SKSEMenuFramework.h` (C4099 / C5054), none in `src\`. The DLL
carries no private strings (searched: local paths, user and machine names, the project folder name).
`check_handlers`: 4931 handlers checked, 0 misses, 0 handled twice. `gen_mind_shims.py` reproduces `MindShims.cpp`
byte for byte. Nothing was run in game.

## Unhandled natives (tools\unhandled.py), before -> after

| Script | before | after |
|---|---|---|
| DOM_Actor | 38 | 0 |
| DOM_Interactor | 35 | 0 |
| DOM_Generator | 32 | 0 |
| DOM_Diary | 1 | 0 |
| **whole table (4931 natives)** | **106** | **0** |

No native of this block is `Shim::Quiet`: every one has a handler with code. `unhandled.py` already printed names
(`--names`); it was not changed.

## Files

New: `src\RestGrab.cpp` (grab / inspection, GetAnimEffect / GetAnimWeight, WillReceive*, DressUpNPC / UnDressNPC),
`src\ActorTraining.cpp` (sex and orgy training states, trainee pickers), `src\RestPersona.cpp` (personality files,
SetMemories, GetJournal1 / 2, Restore_Persona, hsh_home_cell, co-save record 'RHSH' v1), this file.

Changed (shared files, each change small):
- `src\Animator.cpp/.h`: `PlayScenes(slave, partner, key, bounded, {scene indices})` (DoM's PlayJSONAnimation(i)
  sequences that skip scenes) and `SceneCount(key)`; `Play` goes through the same start function.
- `src\Bathing.cpp/.h`: `InteractBathing` became `Wash(target, abuser, hose)`; new `InteractHose` (I 2573) and
  `InteractBathWith` (I 2723 / 2889: one actor washes the other); the DOM_Actor / DOM_Interactor bath natives.
- `src\Interactions.cpp`: a water-keyword hit on a slave starts the hose (A 1815-1829) instead of the "not ported" line.
- `src\Clothes.cpp/.h`: `DressNpc(actor, naked)` (export of the existing NPC dress pass).
- `src\Sex.cpp/.h`: `ArousalValue(actor)` (sync SexLab Aroused / OSL rank), `AnimWithCaptives` (export of AnimGroup).
- `src\RestInteractor.cpp`, `src\Rest.h`: `namespace CoD::Npc` - the NPC answers / obedience / facet training of
  DOM_Interactor, exported for RestGrab and Bathing; `Rest::ReadMemories`, `Rest::LoadHome`.
- `src\RestInternal.h`, `src\RestCore.cpp`, `src\main.cpp`: DefineGrab / DefinePersona, OnGame, the 'RHSH' record.
- `src\ActorInternal.h`, `src\ActorState.cpp`, `src\ActorBehaviours.cpp`: six new states (appended to the enum, names
  `sextraining`, `fetch_sextrainee`, `train_trainee`, `orgytraining`, `fetch_orgytrainees`, `orgy_trainees`), runtime
  fields `trainee2` / `trainee3`, the switch hooks; the punishing state now uses DoM's own picker (A 22287).
- `src\ActorExtras.cpp`: CreateFriendship calls `Diary::NotifyFriendship` with the dropped friends (A 10715 / 10781).
- `src\Diary.cpp/.h`, `src\RestDiary.cpp`: `Diary::NotifyFriendship` (D 1352) and its native.
- `src\RestGenerator.cpp`: NPC training (D*, TrainActorNPC, TrainMasters, TrainActor*OnHit, SetNPCDefault*,
  Alter_Training), Zombie_Persona, IsWillingToHaveSexWith.
- `src\CoreFamily.cpp/.h`: the willingness answer completed with G 8227-8370 and exported (`WillingToHaveSex`).
- `src\Personality.cpp/.h`: `ActorJsonFile`, `ReadPersonalityFromFile` (G 5110), `RestorePersonaNpc` (G 9085).
- `src\PersonalityData.cpp/.h`: `Writer` (JsonUtil.Set*Value + Save, other keys kept) and `AnyFloat` / `AnyInt`.
- `src\MindCore.cpp`, `src\MindState.h`: the training-from-factions block of SetPersonality moved into
  `Mind::LoadTrainingFromFactions()` (no change in what it does); SetPersonality now calls `Rest::ReadMemories` (M 1180).
- `src\ActorRoutes.cpp`: header comment only.

Not touched: `data\`, `lib\`, `xmake.lua`, `tools\`.

## What is ported (DoM lines)

- **Grab / body inspection** (I 1912 Interact_Grab, I 1319-1700, A 17416-17646; DOM_Keys K 5100 through CoreKeys):
  one native call decides every check in DoM's order (WillObeyForGrab with the scene's effect / weight, ChooseYes /
  ChooseNo, Receive sensual / breast / butt / oral / vaginal / virginity, kink 72, zero / aroused / orgasm / ok,
  CheckGrabEnd), then Animator plays the scenes DoM would have played (0, 2-6, 7 if virgin, 8/9/10, 11..n-1; 0, 1 on a
  refusal). Captive and NPC branches both ported; what the captive felt goes to the diary's check entry
  (NotifyEndCheck) and the "BodyInspection" event. Every step is also a native of its own (same code).
- **GetAnimEffect / GetAnimWeight** (I 321 / 364), **WillReceive*** (I 1334-1395), **DressUpNPC / UnDressNPC** (I 497 / 522).
- **Bathers** (I 2723 Interact_BathClient, I 2889 Interact_BathActor, I 1219 / 1264 WillObeyForBath*, I 1676 / 1688
  CheckBath*End, A 16852-16857): untie, hold both, water / shower / waterfall / tub, the captive's StartBathActor /
  StartBathClient or the NPC's facets, DOMBathingMode 3 / 4, soap, three timed steps (dirt -15 / -25 - perfectionism),
  the end checks and kinks, redress, wetness 1.0 / 0.7, drip off one timer later.
- **Hose** (I 2573 Interact_ShowerHose, A 16860, A 1815-1829 OnHit with MagicDamageWater): the self-bath sequence with
  "hose", DOMBathingMode 1; a refusal still wets and cleans (-40 naked / -20) and arouses.
- **Sex / orgy training of a captive trainer** (A 6288-6302, 11622, 20817-21310, 22231-22660): the six states with
  DoM's fetch / teleport after 5 updates, the round of masturbation / tying (PunishMasturbateToggle /
  PunishRestrainToggle), the scene (the trainee's rape punishment by her trainer; the orgy through AnimWithCaptives),
  the end when the trainer can animate again, TrainSexTrainer, kinks 102 / 103 / 105; the four pickers.
- **NPC training** (G 4767-4793, 7900-8035, 8472-8943, 9145): faction ranks, trainer caps, taskmaster bonus,
  TrainMasters' trait drift (not with StaticTraitsMode), the next-training answer.
- **IsWillingToHaveSexWith** (G 8076-8370): the whole decision tree (CoreFamily's partial copy completed; DOM_Keys'
  join-scene and the DOM_Generator native share it).
- **Personality files** (G 5728 WriteActorJSON, 5826 ReadActorJSON, 5937 WriteJSON, 6099 ReadJSON): DoM's file name
  in `StorageUtilData\Diary Of Mine\<player>\`, its key names and typed sections; NPC from the factions, captive from
  the mind, kinks, memories. Reading through Personality's JsonUtil emulation; numbers read type-tolerantly.
- **SetMemories** (G 6124, M 1180): at capture and on ReadJSON the file's capture memory and memories go into the
  diary's store. **GetJournal1 / 2** (G 5896 / 5914): the diary's split journal.
- **Restore_Persona / Zombie_Persona of an NPC** (G 9085 / 8944).
- **hsh_home_cell** (A 1916): the alias kept per captive (record 'RHSH' v1), DOMActorHasHSHCell, the "home / camp
  was <cell>" line through HSH's own script (only when the alias carries phhshPortableCellScript).
- **NotifyFriendship** (D 1352): memories 20 for both new friends, 21 for the dropped one.

## DoM bugs fixed (each commented "DoM bug, fixed" at the line)

1. I 2805 / 2862 and 2970 / 3027: Interact_BathClient (she washes the client) asked WillObeyForBathActor and ended with
   CheckBathActorEnd, Interact_BathActor (she is washed) the reverse - every answer, training, kink and diary line was
   the other bath's (Bathing.cpp).
2. I 1598 / 1606: the NPC lines of CheckGrabZero and CheckKissZero were swapped ("Kissing an unwilling" in a grab).
3. A 22295 and every loop of the four pickers: the int GetNextPunishmentReasonByIndex() was compared with the string
   "no reason" - always true, every trainee "had a reason".
4. G 8512-8517 TrainMasters: the taskmaster's deceiver skill was read from / written to the trainer with the trainer's
   criminality (a None trainer stopped the script; the taskmaster never learnt).
5. G 8159-8165 IsWillingToHaveSexWith: "will gladly do it with his spouse" / "seems very excited ... family member"
   returned 0 (no).
6. G 5697-5700 SetJSONDateValueFromFaction: months and years added as days (now x30 / x360, the mind's units).
7. G 6135 SetMemories: `is_unique && !readJSONForSpawned` - the spawned setting was never read.
8. G 5902 / 5920 GetJournal1 / 2: `akMind.akRef` read after a None test of akMind.

## Deviations

- Grab and bath: the checks are decided at the start (as the kiss port does); their lines and diary entries come
  before the scene ends. The bath's steps run on its own timer (8 s + perfectionism), not on the scenes' timers.
- Grab: gags and handheld items stay on; a player follower is not set waiting; the scene is always centred on the target.
- Bath: the player is never undressed / dressed by it (DoM ran its NPC undress on the player, which replaces the
  outfit); a running-away captive is not caught first; "under water" = swimming (no PO3 IsActorUnderwater).
- ReadJSON of a captive: the file's training goes through the factions (the larger of faction and file, as DoM's
  GetTrainingFloat) and the mind reloads them; the file's display name / title / gender and player relationship are
  not applied (Personality's own JSON read logs the relationship, as before).
- NotifyFriendship: the friendship type is 0 (the friendships this port creates are all type 0).
- The training round's masturbation uses the panel order (the player as the one who ordered it).
- DOM_Generator.Alter_Training on a captive goes to the mind's TrainAll (DoM's fragment calls DOM_Actor's own).
- The orgy's second / third trainee are runtime only: after a load the trainer goes back to choosing.

## Quiet natives

None added. (No native of this block serves player-as-slave only.)

## Log lines (ChainsOfDominion.log)

- `grab: <name> <id> inspected (<key>) by <abuser> - bonus <x>, nothing|ok|aroused|orgasm` / `grab: ... refused the <key> inspection`
- `bathing: <name> <id> bathes|is bathed by <other> (DOMBathWater|DOMBathTub, soap <b>, <n> scene(s), dirt <d>)`,
  `bathing: <name> <id> gave a bath to|was bathed by <other> (dirt <d>)`, `bathing: ... refused to bath|be bathed by ...`,
  `bathing: <name> <id> washes (hose, ...)`, `bathing: ... refused the hose and got wet anyway (dirt <d>)`
- `animator: scene <key> started on <id> (<n> scene(s), ...)`
- `training: <name> <id> trains <trainee> <id>[ in an orgy] (<tag>)`, `training: <id> is no captive - ...`
- `rest: NPC training of <name> <id> (<days> day(s), type <t>): ... -> next <n>`
- `persona: <name> <id> written to <file> (<n> memories)`, `persona: ... (not a captive) written to <file>`,
  `persona: ... could NOT be written to <file>`, `persona: ... read again from <file>`,
  `persona: ... memories read from <file> (<n> memories)`, `persona: ... has a Home Sweet Home cell (alias <n> of <quest>)`
- `diary: <name> <id> remembers #<i> (category 20|21): ...` (friendship)

## Risks for the first test

1. Water spells now hose the player's slaves (and whipped captives): wet, cleaner, aroused, a strip answer. Before
   this block such a hit did nothing.
2. Captives with an existing per-NPC file get its memories at capture; a file whose memory_capture_ntimes is 1 or more
   makes the diary treat the capture as a recapture (DoM's behaviour).
3. WriteActorJSON writes through the game's file system: under MO2 the file lands in overwrite (or the mod that already
   has it). A display name with characters Windows refuses in file names cannot be written (logged, nothing else).
4. Sex training ends when the trainer can animate again after the scene; if the rape punishment starts no scene
   (no framework), the state ends on the next update (DoM's own end test).
5. The punishing trainer now picks trainees with DoM's random loops instead of the simplified pick.
6. IsWillingToHaveSexWith now answers strangers by their traits (some refuse) where the partial copy accepted.
7. The scenes of DOMGrab* / DOMBathWater / DOMBathTub depend on Animations.json; missing scene indices are skipped,
   an unknown key plays nothing (the checks still run).
8. Papyrus calls by name not run: DOM_Dialogue.ChooseTouch*/ChooseArousedAnswer for NPCs. phhshPortableCellScript.GetNameCellRef /
   IsInDoorCell are called only when the HSH script has them (Home Sweet Home NG does not; see core-port-notes "HSH bridge").
