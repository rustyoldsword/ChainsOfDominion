# Port notes - the diary (DOM_Diary / DOM_DiaryBook / DOM_DiaryReadableBook / DOM_Core info lines)

Contract: `docs-diary-contract.md`. Built in the private copy `work\DiaryOfMineNG_wt_diary`; nothing in the main tree,
no mod folder, never run in game.

## Files
| File | Change |
|---|---|
| `src\Diary.h` | new: the public diary API (notifications, books, info lines, life cycle) |
| `src\DiaryState.h` | new, internal: memories, ledger, tables, helpers shared by the three cpps |
| `src\Diary.cpp` | new: state, tables (Descriptions / PunishmentTypes / PraisingTypes JSON, type-tolerant, never throws), memory store (StoreNewMemory, merge / free), all memory notifications, ledger updates, the books, the message-box pages, co-save `DIAR` v1, shim handlers |
| `src\DiaryText.cpp` | new: every SetTextSlave* text (4003-7775), capture / presentation / journal texts, the 20 ledger paragraphs (2353-3545) |
| `src\DiaryInfo.cpp` | new: DOM_Core GetMood, DOMMoodMessage, DOMStatsMessage, DOMFeelingsVerboseMessage, DOMTraitsVerboseMessage and their NPC / Actor variants |
| `src\main.cpp` | Define / Install / OnGame / OnPostLoad / Tick / Save / Load / Revert of the diary; record `DIAR` read (old saves without it load: diaries start empty) |
| `src\Captivity.cpp` | 7 calls: `Diary::OnCaptured` after the mind is made (Enslave), `NotifyIsCaptured` (Inform), `NotifyChangeBehaviour` (SetBehaviour), `NotifyRelease` + `OnReleased` (Release, also on death), `NotifyEquipGag` / `NotifyEquipBlindfold` |
| `src\MindCore.cpp` | **for the hand merge** - 4 one-line calls at the mind's existing stand-ins + `#include "Diary.h"`: line 114 `Diary::NotifyChangeMood(akRef)` (set_mood), 1355 `Diary::NotifyTrainingStatusUpdate(akRef, training_status)` (UpdateTrainingStatus), 2678 `Diary::NotifyStrip(akRef, "strip", broken)` (StartUndressingImpl), 2693 `Diary::NotifyStrip(akRef, "rip-off", true)` (StartUndressingForcedImpl) |
| `src\Personality.h/.cpp` | read accessors appended: `OriginName`, `ActorJournal` (GetActorJournal / GetActorDescription 7378-7445), `RaceIndexOf`, `RaceSexMultiplier` (GetRaceSexMultiplier 4115, for the slave price) |
| `src\legacy\Actions.cpp` | the panel's "Read more" buttons routed: DOMDoStatusMenu 0..3 -> `Diary::ShowTraits / ShowFeelings / ShowMood / ShowStatus` |

`Diary*.cpp` read the mind through `MindState.h` (`Mind::Find`, then only getters: GetMoodIndex, training_status,
is_slave, IsDevoted, IsAshamed, mood, should_be_respectful, IsBrainwashed, IsNotRespectfullyWriting, HEXACO_Traits,
is_player_slave, actor_owner*, should_fight_for_player, Chance*, TRAINING_Counter, promiseOath / promiseTimer /
promise_kept, virgin_status_*, drunk_level, arousal_factor_, is_love_interest, GetTrainingStatusName). If the
parallel mind port renames one of them, only these reads need adjusting.

