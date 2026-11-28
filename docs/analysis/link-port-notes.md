# Link notes - one memory store, the mind's diary notifications

Integration of the mind's second half (MindInteract / MindLife / Interactions / Animator) with the diary
(Diary*.cpp). Copy: `work\DiaryOfMineNG_wt_link`. Nothing was run in game.

Build: `BUILD OK build\windows\x64\releasedbg\ChainsOfDominion.dll 3710976 bytes, MD5 4464CA615FAB77DF9CF2405053A1261E`
(full rebuild of every src\*.cpp; 16 warnings, all in lib\ - CommonLibSSE-NG / SKSE-Menu-Framework - 0 in project
files). `python -I tools\check_handlers.py`: 1358 handlers, 0 misses. Duplicate scan over every Shim::On / Quiet
(direct, wrapper lambdas, name loops): 1418 registrations, 1418 distinct, 0 handled twice. DLL scanned for user /
machine / path strings (ASCII + UTF-16): none.

## 1. The memory store: the diary's is kept

Kept: `Diary::detail::Memory` (DiaryState.h), saved in `'DIAR'` v1 (layout unchanged, version unchanged).
Removed: the mind's copy (`memory_*` fields of MindLife.inl, `memory_capture_time` of MindState.h, their co-save
fields in `'MIND'`).

Why the diary's:
- It is the only store anything reads: every notification writes it, the book / pages / ledger read it, it holds
  the composed texts. The mind's arrays had no C++ caller at all (only the Papyrus natives).
- Its lifetime is the one DoM's memories effectively had: DoM cleared the alias arrays at AfterAssign but restored a
  re-captured NPC's memories through DOM_Generator.SetMemories (JSON export) - the diary keeps them per FormID across
  a release, drops them at death, and its "enslaved me again" path (NotifyNewCapture) depends on that. The mind's
  arrays died with the mind at release.
- Both were serialised; the algorithms were the same port of M 2994-3287 with partly different bug fixes - the
  union of the fixes is in the kept store (see 3).

The view (Mind = thin wrapper):
- `src\DiaryState.h`: public store API in `Diary::detail`: `MemoryOf(FormID, create)`, `StoreNewMemory`,
  `MergeMemories`, `FreeSomeMemory`, `FreeSomeNotSoImportantMemory`, `FreeSomeMoreImportantMemory`,
  `CollapseMemory`, `ResetTextMemories`, `ResetAllMemories`, `ClearMemories`, `LastMemoryIsCat`.
- `src\Diary.cpp` 703-920: the store moved from the anonymous namespace into `detail` (+ the new reset / clear /
  last-cat functions); 2290-2330: the `DOM_Mind.get:memory_abuse_*` property getters (time, category, mood, level,
  ntimes, ncat, location, type, reason, txt) as DoM's 128-entry arrays, answered from the store (None for an actor
  with neither memory nor mind). bool[] getters (respectful, flag) stay unhandled, as before.
- `src\MindLife.cpp` 26-108: every `Mind::*Memory*` member forwards to the store by `ref` (same names, so the shim
  generator still maps the DOM_Mind natives to them).
- `src\MindCore.cpp` 244-247: AfterAssign's `memory_capture_time` (M 655) sets the store's `capture_time`.
- `src\MindShims.cpp`: the ten `get:memory_abuse_*` lines removed (now in Diary.cpp).
- `src\Mind.cpp` 1256-1340, Save/Load: `'MIND'` **v3** = v2 without the memory fields and without
  `memory_capture_time`. v1 and v2 still load (the old fields are read into throw-away locals, `MemoriesV2`), any
  version above 3 is skipped with a warning. A save written by the merged-but-not-linked build (MIND v2) loads.
- **For the hand merge into the main tree**: `tools\gen_mind_shims.py` (mind2 version) lists the ten
  `memory_abuse_*` fields in `ARRAY_FIELDS` - remove them there, or a regenerated MindShims.cpp will not compile
  (the fields are gone) and the natives would be handled twice.

## 2. Diary notifications hooked (file:line -> DoM line)

All with DoM's arguments; the interaction ones only when the aggressor is the player, as DoM's
`akAbuser == PlayerRef` (another captive's mind is never the player, so DoM's "no aggressor mind" branch is the
same test). `DiaryActor()` passes the mind's actor, never the player's own mind (no player-as-slave writes).

