# Diary of Mine 8.5.6f - diary contract (DOM_Diary, DOM_DiaryBook, DOM_DiaryReadableBook, DOM_Core info lines)

Sources (read-only): `mods\PAH Diary Of Mine\Scripts\Source\` - `DOM_Diary.psc` (7786 lines, quest DOM04 98EAFB),
`DOM_DiaryBook.psc`, `DOM_DiaryReadableBook.psc`, `DOM_Mind.psc` (memory store 2838-3260), `DOM_Core.psc` (3756-6900),
`DOM_PlayerAlias.psc` (diaries 129, 671-735, 771-820), `DOMMagicOpenDiary.psc`; records of `DiaryOfMine.esm`
(DOM04 aliases, the books, `DOMDiaryPageMessage`); `StorageUtilData\Diary Of Mine\Descriptions.json`,
`PunishmentTypes.json`, `PraisingTypes.json`, `KinkReasons.json`. Line numbers: DOM_Diary.psc unless named.

## 1. State

### Per captive - kept by DoM in DOM_Mind (2849-2990), not in DOM_Diary
| Field | Meaning |
|---|---|
| memory_origin_txt / description_txt / journal1_txt / journal2_txt | composed presentation, third-person description, journal split in two |
| memory_capture_time / mood / location / occupation / origin / type / txt | the capture: when, mood after "You're a slave now!", where, job text, place of origin, how ("overwhelmed", "caught off guard", ...), composed text |
| memory_capture_ntimes / rtimes / ftimes | times enslaved / recruited / freed |
| memory_entries + 11 arrays of 128 (time, category, mood, level, ntimes, respectful, flag, location, type, reason, txt) | the memories |
| memory_abuse_ncat[128] | count per category (HasMemory) |

Categories (M 2978): 0 salute, 1 punishment, 2 praise, 3 insult, 4 flatter, 5 comfort, 6 promise, 7 promise kept, 8 threat,
9 scold, 10 bathing, 11 rape, 12 sex, 13 check, 14 kiss, 15 masturbate, 16 pose, 17 combat, 18 tied, 19 pricing,
20 friendship, 21 lost friendship, 23 drunk, 24 silent, 25 respectful, 26 orgasm control, 27 orgasm, 28 ashamed, 29 shock,
30 broken, 31 in love, 32 chat, 33 walk on four, 36 drugged, 37 addicted, 38 enslaved again, 39 recruited again,
40 training status, 41-43 kink discovered / teased / acquired, 44 jail, 45 sweep, 46 work, 49 strip, 50 collar, 51 gag,
52 blindfold, 53 brand, 54/55 plug anal / vaginal, 60 virginity.

Store (M 3171 StoreNewMemory): a repeat of the last memory (same category, same type or kiss/check, same reason)
raises its ntimes and drops its text; full store (128) -> FreeSomeMemory 3002: MergeMemories, then
FreeSomeNotSoImportantMemory / FreeSomeMoreImportantMemory at levels 1, 12, 25, 60, 100. A text is composed when
the memory is stored and again whenever it was dropped (TextSlaveAbuse 3553).

### The player's ledger - DOM_Diary script variables (46-129)
first capture (txt, time, name, location, mood, gender, actor), last capture (same), totals (captures, female, male) and
cached summaries (total, origin, combat, mood, behaviour), release and ransom (txt, time, total, name, mood, gender,
actor), sex (txt, totals by kind, last partner), last punishment, last praise, last chat; training / value / location
texts are rebuilt on every read (ClearPlayerMemory 628). Toggles: playerDiaryToggle, slaveDiaryToggle,
slaverDiaryToggle, maxNumberOfParagraph (MCM, settings `PlayerDiaryToggle`, `SlaveDiaryToggle`, `SlaverDiaryToggle`,
`MaxNumberOfParagraph`).

## 2. Functions, callers

| DoM | Lines | Callers | What |
|---|---|---|---|
| Get{Place,Job,Employer,Trainer,Class}OfOriginName | 195-218 | DOM_Generator, the diary | origin faction rank -> generator name list (already in Personality.cpp) |
| GetOccupationOfOriginName | 220 | capture texts | "a Guard in Whiterun and a trainer in Archery" |
| GetDiary / GetDiaryX | 283 / 301 | DOM_Core.DOMOpenDiary | the book ref of a slave slot (diaryArray[DOM02 alias index]) / slaver slot |
| CheckDiaryByIndex / X | 309 / 360 | DOM_SlaveManager.UpdateActorArray 622, DOM_SlaverManager | the slot's book named "Diary of <name>", put in the captive's inventory; missing capture facts filled |
| CloseDiary | 411 | DOM_Actor.BeforeClear 1241 | book to DOMJeremyMarker, named "A Diary" |
| OpenDiary | 421 | DOM_DiaryBook.OpenRead <- DOM_Core.DOMOpenDiary <- DOMMagicOpenDiary (spell/power) | message box DOMDiaryPageMessage (Start, -10, -1, +1, +10, Last, End, Exit) paging through paragraphs; text via alias DiaryMessageText (base object name) |
| GetNextParagraph{Index,Text}{Player,Slave} | 455-627 | OpenDiary | page navigation; ledger: 20 pages; slave: presentation, journal 1, 2, capture, memories, traits, feelings, stats, mood |
| UpdatePlayerText / UpdateSlaveText | 669 / 696 | DOM_DiaryBook.UpdateText <- OnUpdateDiary | names of the base objects of the DOM04 alias refs (DiaryTitle ... DiaryParagraph0..127 ... DiaryLastEntry) = the book's `<Alias=...>` text |
| NotifyLoadGame | 811 | DOM_Core (load) | ledger re-owned by the player; ledger seeded from existing captives |
| Notify* (memories) | 874-2345 | DOM_Mind (54 calls), DOM_Actor (26), DOM_PlayerAlias, DOM_SlaveManager, DOM_Keys, DOM_PAH | store a memory + compose its text; ledger fields |
| Text*/SetText* (ledger) | 2353-3545 | GetNextParagraphTextPlayer, UpdatePlayerText | the 20 ledger paragraphs |
| GetDifferenceTimeString / GetElapsedTimeString / GetTimeIndex | 2407-2482 | texts, DOM_Core | "A day after" / "a week ago" (Descriptions.json timediffdescs / timedescs) |
| TextSlave* / SetTextSlave* | 3553-7762 | the memory notifications | the captive's first-person texts |
| GetOwner* | 3864-4001 | texts, DOM_Core (GetOwnerTitle, GetOwnerTitleIfRespectful) | the owner as the slave names it |
| ThisIsInteresting | 5992 | texts, DOM_Actor 17395 | one of 20 phrases |
| GetMoodSlaveText | 7764 | texts | "made me so <mood>" |

DOM_DiaryBook: OnRead 15 (first read: register the readable phantom book, send an update event; the event updates the
alias texts, taps Escape, waits 1 s and activates the phantom book DoMDiaryRefRead{Player,Slave,Slaver} whose text is
the `<Alias=...>` template), OpenRead 55, SetAsMyDiary 89 (owner None, "Diary of <name>" on ref and base, AddItem into the
container), UpdateText 121. DOM_DiaryReadableBook.OnContainerChanged 7: a phantom book taken by the player goes back to
the marker and the cover book to the player.

DOM_PlayerAlias: GetDiaryBook 129 (ledger, or the journal when the player is a slave), RetrieveDiaries 773 (ledger and
journal given once), MoveLedger 811 / MoveJournal 800 (toggle changed).

DOM_Core (the diary's last four paragraphs and the info dialogue): DOMOpenDiary 3756, DOMOpenNPCDiary 3777 (journal of a
free NPC), DOMOpenPlayerDiary 3787, GetMood 5391, DOMMoodMessage 5676 / NPCMoodMessage 5954 / ActorMoodMessage 5964,
DOMStatsMessage 6032 / NPCStatsMessage 6022 / ActorStatsMessage 6091 (+ DOMTrainingCounterMessage 5982),
DOMFeelingsVerboseMessage 6545 / NPCFeelingsVerboseMessage 6642 (+ GetFeelMessage 5557), DOMTraitsVerboseMessage 6708 /
NPCTraitsVerboseMessage 6719 (+ TraitsVerboseMessage 6740, GetTraitMessage 5588, TraitsSlaveMessage 6844),
DOMDialogue*/NPCDialogue*/DOMWheel*/NPCWheel* 4569-4655 (verbose or short by setting, shown by DOM_Util.SendMessage2).
Dialogue fragments DOMInfo*/DOMSlaveInfo* call these natives and print with DOM_Util.SendMessage2 (510: one box below
512 characters, else two, split at the sentence nearest the middle). DOM_Keys: DOMDoStatusMenu 1573 (0 traits, 1 feelings,
2 mood, 3 status), DOMDOMood 6410, DOMDoStatus 6401, DOMDoOpenDiary 6614.

## 3. What the player sees
- A new captive gets "Diary of <name>" in its inventory once told it is a slave; reading it shows: the presentation
  ("My dear diary, I am Lydia from Whiterun. I am a Housecarl ..."), the journal (NPC JSON or "I am X. I am a Nord."), the
  capture ("On ... in Bleak Falls Barrow, I was caught off guard. Then this crazy bastard, named ..., tells me I am his
  slave! I was so Afraid."), up to MaxNumberOfParagraph memories, personality, feelings, status and mood.
- The player gets "Ledger of Mine" (once, PlayerLedgerToggle): 20 headed pages (Startup ... Latest report) about the
  captures, stock, training, moods, value, places, punishments, praise, chats, ransoms and releases.
- The "Open diary" spell and power (HasDiarySpell / HasDiaryPower): on a captive the message-box pages of its diary, on
  oneself the ledger pages, on a free NPC its journal.
- The info dialogue and the status wheel: message boxes with the mood, status, feelings and personality lines.