## Ported (DoM lines)
- Memory store per captive (M 2838-3260): StoreNewMemory, MergeMemories, FreeSomeNotSoImportant / MoreImportant,
  CollapseMemory, HasMemory; kept per actor FormID across release (a re-captured NPC writes "decided to enslave me
  again!", NotifyNewCapture 1583), forgotten at death.
- Notifications 874-2345: capture (NotifyCapture + Circumstances1/2 from the capture kind), IsCaptured, Release,
  ReleaseRansom, ChangeBehaviour (tied / chained / restrained / caged, pose, work), ChangeMood (ashamed, broken,
  in love, shock), TrainingStatusUpdate, Strip, EquipGag / Blindfold / Collar / Plug, Brand, ChangeCombat,
  EndPunishment, EndScold, EndPraise, EndChat, EndInsult, EndFlatter, EndComforted, StartThreat, StartPromise,
  KeptPromise, kinks, drunk / drugged / addicted, silent / respect / walk on four / orgasm control, EndSex, Orgasm,
  LostVirginity, StartSalute, EndCheck, EndKiss, EndPricing, Bathing - as C++ functions (Diary.h) and as handlers of the
  DOM_Diary natives.
- All memory texts (SetTextSlaveAbuse dispatch 3574 and every SetTextSlave*), the capture text, presentation,
  journal 1/2, ThisIsInteresting, GetMoodSlaveText, GetOwner*, Title/Start texts.
- The ledger: all 20 paragraphs (first / last capture, totals, training, behaviour, moods, value with DoM's price
  formula, locations, origins, sexual record, punishment, praise, chat, slavers, home, ransom, sold, release, maids,
  combat) and NotifyLoadGame's seeding from captives.
- The books, natively (see "Deviations"): reading a slave's diary (DOM_DiaryBook.OnRead) shows its composed diary in
  the engine's book menu; reading the ledger shows the ledger. CheckDiaryByIndex (on load), SetAsMyDiary, CloseDiary.
- OpenDiary: the message-box pages with DoM's own message and its 8 buttons and page arithmetic.
- DOM_Core: DOMOpenDiary / DOMOpenNPCDiary / DOMOpenPlayerDiary, GetMood, Mood / Stats / FeelingsVerbose /
  TraitsVerbose messages (DOM, NPC and Actor variants), the dialogue and wheel wrappers; DOM_Util.SendMessage /
  SendMessage2 / FindSplitPoint (the info dialogue fragments print with them - before this port they printed nothing);
  DOM_Keys.DOMDOMood / DOMDoStatus / DOMDoOpenDiary; DOM_PlayerAlias.RetrieveDiaries / MoveLedger.
- The ledger is given to the player once (PlayerLedgerToggle), the "Open diary" spell and power by HasDiarySpell /
  HasDiaryPower.
- Panel: Read more -> Personality / Feelings / Mood / Full status work.

## DoM bugs fixed (each commented "DoM bug, fixed" at the line)
1. CollapseMemory (M 3149) moved every memory array except ntimes: later memories carried a neighbour's repeat count.
2. StoreNewMemory (M 3184) `if idx > 1`: a repeat of the first memory never merged.
3. StartTextSlaveAbuse 4097/4158: GetDifferenceTimeString(prev_time, time) - a negative span, every memory began
   "Immediately after".
4. GetTimeIndex 2479 returns 25 while the lists have 25 entries: anything older than 3000 days was "I can't remember when".
5. TitleTextSlaveAbuse 4233: a respectful title ignored has_comma ("by , Master."); callers wrote double spaces.
6. GetMoodSlaveText 7768: defiant / crushed texts started with a space (double space everywhere).
7. GetOwnerHaveVerb 3919: "is" / "are" instead of "has" / "have" for another owner.
8. SetTextSlavePose 5591: `txt = ...` overwrote the opening just written.
9. SetTextSlaveMasturbate 5512 and SetTextSlaveBathing 7233: StringUtil.AsOrd of a number text is its character
   code - always "standing up" / always "really filthy". The number is read.
10. SetTextSlavePlug 7736: "insert anal into my ass"; its repeat texts were the blindfold's.
11. NotifyEquipPlugVaginal 1321 stored the reason "anal".
12. NotifyTeasingKink / NotifyAcquiredKink 2083/2101 stored category 41 (discover) and NotifyAddicted 2325 category 36
    (drugged) - the teasing / acquired / addicted texts never showed. They store 42, 43, 37 now.
13. NotifyMoodShock 932 was never called: the first shock is written from NotifyChangeMood now.
14. NotifyStartThreat 2155 stored IsDevoted as the threat's success.
15. NotifyEndChat 1924 wrote the chat into the ledger's praise fields; NotifyEndInsult / Flatter / Comforted stored the
    reason where the ledger text expected the act ("I useless Lydia").
16. SetTextPlayerFirstCapture 2380 / LastCapture 2498: the mood was told only when unknown; LastCapture used the first
    capture's gender and place and "she" for a man.
17. SetTextPlayerTotalCapture 2532: the one slave was named from the last capture (maybe gone).
18. SetTextSlavesRelease 3400: a male first slave was "not planning on freeing <player's pronoun>"; TextSlavesRelease 3383
    showed the chat text before any capture.
19. SetTextSlavesRansom 3501: the one-slave family sentence was never added; the many-slaves list was added with nobody in it.
20. SetTextSlavesSexualAbuse 3179-3199: the single act's parts were joined wrongly (anal tested twice).
21. SetTextSlavesCombat 3119: two sentences without a space; SetTextSlavesValue 2916: a lone extra ".".
22. UpdatePlayerText 693: the last capture went to DiaryParagraph16, which the ledger book does not show; its "Latest
    report" showed the last slave mood text.
23. The DiaryParagraph property list binds paragraphs 81 and 86 to the same refs as 80 and 85 (B4C5EC, B4C5F1 twice;
    the aliases use B4C5ED / B4C5F2): two memories were never shown. The book is composed directly now.
24. UpdateSlaveText 736: with more than twice as many memories as paragraphs the step was (nent - npar) / npar - the book
    stopped half-way and jumped to the last memory. Memories are sampled evenly.
25. The slave book text (A0D466) carried stray counters "32", "64", "96", "128" between paragraphs.
26. Initialize 155: the journal fallback assigned the ledger (not needed: forms come from the table).
27. SetTextSlaveFriendship / LostFriendship 6325/6364: relation word by the writer's sex; the friend spoke with the
    writer's own pronoun.
28. SetTextSlavePraise 6463 / SetTextSlaveChat 6555: `mood == 10` (neutral) where the comment and the text mean angry (2).
29. SetTextSlaveCapture 4017: before the slave was told, "I was so unknown mood / empty minded".
30. SetTextSlaveScold 4528: "next time there will be consequences" ran into the next sentence.
31. SetTextSlaveSex 4908-4918 and SetTextSlaveTied 5265: sentences joined without a full stop.
32. DOMFeelingsVerboseMessage 6594: "It feels like have been feeling"; DOMStatsMessage 6083: ".." after the chat line;
    DOMMoodMessage 5916: "someone ..." in lower case at a sentence start.
33. Texts with typos or garbled words written correctly (one comment per function): "ot seems", "mentionning", "echange",
    "hopping", "This a the reward", "one of his slaver", "told  me", " 's service", "pay attentation", "up for sell",
    "so please", "cought", "went to me", "single square each of skin", "to collared / gagged / blindfolded three times",
    "proceeded to  blinded", "be walk like a dog", "Sheggorath", "unbreable", "happenned", "stupidely",
    "could see anything", "managed to tamed", "I recognized just have", "definetely", "Afterall", "emotionnal",
    "each others", "worse monster", "hurted", "Apparently" without a space, "praised mebecause".

## Deviations
- **The book**: DoM renamed 140 base objects (alias text replacement), tapped Escape and re-opened a hidden phantom
  book. Here the diary text is composed and shown with the engine's book menu directly
  (`BookMenu::OpenMenu_Impl`, CommonLib's relocation 50122/51053, with our text): the cover's book menu is closed
  first (hide message), the composed one opens on the next tick. No 128-paragraph limit, no stale alias text. A text
  over 60000 characters is cut at a paragraph (BSString limit).
- **The pages** keep DoM's mechanism (base object name of DiaryMessageText + `Message.Show` with its 8 buttons); the
  next page is shown by the tick, never from the callback.
- GameTimeToString: "the 17th of Last Seed, 4E 201" instead of the engine's "MM/DD/YYYY HH:MM", counted from the
  calendar's current day.
- The short (non-verbose) personality / feelings messages are not ported; their callers get the verbose ones
  (DialoguesUseVerboseMessage / WheelsUseVerboseMessage no longer choose).
- Kinks: DOM_Mind's hidden / known kink slots are read from the registry ranks DOMHiddenKink0..7 / DOMKnownKink0..7.
- The slave's behaviour index for the ledger is mapped from the registry behaviour (tied 39, follow 7, wait 6,
  sandbox 5, pose 12, work 36, caged 38, fleeing 10, bagged 3, chained 15, restrained 17).
- Memories stay with the actor after a release (DoM's lived in the alias); a dead captive's memories are dropped.
- NotifyStrip / NotifyBrand read city / dungeon from the location's keywords (DOM_Actor.is_in_city / is_in_dungeon
  are not ported).
- RegisterNewMemory's external "DiaryUpdate" mod event is dropped (as every SendExternalEvent* of the port).

## Not ported
- Slaver diaries (diaryXArray, CheckDiaryXByIndex, NotifyIsRecruited, NotifyNewRecruit book handling) - slavers are
  not ported; the recruit texts (SetTextSlaverRecruit / NewRecruit) are, for category 39.
- The player-as-slave journal (DiaryJournalPlayer, MoveJournal, the is_player_actor branches) - owner's decision.
- Callers of these notifications (the API in Diary.h and the DOM_Diary native handlers exist, the texts are ported):
  punishment, scold, praise, chat, insult, flatter, comfort, threat, promise start / kept (the mind's
  `set_promise_kept`, MindState.h 529, is the stand-in for NotifyKeptPromise), combat (`should_fight_for_player`
  setter, M 16372), sex / rape / orgasm / virginity / orgasm control, kinks, drunk / drugged / addicted, bathing (the
  dirt level is not ported: a bath is told as of a clean slave), salute, check, kiss, pricing, silent / respect / walk
  on four, collar, plugs, brand. Friendship, jail, sweep and masturbate have texts but no notification entry (their
  behaviours and the friend system are not ported).
- DOMMoodMessage: arousal state (IsAroused), the punishment / praise reason lines (belong to the punishment port).
- DOMFeelingsVerboseMessage: kink / rival / friend / old friend lines and dirt.
- TraitsSlaveMessage: the training sensitivity part (DOM_Generator.GetModifiers / GetInverseModifiers).
- ActorStatsMessage: the counters of a free NPC (DOM_Generator.GetNPCTrainingCounters).
- DOMMoodInfo / DOMTrainingMessage / NPCTrainingMessage (debug spells), DOMInfoNPCTraits* / Feelings* / Mods*
  (dialogue that changes traits - mind / personality work).

## Log lines that prove it in game (ChainsOfDominion.log)
- start: `diary: 128 slave diaries for 128 slots, ledger bound, page message bound; tables: 23 moods, 28 training levels, 42 behaviours, N punishment / M praise types`
- new game: `diary: the player's ledger is in the player's inventory`
- capture: `diary: <name> <id> captured (<how>) - diary started: "On the ... I was ..."`
- first words: `diary: <name> <id> told she is a slave: "..."`
- every memory: `diary: <name> <id> remembers #<n> (category <c>): <text>`
- reading: `diary: the diary of <name> <id> is shown (<n> memories)` / `diary: the ledger is shown`
- load: `diary: <n> diaries loaded, ledger: <n> captures` and `diary: <n> captive diaries checked, <m> memories kept`

## Risks
1. `BookMenu::OpenMenu_Impl` with our own text: same relocation CommonLib uses, but our description (font tag,
   `[pagebreak]`, long text) was never shown this way in this load order. Fallback if it fails: the spell's pages.
2. The cover's book menu is closed with a UI hide message; if another mod blocks it, the diary is not shown
   (`diary: the book menu did not close in 3 s`).
3. The pages rely on alias text replacement of DiaryMessageText (the DOM04 alias has StoresText): if the engine keeps
   the stored text, every page shows the first text. Then the pages need a native message box instead.
4. `DOM_DiaryBook.OnRead` must reach the shim native for a book read from a container / inventory (persistent refs).
5. The mind is read through MindState.h while another agent changes it - a rename breaks the build, not the game.
6. Ledger and memories are in the co-save from now on (`DIAR` v1); a save of this build loaded by an older DLL simply
   drops them.