| Call | Port site | DoM |
|---|---|---|
| NotifyEndPricing(value, true) | MindInteract.cpp 98 (StartPricing) | M 19952 |
| NotifyEndComforted(type, broken > 0) | MindInteract.cpp 200 (StartComfortingWith) | M 20374 |
| NotifyEndComforted(type, false) | MindInteract.cpp 161 (refused comfort, see 3.4) | M 20374 |
| NotifyEndFlatter(type, broken) | MindInteract.cpp 292 | M 20478 |
| NotifyEndInsult(type, broken) | MindInteract.cpp 458 | M 20665 |
| NotifyStartThreat(reason, success) | MindInteract.cpp 496 | M 20713 |
| NotifyEndChat("personality", success) | MindInteract.cpp 616 | M 20840 |
| NotifyEndChat("feelings", success) | MindInteract.cpp 681 | M 20928 |
| NotifyEndScold(reason, broken) | MindInteract.cpp 710 | M 20959 |
| NotifyEndPraise(type, reason, !broken) | MindInteract.cpp 747 | M 21002 |
| NotifyEndPunishment(whipping_type / current_punishment_type, reason, strokes) | MindInteract.cpp 1039 (TrainAfterPunished) | M 21441 / 21445 |
| NotifyKeptPromise(oath) | MindInteract.cpp 1661-1669 (set_promise_kept, now out of line; MindState.h decl) | M 17408 |
| NotifyStartPromise(oath) | MindInteract.cpp 1691 (StartPromising, new promise believed) | M 17483 |
| NotifyDrunk("drunk", level, passed out) | MindLife.cpp 129 (set_drunk_level > 2) | M 11767 |
| NotifyAddicted / NotifyDrugged -> NotifyDrugged(..., addicted) | MindLife.cpp 203 / 206 (IngestNarcotic) | M 11898 / 11901 |
| NotifyChangeCombat (only on a change) | MindLife.cpp 775 (set_should_fight_for_player) | M 16372 |
| NotifyRespect -> NotifyOrder(25) | MindLife.cpp 789 / 791 (set_should_be_respectful) | M 16397 / 16399 |
| NotifyWalkOnFour -> NotifyOrder(33) | MindLife.cpp 804 / 806 (set_should_walk_on_four) | M 16440 / 16442 |
| NotifySilent -> NotifyOrder(24) | MindLife.cpp 825 / 832 (Set / UnsetShouldBeSilent) | M 16484 / 16490 |
| NotifyOrgasmControl -> NotifyOrder(26) | MindLife.cpp 852 / 854 (set_should_be_noorgasm) | M 16523 / 16525 |
| NotifyTeasingKink -> NotifyKink(1) | MindLife.cpp 1224 (RegisterEffectKink, chance crosses 30) | M 18381 |
| NotifyAcquiredKink -> NotifyKink(2) | MindLife.cpp 1233 | M 18390 |
| NotifyDiscoverKink -> NotifyKink(0) | MindLife.cpp 1258 (DiscoverHiddenKink) | M 18418 |

Already hooked before (unchanged): NotifyChangeMood (MindCore 116, M 301), NotifyTrainingStatusUpdate (MindCore 1359,
M 17056), NotifyStrip (MindCore 2666 / 2681, M 20058 / 19977), and Captivity's capture / release / behaviour / gag /
blindfold calls.

Reverse check (diary notes "without a caller yet"): every one this code now has a place for is called - punishment,
scold, praise, chat, insult, flatter, comfort, threat, promise start / kept, combat, kinks, drunk / drugged /
addicted, silent / respect / walk on four / orgasm control, pricing (the mind's StartPricing).

Still without a caller (their DoM site is not ported):
- next block (sex / bathing): NotifyOrgasm (M 9698, 9701, 9744, 10857-10884; A 14372, 17576), NotifyLostVirginity
  (M 10891-10907), NotifyEndSex (M 11038), NotifyBathing (M 20129-20268);
- DOM_Actor parts not ported here: NotifyEquipCollar / NotifyEquipPlugAnal / Vaginal (A 4280 / 4331 / 4350,
  CheckBoundedArms - the device port), NotifyBrand (A 15412 / 15444, Interact_Mark / Brand), NotifyStartSalute
  (A 17222 / 17255), NotifyEndKiss / NotifyEndCheck (A 17305 / 17406 / 17425 / 17591), NotifyEndPricing(0, false)
  (A 13948, DoDisplay), NotifyFriendship (A 10715 / 10781), NotifyIsRecruited (M 674, slavers).
Grep of every DOM04. call in DOM_Mind.psc / DOM_Actor.psc: nothing else.

## 3. Bugs fixed (commented at the site)

1. DoM: ResetAllMemories (M 3191) and ClearMemories (M 2838) kept memory_abuse_ncat - HasMemory stayed true and the
   "first time" memories (shock / broken / in love) were never written again. Diary.cpp ResetAllMemories.
2. DoM: MergeMemories looped `idx < entries - 1` (M 3044-3058) - the newest memory never merged (the mind agent had
   fixed it in its copy; now in the kept store). Diary.cpp MergeMemories.
3. DoM: CollapseMemory returned for a single memory (M 3203) - now removes it (mind agent's fix, now in the kept store).
4. Port decision, not a DoM text: the mind's fix of "doesn't want to be comforted" (M 20329) returns early; DoM went on
   and wrote the comfort into the diary. The refused comfort is now written as a failed comfort (MindInteract.cpp 161).
5. StoreNewMemory refuses a category outside 0..127 (DoM indexed memory_abuse_ncat[cat] out of range).
The diary's and the mind's earlier fixes (ntimes on collapse, `idx > 1`, NotifyTeasing / Acquired / Addicted
categories, threat success) are unchanged.

## 4. Files touched

`src\DiaryState.h`, `src\Diary.h` (comment), `src\Diary.cpp`, `src\MindLife.inl`, `src\MindLife.cpp`,
`src\MindInteract.cpp`, `src\MindState.h`, `src\MindCore.cpp`, `src\Mind.cpp`, `src\Mind.h` (comments),
`src\MindShims.cpp`. Nothing in lib, data, xmake.lua or tools.

## 5. Risks

1. Respect / silent / orgasm-control orders write a memory on every set, also when the value does not change (DoM
   does the same; identical repeats merge into "n times").
2. The interaction notifications fire only for the player as aggressor; a follower / another slave punishing writes
   nothing (as DoM).
3. Mind setters reached from Papyrus shims (set:should_be_respectful ...) now call into the diary from the VM thread,
   like the diary's own DOM_Diary.Notify* handlers already did; the diary is not locked.
4. 'MIND' v3: an older build skips the record (version unknown) - new game only, as agreed. 'DIAR' is still v1.
5. gen_mind_shims.py in the main tree must drop the memory_abuse_* ARRAY_FIELDS before the next regeneration (see 1).
6. A kink discovered at the capture itself (CheckAndRegisterKink 97 in Mind::OnCaptured runs before Diary::OnCaptured)
   lands before the capture memory in the diary.
