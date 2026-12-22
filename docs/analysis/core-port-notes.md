# PORT-NOTES-core - DOM_Core, DOM_Keys, DOM_SlaveManager, DOM_PlayerAlias (Diary of Mine 8.5.6f)

Private copy `work\DiaryOfMineNG_wt_core`, 27.11.2026. Nothing here has run in game. Contract: `docs-core-contract.md`.

## Result
- Build `tools\build.ps1`: OK, no warnings in project files. DLL `build\windows\x64\releasedbg\ChainsOfDominion.dll`,
  MD5 **CFD9E0D9F093341229CA0AD4162AA0C6** (6 617 088 bytes). Privacy scan of the DLL (ASCII + UTF-16): 0 hits.
- `tools\check_handlers.py`: 3853 handlers checked, 0 misses, 0 handled twice.
- `tools\gen_mind_shims.py` reproduces `src\MindShims.cpp` byte for byte (unchanged).

| Script | natives | unhandled before (tool as found) | before (tool fixed, see below) | after |
|---|---|---|---|---|
| DOM_Core | 442 | 383 | 362 | 0 |
| DOM_Keys | 328 | 255 | 255 | 0 |
| DOM_SlaveManager | 34 | 32 | 32 | 0 |
| DOM_PlayerAlias | 95 | 53 | 53 | 0 |

`tools\check_handlers.py` did not see two registration shapes of Interactions.cpp (a loop over `std::tuple{ "Name", ...}`
and a wrapper called with `std::format("Get{}Modifier", words[i])`): 21 DOM_Core natives (DOMInfoNPCTraits2-4,
DOMInfoNPCFeelings1-4, DOMInfoNPCMods1/2, Get*Modifier, TrainSkill*) were handled but counted unhandled, and a second
handler for them would have replaced the first silently. Both shapes are recognised now (handler_sites), so the TWICE
check covers them.

New registrations: CoreLib 228 (9 Quiet), CoreFamily 166 (7 Quiet), CoreKeys 255 (6 Quiet) + 36 hot keys,
CorePlayer 53 (14 Quiet).

## Files
New (this port only): `src\CoreLib.cpp`, `src\CoreInfo.cpp`, `src\CoreLib.h`, `src\CoreLibDetail.h` (DOM_Core up to
line 7554), `src\CoreFamily.cpp` / `.h` (DOM_Core 7555-11029 + DOM_SlaveManager), `src\CoreKeys.cpp` / `.h` (DOM_Keys),
`src\CorePlayer.cpp` / `.h` (DOM_PlayerAlias).

Shared files edited (3-way merge by hand; unified diff against the main tree in the session scratch
`core_agent\shared-edits-core.diff`):
- `src\main.cpp` - includes; `CoreLib/CoreFamily/CoreKeys/CorePlayer::Define()` after `Bathing::Define()`;
  `CoreLib::Install()` right after `Interactions::Install()`; `CoreFamily::Install()` after `ActorAlias::Install()`;
  the four `OnGame()` after `PreyModule::OnGame()`; `CoreLib::Tick()` after `Mind::Tick()`; `CoreFamily::Save/Revert`
  and the co-save record `'CFAM'` v1 -> `CoreFamily::Load`.
- `src\Interactions.cpp` / `.h` - the NPC-without-a-mind chat now goes to CoreLib (the in-game "DOMInfoNPCTraits1 ...
  not ported" line), DoM's relationship cap `a_rel` passed through, SetMinRelationship where DoM calls it, the type
  tables carry key / desc / text, public `JsonTypes(bool)` (details in section C).
- `src\Mind.cpp` - `ReasonIndexByKey()` (section C); `core_NPCCheckForceGreet()` calls `CoreFamily::CheckForceGreet()`
  (was an empty stub: a new captive's family / friends nearby are looked for, as DoM's AfterAssign does) + include.
- `src\Personality.cpp` / `.h` - public `ReadTrainingFromJson(actor)` wrapper (section C).
- `src\legacy\Actions.cpp` - include + 18 route rows (section A): bag, Order to, Follow actor, Bathing, Drink this, Rape,
  Sex, Allowed to climax, Kiss, Inspect, the 7 group buttons, knocked-out "sack" stop being greyed.
- `src\ActorBehaviours.cpp` - appended `CoD::ActorAlias::ActorToJoin()` (reads g_actorToJoin) for DOM_Core.GetActorToJoin.
- `src\Sex.cpp` - appended `CoD::Sex::JoinActor(int)` (reads g_join) for DoActorToJoinSexlab.
- `tools\check_handlers.py` - the two shapes above.

## Wiring status
Everything the four sections ask the parent to wire is done (main.cpp, the two accessors, the force-greet hook,
CorePlayer's OnLocationChange -> CoreFamily::DoLocationChange). Not done on purpose: the burlap-sack and recruit perks
are still not given at start-up (their fragments call DOM_BurlapSack / DOM_SlaverManager natives of the other agent:
add them to Captivity::OnGame / CoreLib after the merge).

## Top risks (all sections, details below)
1. Cross-script calls are queued Papyrus calls to the natives of the other agent's scripts (DOM_Actor leftovers,
   DOM_Interactor, DOM_Animator, DOM_SlaverManager, DOM_Generator, DOM_BurlapSack, DOM_MessageWidget): until the merge
   they land in "not ported yet" (logged once each). Many DOM_Keys orders (drink, grab, vampire kiss, sex, bathing, bag,
   recruit) only do their full work after the merge.
2. New defaults that change what the player sees: DoM's menu / info spells and powers are given at start-up per the
   has*Spell / has*Power settings; DoM's default hot keys (Y, U, L, K ...) now open DoM's wheels / message menus and the
   leash; the family force greet runs after a capture when familyToggle is on; the info chat really changes a free NPC's
   trait / training factions and its relationship (never written to a shared base).
3. Passing a DOM_Actor script object as an argument of a queued Papyrus call (VarArgs) is new in this tree.
4. Menus: UIExtensions wheel or DoM's Message forms; the answer comes back in a VM callback and hops to the main thread;
   one menu at a time, a pending answer is dropped on load.
5. LeashFramework calls use DoM's signatures; no LeashFramework in this load order to check them.
6. `src\Diary.cpp`-style DOM_Core property reads (`Forms::Prop("DOM_Core", ...)`) assume forms.json bindings for every
   property used; a missing binding makes that feature silently off (logged where it matters).

---

# Section C - DOM_Core, functions before line 7555 (CoreLib.cpp / CoreInfo.cpp)


Files (new, mine): `src\CoreLib.h`, `src\CoreLibDetail.h` (internal), `src\CoreLib.cpp` (165 registrations, 2 Quiet),
`src\CoreInfo.cpp` (63 registrations, 7 Quiet). 228 natives of DOM_Core = my whole scope (230 listed minus
SaveFactions1/2, which are Fork B's). After all forks: `tools\unhandled.py DOM_Core` = 0 unhandled;
`tools\check_handlers.py` 0 misses, 0 handled twice. Both files type-check with cc1.cmd: 0 errors, 0 warnings.
Shared files touched: Interactions.cpp / .h, Mind.cpp, Personality.cpp / .h (cc1.cmd clean) - see "Shared-file edits".

## Wiring (done in main.cpp, see Wiring status)
- `#include "CoreLib.h"`; `CoD::CoreLib::Define();` at plugin load (any place after `Shim::LoadTable`; it registers
  nothing another module registers).
- `CoD::CoreLib::Install();` at kDataLoaded **after `CoD::Interactions::Install()`** (it copies Interactions' type
  tables) and after `Personality::Install` / `Mind::Install` / `Diary::Install` (tables it reads).
- `CoD::CoreLib::OnGame();` in `OnGame()` (new game + load).
- `CoD::CoreLib::Tick();` in the main tick (recounts the followers every 2 s).

## What is ported (C = DOM_Core line)
- Start-up (C 1214-1800): `OnInit` (log only), `OnPlayerLoadGame / OnGameReload / OnBootstrap / OnPlayerLoadInit /
  OnPlayerLoadReInit / Initialize` -> `CoreLib::Initialize` (idempotent, also from `OnGame`): soft lookups of PAH /
  ZaZ / Home Sweet Home / AYGAS / slave cart, the globals `DOM_HasAYGAS`, `DOM_HasHSH`, `DOM_HasLeash`, the
  `MagicDamageWater` keyword on DOMHoseAimed / DOMHoseProjectile (C 1736), `UpdateAlcoholList`, `CheckPlayersEquipment`
  (slap tool), `RegisterSpells` (abduction, menu spell + power, info spell + power - the diary spell / power stay
  Diary.cpp's at start-up; the `RegisterSpells` native does all seven), follower counters. `OnUpdate` Quiet (DoM only
  re-registered it). `OnMenuClose` "RaceSex Menu" -> `DOM_PlayerAlias.UpdatePlayerIdentity`; plus a native
  MenuOpenCloseEvent sink (Install) that does the same when the race menu closes (DoM registered for that menu in
  OnInit, which no longer happens). `DisplayGameMessage` no box, `isOnDOMInit` false, `ReCheck` forwards once to
  DOM_PlayerAlias.RetrieveSkills / DOM_SlaverManager.ReCheck / DOM_SlaveManager.ReCheck, `ClearAliases` (C 1548)
  clears the fSlave alias and forwards to NPCClearForceGreet / DOM_SlaverManager / DOM_SlaveManager / DOM_Keys
  ClearAliases, `GetVersion` (DOM_Version global).
- Followers (C 717-776): `SetFollowCounters`, `SetFollowersMainGenderType`, `AddSlaveFollower`, `RemoveSlaveFollower`
  -> recount + `DOM_FollowersMainGenderType`.
- `PlayerHasSold / ...AtAuction / PlayerHasBought / ...AtAuction` (C 782-797) -> forwarded (DOM_Actor argument as it
  came) to **DOM_PlayerAlias.HasSold / HasSoldAtAuction / HasBought / HasBoughtAtAuction** by a Papyrus call on the
  player alias (the parent's CorePlayer.cpp handlers answer). `RetrieveSkill*` (C 805-822) -> the player's mind
  skills (`Mind::player_GetSkills`).
- `GetFeeForRecruiting` (C 1037, DOMThugHire / DOMThugOffer), `IsWeaponCaptureAllowed` (C 1055, DOMMagicSpellBound).
- `Get{HEXACO,Training,Counter,Virgin}FactionByIndex` (C 1111-1125), `SetFilterKink`, `get:kinksFilterFemale/Male`.
- `GetActorType / GetActorRace / GetActorGender / GetActorGenderByString` (C 1573-1674).
- JSON getters (C 1897-2626), 86 natives, no new reader: reasons and kinks from Mind.cpp's tables (index getters
  `Mind::core_*`, by-key via the new `Mind::ReasonIndexByKey`), types from Interactions.cpp (`Interactions::JsonTypes`
  now also carries key / desc / text). By-index getters fall back to entry 0 as DoM's "Punish000"; by-key "" for an
  unknown key; by-name 0. The four `SetJSON*` fillers are no-ops (the owners read at data load).
- `RegisterSpells / RegisterPerks / UnregisterPerks` (C 2628-2721), `GetSlaveManagerIndex / AddSlaveManager`,
  `get:DOMExtraMng` (None), `GetMindFromActor / GetActorMind` (the DOM_Mind object of the captive's / slaver's /
  player's alias), `ClearSelectedActor` (no cache), `GetActorFromBase`, `GetSlaver` (the DOM_Actor of the slaver
  slot; the player's alias for the player).
- Home Sweet Home (C 2910-2948, fragments DOMSlaveTransferToHSH / ToHSHome / BackToDOM / BackToPAH):
  `DOMToHSH` -> PHHSHFlexiStorage.RegisterInCell, `DOMToHSHome` -> PHHSHStorageFunctions.RegisterInHomeCell,
  `HSHToDOM / HSHToPAH` -> TaskMaster.DismissTaskmaster, then (its callback) DeregisterFromWhiteRunToDOM / ToPAH; without HSH the HUD
  says "PAH Home Sweet Home not detected" as DoM. `ReleaseFromCart` -> pahscCoreScript.RemoveActorFromTransport.
- HSH bridge (19.12, Home Sweet Home NG = HSH 1.33b as native shims): every HSH call goes through `CallScript`
  (CoreLib.cpp), which checks the HSH script has the function, dispatches it and runs the rest of DoM's code in the
  VM callback on the main thread (HSH NG natives may be latent). Public: `CoreLib::HasHsh / IsHshHouseSlave /
  HshKnockedOutFaction / HshCampAt (PortableFunctions.HoldingCellrefForCell) / HshStandGuard / HshRegisterInCell
  (FlexiStorage.RegisterInSpecifiedCell)`. Users: travel arrival mode 2 / `EnterGuardCamp` (A 6222) and mode 4 /
  `EnterDropTraineesAndComeBack` (A 6198) in ActorBehaviours.cpp, the travel wheel's "Escort" (K 7398), the
  PHHSHKnockedOutFaction removal of AfterAssign (A 666, Captivity + RestSlavers), the house-slave tests SM 286 / 335,
  C 3286. Missing in HSH NG (each a Deviation in the code): `PHHSHStorageFunctions.UnloadAllTraineesToCell` (trainees
  go one by one through RegisterInSpecifiedCell), `DeregisterFromWhiteRunToPAH` (nothing done),
  `phhshPortableCellScript.GetNameCellRef / IsInDoorCell` (no "home was" line), `PAHOCatchMoreCriminals.RestoreSlavery`,
  `phhshSLAL.phhshUseSLAL` (the MCM toggle "HSH uses SL aroused" has nothing to switch), `GetSlaveManagerShortName`
  (log only). `GetSoftRequirements` at load (C 1490) is not repeated: HSH NG runs it itself.
- Releases (C 3032-3201, other mods + DOMQuestEndSlave): `ReleaseActor / ReleaseSlave` -> `Captivity::Release` for our
  captive (manager rank <= 0); PAH player slave -> DOM_PAH.ReleaseSlave; `ReleaseNotPlayerSlave(Alias)` -> HSH's
  PAHOCore.PAHOCampOps for mine-camp ranks 103-105; `ReleaseSlaver / ReleaseSlaverAlias` -> **DOM_SlaverManager.
  ReleaseAlias(slot)** by Papyrus call (the other agent's handler); `ReleaseAlias / ReleaseSlaveAlias` dispatch.
- Places / items / tests (C 3296-3688): `IsWithPlayer`, `IsObjectWithPlayer`, `IsTogetherWith` (AAADOMTestTony =
  with the player), `isInDungeon`, `isInCity`, `isAJail`, `IsWorkplaceBusy` (ActorAlias workplaces), `IsANarcotic`,
  `FindAlcoholInInventory`, `GetFormAlcoholLevel`, `UpdateAlcoholList`, `hasWaterKeyword`, `isAPlayerSlave`,
  `isAPlayerSlaver`, `isAHouseSlave`, `isFleeing`, `isAnActor`, `isAnActorOrASlave`, `isATaskMistress`,
  `isASlaverOrPlayer`, `isASlaver`, `isASlaverNotPlayer`, `GetSlaveType` (DOMTrainingInfoEffectScript).
  (`isASlave` itself stays Captivity's handler; `CoreLib::IsASlave` is DoM's full test for my own code.)
- Relationship + the chat of an NPC without a mind (C 3842-3882, 4128-4553): `GetMaxRelationShip`,
  `SetMinRelationShip`, `IncrementRelationShip`, `DOMInfoNPCTraitsAdjust`, `DOMNPCTrainingRandom`,
  `DOMInfoNPCTrainingAdjust`; and **Interactions' ChatTraits / ChatFeelings now fall back to them** (this is what the
  in-game "DOMInfoNPCTraits1 ... an NPC without a mind, is not ported" was). A captive's relationship goes through its
  mind (`SetRelationshipRankPlayer`); a free NPC's is written only to its own base (dynamic or unique), never to a
  shared one.
- CoreInfo.cpp (C 3796-7196): `DOMBasicInfo`, `DOMMoodInfo` (DOMMoodInfoEffect), `DOMTrainingMessage`,
  `NPCTrainingMessage`, `GetTrainingMessage` (DOMTrainingInfoEffectScript), `GetPersonalityIndexNPC` and the 12 trait
  helpers, `GetDifficultyLevel`, `GetPersonalityType`, `GetTrainingDifficulty`, `GetSlaverProficiency`,
  `DifficultyMessage`, `GetStatusMessage`, `GetBehaviourMessage`, `GetRaceMessage{First,Third}Person`,
  `GetMoodMessage`, `GetMood`, `GetNPCFeelMessage`, `GetFeelMessage`, `GetTraitMessage`, `SetStrMessagesFromFile`
  (no-op: Diary owns the tables), `ActorMoodMessage`, `DOMTrainingCounterMessage`, `ActorStatsMessage`, the date
  helpers (`Get{Enslaved,Trauma}InDaysFromFactions`, `GetDateInDaysFromFactions`, `SetFactions{Trauma,Enslaved}InDays`
  (the mind's when there is one), `SetDateInDaysToFactions`), `DOMTrainingStatsMessage`, `DOMFeelingStatsMessage`,
  `GetTraitsMessage`, `GetKinkMessage`, `GetFriendMessage`, `TraitsVerboseMessage`, `Check{Main,Sex}ModifiersToString`,
  `TraitsSlaveMessage`, the six `SendNotification*`, `DisplayMessage`.

## Quiet (with reason)
- `OnUpdate` - DoM's update only re-registered itself; nothing registers DOM_Core for updates.
- `CheckDistanceToCell` - a trace log of a slave's HSH cell, called by nothing.
- `InitMessageWidgets`, `ClearWidgetSections`, `FindWidget`, `UpdateAllWidgetPositions`, `UpdateWidgetPosition`,
  `GetReferencePos`, `GetOffsetPos` - the layout of DoM's 20 message widgets; this plugin draws no message widget,
  all DOM_Core messages go to the HUD line.

## DoM bugs fixed (each commented "DoM bug, fixed" in the code)
1. C 1478: `GetModByname("PAHSlaveCart.esmp")` typo - the slave cart was never found.
2. C 3497-3540 UpdateAlcoholList: every drink read "As Faction" (None) - the list never got the DLC / Wenches drinks.
3. C 2726-2731 GetSlaveManagerIndex: `idx` never incremented (endless loop unless the first matched).
4. C 3739-3745 GetSlaveType: a slaver not in DOMPlayerSlaverFaction was called "Slave" / "Slave trainer" - now "Slaver".
5. C 3878 IncrementRelationShip: `RandomInt()*300 < stats` (0..30000 vs <= 300) - the check almost never passed; now
   `RandomFloat()*300`.
6. C 3927 GetPersonalityIndexNPC: `x_hex > 34 || x_hex < 66` always true - the sum personalities (ruthless, stolid,
   lambent, magnanimous) never came out; now the middle band only.
7. C 4373 DOMNPCTrainingRandom: the facet modifier (about 1) divided by 100 before use - every random training gave
   the minimum 1; used as DOMInfoNPCTrainingAdjust uses it.
8. C 4555-4563 DOMInfoTrainingAdjust: a non-actor went to DOMInfoNPCTraitsAdjust (traits) instead of the training
   adjustment (`ChatNpcTraits` with staticTraitsChat -> `ChatNpcTraining`).
9. C 2386 GetJSONPunishmentTrainingCheck tested the praise cache key (stale entry possible) - no caches here.
10. C 5233-5236 GetBehaviourMessage: both work branches tested rank 1 - "is cutting wood" never said.
11. C 5208 / 5248 GetBehaviourMessage: the plain "waiting" test came before rank 4 - "is doing nothing" unreachable.
12. C 5323-5330 GetMoodMessage: an afraid rank above 3 matched no line and fell through to the relationship text.
13. C 6130-6136 ActorStatsMessage: both interest lines ended in "..".
14. C 6196 SetDateInDaysToFactions: months and years subtracted from the days a second time (same fix as Mind.cpp).
15. C 6389 GetTraitsMessage: `!is_child || i != 8 || i != 9 || i != 12` always true - a child's sensuality /
    submissivity lines were shown; now left out.
16. C 7067-7105 TraitsSlaveMessage: the last three sex bands lacked " sex." and the band texts began with a doubled
    space.
17. DOM_Generator 7881 GetInverseModifiers (used by DifficultyMessage / TraitsSlaveMessage here): a mind's
    HEXACO_Facets was returned instead of HEXACO_InverseFacets (fixed in CoreInfo's own Modifiers; DOM_Generator's
    native itself is the other agent's).

## Deviations
- Notifications: no message widget - `SendNotification*` / `DisplayMessage` are HUD lines gated by
  MessageLevel0..5 (as Api.cpp already does); "Message widget" / PlayerHudMessageToggle do not change the target.
- Followers: always recounted from the captives that follow the player (no incremental counters that could drift).
- Paradise Halls slaves: DOMPAH.GetMoodMessage / GetMood / GetBehaviourMessage are not asked (sync PAH texts have no
  C++ entry); the DoM factions answer. PAH training values come from `Pah::TrainingRank`.
- Extra slave managers: remembered (index, DOM_NumberOfExtraMng) but never asked for their slaves;
  `get:DOMExtraMng` returns None.
- Kink filter: stored for the MCM getters, but `FilterKink` (Personality) still allows every kink.
- `DisplayGameMessage`: no "DOM Initialization successful ... save and reload" message box.
- Perks: `CoreLib::OnGame` does NOT add the burlap-sack / recruit perks (their fragments call
  DOM_Keys.DOMDoTakeOutOfBag / DOM_SlaverManager.Recruit, which belong to Fork A / the other agent); the
  `RegisterPerks` native (MCM) does all four per settings. After the merge the parent may add
  `HasBurlapSackPerk` / `HasRecruitPerk` to Captivity::OnGame's perk list.
- CoreInfo reads `ActorInternal.h` (ActorAlias::Find / ActorOf / Together) for workplaces, friends, targets and the
  on-duty title - read only; that header says "not for other modules".

## Shared-file edits (exact)
- `src\Interactions.cpp`: (1) `#include "CoreLib.h"`; (2) `struct Type` + `std::string key, desc, text;` and
  `ReadTypes` pushes `key, Field(e, "desc"), Field(e, "text")`; (3) `ChatTraits` / `ChatFeelings` get a parameter
  `int a_rel = 3`; their "an NPC without a mind, is not ported" log line is replaced by
  `CoreLib::ChatNpcTraits(...)` / `CoreLib::ChatNpcTraining(...)`; (4) the DOM_Core handlers pass DoM's rel:
  DOMInfoTraitsMod / TraitsAdjust / TrainingMod / TrainingAdjust pass arg 4; DOMInfoNPCTraits1 rel 2 +
  `CoreLib::SetMinRelationship`; Traits2 rel 3 / 2; Traits3 / 4 max / 3; Feelings1 rel 2 + SetMinRelationship;
  Feelings2 rel 3; Feelings3 / 4 max; Mods1 / 2 max (feelings) / 3 (traits); (5) new public
  `std::vector<JsonType> JsonTypes(bool a_punish)` before `Punish`.
- `src\Interactions.h`: `struct JsonType { key, name, desc, text, anim, animBounded, tat, tatBounded }` and
  `JsonTypes(bool)`.
- `src\Mind.cpp`: new free function `int ReasonIndexByKey(int a_table, std::string_view a_key)` (namespace CoD::Mind,
  before `Mind::core_GetJSONNumberOfPunishmentReasons`); declared locally in CoreLib.cpp (no header edit).
- `src\Personality.cpp` / `.h`: `void ReadTrainingFromJson(RE::Actor*)` (locks g_lock, calls TrainingFromJson).
- `tools\check_handlers.py` was extended by the parent before the forks (tuple loops, std::format names); my
  registrations use only shapes it sees (checked: all 228 counted).

## Log lines that prove it in game
- `core: DOM_Core library ready (N description list(s), N punishment type(s), N praise type(s))` (kDataLoaded).
- `core: DOM_Core start-up (native start-up): Paradise Halls ..., ZaZ ..., Home Sweet Home ..., AYGAS ..., slave cart ...`
  on every new game / load.
- `core: player's spell DOMMenuSpell added` (etc.) when a Has*Spell setting is on; `core: the slap tool was given to the player`.
- `core: slaves following the player: X [F] + Y [M], main gender female|male` when the count changes.
- `core: chat with <name> <id> (no mind): DOMTrait... -> N` / `DOMTrain... -> N` for the info dialogue with a free NPC
  (replaces `interactions: chat with ..., an NPC without a mind, is not ported`).
- `core: relationship of <name> <id> to the player not written (N): its base is shared with other NPCs`.
- `core: slaver <name> <id> released (DOM_SlaverManager.ReleaseAlias)`, `core: race menu closed - DOM_PlayerAlias.UpdatePlayerIdentity`.

## Risks
- Forwarded calls land only when the receiving native exists: DOM_PlayerAlias (HasSold ..., UpdatePlayerIdentity,
  RetrieveSkills - parent), DOM_SlaverManager (ReleaseAlias, ReCheck, ClearAliases - other agent), DOM_SlaveManager /
  DOM_Keys ClearAliases (Forks B / A). Until then they log "not ported yet" once.
- Spells: with `HasMenuSpell` / `HasInfoSpell` etc. on by default the player now gets those spells at start-up (DoM
  did the same); their effects call DOM_Keys.DOMDoCallMenu (Fork A) and DOMMoodInfo / DOMTrainingMessage (here).
- The NPC chat now really moves free NPCs' trait / training factions and their relationship to the player (own base
  only) - more visible than before; facet modifiers above 1 can move a trait by several points per line.
- `Types()` caches Interactions' tables on first use: CoreLib::Install must run after Interactions::Install.
- `Vector<bool>` return for kinksFilter* (compiled; not exercised).


# Section B - DOM_Core 7555-11029 and DOM_SlaveManager (CoreFamily.cpp)


Files: `src\CoreFamily.h`, `src\CoreFamily.cpp` (new). No shared file edited.
Type check: cc1.cmd src\CoreFamily.cpp - 0 errors, 0 warnings. check_handlers: 0 misses, 0 TWICE (whole tree, 3482 sites).
Registrations added: 166 (159 Shim::On + 7 Shim::Quiet): DOM_Core 134, DOM_SlaveManager 32.
Unhandled after: DOM_SlaveManager 32 -> 0; my DOM_Core part (C >= 7555, the 7 nearby/follower getters, SaveFactions1/2,
SlaveFamilyCheck/Ransom wrappers) -> 0. (DOM_Core total at the time of the check: 65 left, all in Fork C's range.)

## Wiring (done: main.cpp, the two accessors, the force-greet hook)
1. main.cpp: `#include "CoreFamily.h"`; plugin load `CoD::CoreFamily::Define();` (anywhere after LoadTable; no overlap with
   other modules); kDataLoaded `CoD::CoreFamily::Install();` (after Forms/Settings/Personality); `OnGame(...)`:
   `CoD::CoreFamily::OnGame();`; serde save `CoD::CoreFamily::Save(a_serde);`, revert `CoD::CoreFamily::Revert();`,
   load `else if (type == 'CFAM') { CoD::CoreFamily::Load(a_serde, version, length); }` (record CFAM v1 = active furniture).
2. Two one-line accessors (declared at the top of CoreFamily.cpp; the state is in those files' anonymous namespaces -
   LINK ERROR until added):
   - `src\ActorBehaviours.cpp`, inside `namespace CoD::ActorAlias` (outside the anonymous namespace, same TU):
     `RE::Actor* ActorToJoin() { return ActorOf(g_actorToJoin); }`
   - `src\Sex.cpp`, inside `namespace CoD::Sex`: `RE::Actor* JoinActor(int a_slot) { return a_slot >= 0 && a_slot < 3 ? ActorById(g_join[static_cast<std::size_t>(a_slot)]) : nullptr; }`
   (declare them in ActorAlias.h / Sex.h if preferred and drop the local declarations at the top of CoreFamily.cpp.)
3. DOM_PlayerAlias.OnLocationChange (parent's CorePlayer): call `CoD::CoreFamily::DoLocationChange()` (C 10858).
4. Optional (shared file): `Mind.cpp:735 Mind::core_NPCCheckForceGreet() {}` is an empty stub ("family not ported"); it
   can now call `CoreFamily::CheckForceGreet()` (DOM_Mind's call site, MindCore.cpp 264).

## Ported (DoM line -> what it does here)
- Family predicates C 7558-7776 (HasSpouse, HasLover, HasFamily, IsFamily, IsFriend, IsLover, IsCourting, IsCourted,
  IsSpouse, IsParent/Child, InLaw*, Sibling, Cousin, Grand*, GreatGrand*, AuntUncle/NieceNephew, Great*, InLaw*) and
  GetFriendshipType C 7778: read from the NPC bases' BGSRelationship records (association = DOM_Core pXxx property,
  "parent side" = npc1 of the record, HasFamilyRelationship = an association flagged Family).
- Nearby lists C 7866-8070: FillNearbySlavesAndActors (player's cell: captives, captives that might have family, NPCs
  that are family/friend of one, followers; all_followers kept up to 128), ActorHasFamilyNearby, SlaveHasFamilyNearby,
  mightHaveFamilyOrFriend, isFamilyOrFriend, IsToCheckForFamily, IsFollower (AFT waiting faction soft), IsWaitingForPlayer,
  Add/RemoveFromFollowersList; getters nearby_actors / nearby_followers / all_followers / nearby_family as Actor[].
- Force greet C 8200 / 8637-8686: CheckForFamilyAround (fSlave alias = the slave, fFamily alias = a relative, package
  override DOMFamilyForceGreet 127 through ActorUtil), NPCStart/Stop/Clear/CheckForceGreet (FamilyToggle).
- Family dialogue C 8251-8635 (fragments DOMInfoFamily*, DOMNPCFamilyAbductRespectful): Keep (alarm, history 1, fight
  off, shock, predator skill, relationship -1), Accept (history 2, submission 20, depraver), Fear (history 4, fear 20,
  enforcer), RecruitOffer (fee from DOMPotentialSlaverFaction, the five relationship bands / player skills, MessageBox),
  Recruit (DOMNPCRecruitMessage yes/no, gold, history 6, the tip, DOM_SlaverManager.Recruit by name, skills by faction),
  Offer (full price / persuader, MessageBox), Pay (DOMFamilyPayMessage, history 3, humiliation 20), RansomOffer,
  RansomPay (DOMFamilyRansomMessage, history 5, resignation 20, gold both ways, release, relationship), Free (history 5,
  respect 20, release, relationship +1), ForgetIt, Abduct (anger 20 + Capture::Try; mesmerized: DOM_Keys.DOMActorEnslave
  with AttentionPose, by name -> Captivity's handler). Message boxes answer on the VM thread -> AddTask -> main.
- SlaveFamilyCheck / SlaveFamilyRansom C 3205 / 3235 + SM 720 / 746 / SlaveFamilyAdjustRelationShip SM 781 (slave_tmp /
  family_tmp aliases, DOMActorFamilyFaction = friendship type, DOMActorFamilyReunited, the relationship ladder).
- Prices (G 8371 / 8428 / 9210 read here): ransom = GetActorPrice x persuader / times reunited, capped by the payer's
  wealth (jobwealth floatList of PersonalityTraits.json x WealthModifier + gold carried); buy price = getActorFullPrice.
- IsWillingToHaveSexWith (G 8076) for DoActorToJoinSexlab C 10397 (fragments DOMInfoSexWith*/RapeWith/PAHSlave*):
  the join slot 1 slave's rank DOMSexlabLoadSlave -> scene rank 11-15, then DOM_Actor.StartSexWithNPC / StartSexWith3ANP
  (Sex.cpp's handlers) on her alias.
- Friendships / witnesses C 8689-8836: ReCheckFollowFriendships / ReCheckDistantFriendships -> ActorAlias::FriendshipTick
  (near the player / everyone once a game day), TrainWitnesses -> DOM_Actor.TrainWitness of attentive captives within
  2000 units (or everyone for public humiliation / sacrifice).
- Factions C 9349-9850: Read/WriteSaveFactions (SaveFactions.json formList, "0x..|plugin" type-tolerant), SaveFactions1/2,
  RestoreFactions (GetFactionRankInt / SetFactionRankInt semantics), RemoveFromEnemyFactions, IsEnemyFaction,
  CleanFactions (bard audience, OBIS + pearl, enemy factions, DOM_Generator.RemoveExtraFactions by name, the soft slave
  factions of Hydra / SexSlavesForVanillaBandits / MoreBanditCamps / Immersive & Judgment Wenches), SetMoodFaction (as
  written), PrintAllFactions, CheckGender (DOMActorGender, DOM_Sexlab.TreatAsMale/Female by name).
- Pools C 9851-9950, C 10559: MoveActorToDOMx (pool 0 only), MoveActorToPAH (DOM_PAH.MoveActorToPAH by name),
  MoveActorToDOM (PAH slave: not ported, said; else MoveNPCToDOM), MoveNPCToDOM (AddActor + follow / tied + AYGAS check),
  AddSlave, AddSlaver (DOM_SlaverManager.AddActor by name).
- CommandDoCombat / CommandNoLongerDoCombat C 9952 (fragments DOMSlaveOrderFight / DontFight), VictimState, isVampire,
  GetWeatherType, GetActorToJoin, GetPreviousOccupation, NameGenerator (Names\<Gender><Race>.txt, PAHE, gender only).
- ResetPoseMarkers, leash points C 10602-10640, summons C 10643-10827 (magic effects DOMMagicSummonSlaves / Runners /
  Followers): ObjectReference.MoveTo of the picked slaves / slavers / followers, PAH's by name when SummonPAHToggle.
- SendDOMOrder -> DOM_SendEvt.SendDOMOrder; HudNotification / LogInfo / LogTrace (VerboseMode) / LogAnim (VerboseAnim);
  DoLocationChange; OnLeashPulled / OnLeashRagdollPulled + a native SKSE ModCallbackEvent sink for
  "LeashFramework_OnActorPulled" / "..RagdollPulled" (DOM_Actor.PulledByLeash / TripAndFallByLeash, then
  LeashFramework.GetLeashHolder by name -> DOM_Actor.EnterFollowTarget(holder)).
- DOM_SlaveManager (all 32): Initialize / UpdateActorArray (DOMActorIndexFaction / DOMAliasIndexFaction ranks, "Diary Of
  Mine - Active slaves: n/128" with DebugMode), GetActorCount / Max / ByIndex / FromBase / Index / AliasIndex /
  ActorAlias / ActorAliasForced / EmptyAliasIndex over Captivity's 128 slots, ClearAliases (EssentialRef / slave_tmp /
  family_tmp), LockActor (Captivity::Bind), UnlockActor, MakeActorPlayerFriend, AnimActor, AddActor (Captivity::Enslave),
  ReleaseActor / ReleaseAlias (Captivity::Release), CheckActorAliases (checks the script objects), ReCheck (DOM_Actor.ReCheck
  by name), SetNewOwner (player branch), Set/GetActiveFurniture (co-save CFAM), SlaveFamily*, CheckSlaveNames, Log*, Hud.

## DoM bugs fixed
- G 9207 RemoveNPCGold was empty: the relative who paid a ransom kept the gold -> the gold is removed (up to what is carried).
- C 8512 / 8538 NPCFamilyRansomOffer / RansomPay divided by the persuader modifier (better persuader = smaller ransom)
  while SM 760 SlaveFamilyRansom multiplies -> all three multiply.
- C 10697 SummonFollowerSlaves moved a following slave to Game.GetPlayer() instead of the summoner (akTarget).
- C 9952 / 9957 CommandDoCombat / CommandNoLongerDoCombat read GetActor(akRef).mind without a None check.
- SM 225 GetActorAliasForced waited 20 x 1 s in Papyrus; the slot lookup is synchronous here -> answers at once.
- SM 262 LockActor zeroed the AI values before anyone kept them (freed slaves got 0) -> Captivity::Bind keeps the
  originals first.

## Deviations
- No clones (the clone settings are marked dropped in the schema): CloneOrNot cleans factions / crime faction / essential
  flags (only on an own base) and returns the original; CloneActor / CloneAndCopyActor return the original;
  ReCloneActor says "nothing to re-clone"; prepareClone / copySexStats / copyFactions / transferNode do nothing;
  cleanActor is REFUSED (RemoveFromAllFactions would strip a kept NPC); GetValidActorBase = the actor's base;
  IsSimilarActorBase compares sex and race only.
- AddActor goes through Captivity::Enslave (full capture semantics on the same NPC). newActor = false (a transfer):
  How::Trusting, the mind is "informed" at once and the slave follows (DoM: AfterAssign(newActor=false)).
- AddSlaver / Recruit / slaver release go to DOM_SlaverManager by name (another port): AddSlaver returns None.
- The DOM_Actor[] getters (nearby_slaves, nearby_slaves_pwf, nearby_actors_family) answer None: nothing in 8.5.6f reads
  them and an array of alias script objects is not built from C++.
- GetNPCWealth: the actor JSON "wealthlevel" is not read (job table only). IsWillingToHaveSexWith: the final stranger
  branch of the generator (G ~8211-8370) is reduced to a trait roll. isVampire = the Vampire keyword.
- GetOBodyPreset does not read OBody's StorageUtil key ("Unknown Preset"); SetOBodyPreset calls OBodyNative by name.
- WriteSaveFactions does not write the data file (it ships with DoM). LeashPointInUse / IsLeashPointInUse are false
  (DOM_Actor.leash_point is never set in 8.5.6f; DOM_PAH's check is not ported) - DoM's leash point removes itself.
- MoveActorToDOMx: extra slave pools do not exist (pool > 0 is refused with a notification).
- SummonSlavers / SummonFollowerSlavers: a slaver is picked by DOMActionTied / DOMActionFollowing / its mind (the
  slaver's DOM_Actor state is the slaver port's).
- SetRelationshipRank is never written on a base shared with other NPCs (kSharedBase, or not unique and not a
  temporary base): logged "relationship ... not written".
- SetNewOwner: only "back to the player"; the confiscation branch is the player as a slave (owner: not done).

## Quiet (with reason)
DOM_Core RegisterForCollisionEvents / UnregisterForCollisionEvents (CBPC collisions are commented out in 8.5.6f),
RegisterForLeashEvents / UnRegisterForLeashEvents / RegisterModEvents / UnregisterModEvents (the native sink replaces the
Papyrus registration); DOM_SlaveManager RegisterForBootstrap (mod event plumbing of the Papyrus actor scripts).

## Called by name (fire and forget; lands in that script's native handler)
DOM_Core.DOMInfoNPCTrainingAdjust (Fork C), DOM_Core.UnsetAsVictim (Interactions), DOM_Keys.DOMActorEnslave (Captivity),
DOM_SlaverManager.Recruit / AddActor / ReleaseActor (other port), DOM_PAH.* (Pah), DOM_Generator.RemoveExtraFactions
(other port), DOM_Sexlab.TreatAsMale/Female (Sex), DOM_SendEvt.SendDOMOrder (Api), DOM_PlayerAlias.HasRansomed (parent),
DOM_Actor.ReCheck / TrainWitness / SetPoseMarkerAtPosition / SetInitialBehaviour / PulledByLeash / TripAndFallByLeash /
EnterFollowTarget / StartSexWithNPC / StartSexWith3ANP (ActorAlias / Sex / other port), ActorUtil, LeashFramework,
OBodyNative, aygasCoreScript.ForceCheckSlavesNearPlayer (soft).

## Log lines that prove it in game
- `family: N faction(s) to save, family alias true, force greet package true, leash framework ...` (data load)
- `family: <relative> <id> comes to talk about <slave> <id>` (force greet started)
- `family: <npc> <id> is the <word> of slave <name> <id> (type N)` (DOMSlaveFamilyCheck)
- `family: <npc> <id> paid N gold for <slave> <id>` / `... ransomed ...` / `... sold ... to the player ...` /
  `... recruited as a slaver ...` / `... - the player keeps ...`
- `family: N slave(s) summoned` (summon spells), `family: <npc> joins the scene of <slave> (answer A, scene rank R)`
- `family: active furniture XXXXXXXX` (Kimli quest), `family: <name> added to the slave pool (new|transfer)`
- `family: <slave> pulled by the leash of <holder>`

## Risks
- The two accessors (ActorBehaviours.cpp ActorToJoin, Sex.cpp JoinActor) are added.
- The DOMInfoFamily* fragments read `SlaveWithFamily` (= fSlave) and the dialogue conditions read fFamily /
  DOMActorFamilyFaction: never run in game; the force greet depends on ActorUtil (PapyrusUtil) being present.
- Dispatching a DOM_Actor script object as an argument (VarArgs with SetObject) is new in this tree: untested in game.
- FillNearby walks every reference of the player's cell on each NPCCheckForceGreet (DoM did the same in Papyrus).
- Message boxes: the answer arrives a frame later; a second dialogue choice before it can reuse pay_amount.


# Section A - DOM_Keys (CoreKeys.cpp)


Files: `src\CoreKeys.cpp` (new), `src\CoreKeys.h` (new), `src\legacy\Actions.cpp` (shared: route rows + one include).
Type check: `cc1.cmd src\CoreKeys.cpp` and `cc1.cmd src\legacy\Actions.cpp` - 0 errors, 0 warnings.
check_handlers: 0 misses, 0 handled twice (3800 handlers checked with the other forks' files as they were).
DOM_Keys unhandled: 255 before -> **0** after (249 handlers + 6 Quiet = 255 sites in CoreKeys.cpp).

## Wiring (done in main.cpp)
- `#include "CoreKeys.h"`; `CoD::CoreKeys::Define();` at plugin load with the other Define() calls (it also binds the hot
  keys: Input::Bind must run before `Input::Install()` - Define() runs at plugin load, so it does).
- `CoD::CoreKeys::OnGame();` in `OnGame()` (forgets an open menu, the selections, the last action target).
- No Install / Tick / co-save.

## How it works
- **Menus**: DoM's own. `Show(message, wheel, then, mode, offset, arg)`: UIExtensions wheel (`UIExtensions.GetMenu`,
  then `SetPropertyIndexString/Bool` per option, then `OpenMenu`, all queued on the menu object in order) when
  `WheelIsDefaultMenu` (the four call menus: `WheelIsDefaultCall`) is on and UIExtensions.esp is loaded; else DoM's Message
  form (DOM_Keys property, `Message.Show` with DoM's offsets +1 / +3 / +4). The answer arrives in a VM callback and continues
  on the main thread (AddTask from the callback, never from a task). One menu at a time (a second one is refused for 60 s
  or until the first answers); a load drops a pending answer (generation counter).
- **Orders** DoM sent to another script go to that script's native by a queued Papyrus call (fire and forget):
  `DOM_Actor` of the actor's slot (captive slot or slaver slot, found through Registry then `Forms::AliasSlots("DOM_Actor")`),
  `DOM_Interactor`, `DOM_PAH`, `DOM_Core`, `DOM_SlaveManager`, `DOM_SlaverManager`, `DOM_Generator`, `DOM_ZAZ`, `DOM_Dialogue`,
  `DOM_Animator`, `DOM_SendEvt`, `DOM_BurlapSack` (on the sack reference), and DOM_Keys functions other modules own
  (DOMDoFollowMe, DOMDoKiss, DOMChainsByIndex ...). Direct C++ where a public API exists: Clothes, Devices, Interactions
  (Threaten/Promise/Comfort/Flatter/Insult of a captive), Diary (ShowTraits/ShowFeelings), Captivity (Release, Tie/UntieStranger).
- **Show*Menu natives** (85): no caller outside DOM_Keys (all of DOM_Keys is native). Each opens its menu and runs the
  choice as its DOMDo*Menu caller did, answers -1 to a Papyrus caller. Those without a target in their signature
  (ShowDOMKissMenu, ShowDOMTieUpMenu ...) use the crosshair actor; ShowDOMDoAttentionMenu / ShowDOMPraiseKissMenu /
  ShowDOMInspectMenu / ShowDOMMasturbateMenu (no target at all) only log.
- **Hot keys** (36 new bindings, DoM's OnKeyDown 465 one by one): personalitykey, personalitydigitskey, feelingskey,
  feelingsdigitskey, statuskey, moodkey, followkey, followallkey, praisekey, scoldkey, punishkey, chokekey, kneelkey,
  attentionkey, menu0..6key, menu7key, menu8key, menu9key, menu10key, baginkey, bagoutkey, leashkey, unleashkey, comekey,
  fixmekey, actionkey, diarykey, freecamkey, testkey, favorkey. Already bound elsewhere and left: inventorykey (Captivity),
  invbagkey / stripkey / ripoffkey (Clothes), abductionkey (Capture). modifierKeyDefault (K 474) is honoured by the new keys.
  A key shared with menu7/menu8 (L is both menu7 and leash by default) opens the trainer menu on a slaver only, as DoM's
  if/elseif chain did.

## Natives handled (K = DOM_Keys.psc line; routes)
Plumbing / properties: get:selectArray (None: DOM_Actor[], no reader outside DOM_Keys), get:selectPraiseReason,
get:selectPunishmentReason (the native selection arrays), Initialize 207 (log), ClearAliases 236 (SlaveSelectTarget),
HudNotification / LogInfo / LogTrace / LogAnim 11358-11379, GetCurrentCrosshairActor 426 (with DoM's HUD lines and the action
key's previous target), GetCurrentCrosshairBurlapSack 453, isADOMSlave 764, isADOMTrainer 771, isADOMActor 781,
IsAlreadySelected 9162, Clear/AlreadyIn Punishment/PraiseReasons 2539-2697, GetThreatenReasonByIndex 2777,
GetDOMCageNeedsCuffs 8131, GetDOMTieupChoiceMenu / ...NPC 7673-7749 (pose from Animations.json lists), FillKnownKinkTags 5207.
Quiet (6): registerKeys, refreshKeys (Input reads the settings live), Register/UnRegister For Tieup/Untie AnimationEvent
(the tie-up events are direct calls here; the mod event still goes out for other mods).

Fragment entry points: DOMDoCallMenu 793 (DOMMagicAbuseMenu), DOMDoChoke 5095 / DOMSetExample 5091 (DOMSlavePunishNotRespectful
-> DOM_Interactor.Interact_Punish "choke" / "public humiliation"), DOMDoDrink 4526 (DOMSlaveDrink* -> Interact_Drink),
DOMDoGrab 5099 (DOMSlaveGrab* -> Interact_Grab), DOMDoLeash 4983 / DOMDoUnleash 5006 (DOMSlaveOrderLeash/UnLeash ->
LeashFramework, soft), DOMDoNPCPlayerHug 4327 (DOMNPCHug: notification, pa_HugA paired idle, TrainNb comfort),
DOMDoPutInBagActor 11077 (interaction perk, DOMNPCInBag, DOMSlavePutInBag), DOMDoTakeOutOfBag 11179 (DOMBodyBagPerk),
DOMDoVampireKiss 5107 (DOMSlaveKissVampire -> Interact_VampireKiss).

Menus: DOMDoCall{Slave,Trainer,Slaver,NPC,Group}Menu 859-1140, DOMDoOrderMenu 1142, DOMDoAbuseMenu 1303, DOMDoNPCAbuseMenu 1346,
DOMDoStatusMenu 1573 (+ task wheel 1699), DOMDoTrainingMenu 1830, DOMDoNPCTrainingMenu 1876, DOMAll{Status,Order,Abuse,
Training,Attention,Upkeeping}Menu 1987-2293, DOMDoAttentionMenu 2245, DOMDoTieUpMenu 3649, DOMDoRestrainMenu 3673,
DOMTieUp/DOMChains/DOMPost/DOMCage/DOMCross/DOMPillory/DOMWheel (choice menus 7791-8096 from Animations.json "descriptions",
then Captivity's DOM<kind>ByIndex), DOMDoPlugsMenu 3796 / DOMDoBlindfoldMenu 3813 / DOMDoCuffsMenu 3830 (Devices),
DOMDoPunishingMenu 3877 / DOMDoPraisingMenu 3915 (reason wheel from the mind, type wheel from PunishmentTypes/PraisingTypes.json
via Interactions::JsonTypes, then DOM_Interactor.Interact_Punish/Praise), DOMDoNPCMenu 3984, DOMDoSackMenu 4032,
DOMDoNPCSlaveMenu 4046 (select menus 9616-9911, DOM_Generator.IsWillingToHaveSexWith asked by a queued call, then
Interact_Sex / StartSexWith3ANP / 3AAN / 4AANP / 4AAAN), DOMDoKinkyMenu 5262 / DOMDoKinkyJobsMenu 5303 (tags kept and written to
DOM_Sexlab.DefaultSexlabExtraTags), DOMDoRapeMenu 5331, DOMDoSexMenu 5401, DOMAllPoseMenu 5494, DOMAllSexyPoseMenu 5541,
DOMDoThreatenMenu 5594, DOMAllThreatenMenu 5609, DOMDoPromiseMenu 5617, DOMAllPromiseMenu 5644, DOMDoComfortMenu 5699,
DOMDoInspectMenu 5804, DOMDoFlatterMenu 5820, DOMDoInsultMenu 5881, DOMDoUpkeeping 6055 (bathing wheel 5954, drink wheel 6100),
DOMDoDrinkThis 6160, DOMDoClothesMenu 6180, DOMAllClothesMenu 6212, DOMDoKissMenu 6235, DOMDoLeashMenu 4831 (+ placement 6957,
actor select 9272), DOMDoFollowMenu/2 7406-7493, DOMDoStandMenu 7495, DOMDoWaitMenu/2 7530-7617, DOMAllTieUpMenu 8502,
DOMAllRestrainMenu 8617, DOMAllGagAndBlindfoldMenu 8730, DOMDoTrainerManagementMenu 8942, DOMDoTrainerAbuseMenu 8969,
DOMDoAddTraineeMenu 10120, DOMDoUnloadTraineeMenu 10138, and the 85 Show*Menu natives.

Orders: DOMDoRipOff 6666, DOMDoUndress/All 6684-6716, DOMDoStrip/All 6718-6750, DOMDoBeNaked 6752, DOMDoWearAll 6776,
DOMDoHoldWeapons 6790, DOMDoWearArmor 6816 (Clothes for a captive, the slot script for a slaver, DOM_PAH for a PAH slave,
DOMDoNPCUnDress for a stranger), DOMDoFavor 6547, DOMDoAction 6570 / DOMDoActionActor 6589 / DOMDoActionGroup 6610 (the MCM
action), DOMDoTestPose 6622, SpecialReset 6637, DOMDoNPCTraits/Verbose, DOMDoNPCFeelings/Verbose 6341-6399 (Diary),
DOMDOMoveBone / DOMDOMorph 6419-6441, DOMDoNPCBathClient / BathActor 4265-4271, DOMRansomManage 6257, DOMDoDismiss 6270,
DOMDoRecruit 6282 (fee = DOM_Core.GetFeeForRecruiting, message DOMNPCRecruitMessage with the fee, gold paid / share given),
DOMSetFollowerSandbox 10925 (WaitingForPlayer, Amazing Follower Tweaks factions soft), DOMDoClearActorSpells 11299 /
DOMDoClearActorBaseSpells 11328, DOMDoMasturbateTrainees 10178, DOMDoTieupTrainees 10189, DOMDoRapeTrainees 10244,
DOMDoOrgyTrainees 10255 (the trainer's slot), DOMDoLeashMe 4953 / DOMDoUnLeashMe 4930 / DOMDoAttachLeash 4859.
Bags: DOMDoPutInBag 11067, DOMDoPutInBagActor 11077, DOMDoPutInBagInPlace 11124, DOMPickUpBag 11174, DOMDoTakeOutOfBag 11179
(the DOM_Keys side native: the sack placed, named, the victim moved to DOMTonyMarker, behaviour kept; the sack's own state
through DOM_BurlapSack.SetVictim / GetVictim / SetBehaviour / GetBehaviour - the other agent's - by queued calls).
Group orders: DOMAllOrderSlaves 8834, DOMAllOrderDefaultSlaves 8747, DOMAllOrderSlavers 8911, DOMAllOrderSlavesAndSlavers 8869,
DOMAllOrderBags 8799, DOMAllOrderDefaultBags 8773, DOMRegisterForOrder 8882 (the slot's DOM_Actor.RegisterForOrder - the order
bus of ActorExtras - with DoM's Scold / Praise / BeNaked filters; DOM_SendEvt.SendDOMOrder afterwards).
Alarms / rolls / animations: isRescuedByWitness 10268 (the predator's eye witness search, DOMFW::Prey::Witness),
TryActorSendAssaultAlarm 10363, TryFactionSendAssaultAlarm 10374, isOverwhelmed 10385, isUnaware 10427,
Anim_AggressorByString/Reset/TieUp/Untie 10453-10506, AnimKnockout 10508, DOMActorCaptureFront 10539, UnequipFeetAndHands 10860,
AddAndEquipItem 10893, Anim_VictimTieUp 10909, SendCaptureAnimationEvent 10948, SendTieupAnimationEvent 10983,
SendUntieAnimationEvent 11024, OnTieupAnimation 11008, OnUntieAnimation 11049.

## DoM bugs fixed (each marked "DoM bug, fixed" in CoreKeys.cpp)
1. K 6347 / 6362: DOMDoNPCTraits(Verbose) asked isADOMSlave - a slaver got the stranger's text (Diary decides now).
2. K 1295: ShowDOMOrderMenu read `sl_alias.is_restrained` on a None alias for a DOM actor without a slot.
3. K 2015: "All task" sent a cancelled wheel as Work -1 and "Go to jail" as Work 7 (now: -1 nothing, 7 the jail order).
4. K 2627: "posture correction" was added to the punishment reasons without the AlreadyInPunishmentReasons test.
5. K 5420: the sex menu's options 4..7 called slot functions on a None alias (an NPC without a slot).
6. K 7595: "Long" in the second wait menu opened the same menu again (now the first wait menu with the longer distances).
7. K 5002: a leash to the wall or the floor also sent EnterFollowTarget(None), undoing the wait AttachLeash had just ordered.
8. K 5546-5588: DOMAllSexyPoseMenu sent every choice twice (by name, then again as the_key / DoPose).

## Deviations
- A menu's answer arrives later (callback), not as Show()'s return value; the Show*Menu natives answer -1.
- The debug notifications "Call slave menu: N" (K 868 ...) are only shown with DebugKeyMode (DoM always showed them).
- Slave lists are the registry's captives (DoM: DOM02 slot order) - the wheel lists the same people, maybe in another order.
- isASlaverNotPlayer (menu7/8 gate) reads DOMPlayerSlaverFaction / DOMNotPlayerSlaverFaction only, not PAH / ZaZ slaver factions.
- DoM looked for a sack in the abuser's inventory when none was under the crosshair (K 11183) and then returned; here the HUD
  says to drop the sack first.
- DOMDoTakeOutOfBag: the victim is moved next to the sack itself (a sack in an inventory is never opened here).
- DOMAllOrderBags: a carried sack (no 3D) is not ordered - as DoM's IsObjectWithPlayer.
- The kinky menus keep their tags natively and write DOM_Sexlab.DefaultSexlabExtraTags; **Sex.cpp does not read that property
  yet**, so the tags do not reach the scene (risk below).
- The abduction key's modifier branch (DOMDoFavor, K 849) is not reachable: abductionkey is Capture.cpp's binding and Capture's
  handler ignores the modifier. favorkey (+modifier = abduction) is bound here.
- AddAndEquipItem: "tight" for a device (Devices::IsItemDevice); DoM also counted DOMEquip.IsItemSpecial.

## Shared-file edits (exact)
- `src\legacy\Actions.cpp`: `#include "../CoreKeys.h"` after `#include "../Clothes.h"`; in `FindRoute`'s `routes[]`, before
  the `CODMark` row, 17 rows: DOMDoPutInBag, DOMDoFavor, DOMDoUpkeeping 4, DOMDoAbuseMenu 1 (detail 5 drink, else bathing),
  DOMDoTrainingMenu 1 / 2 / 3 / 5 / 6 (rape, sex, orgasm control, kiss, inspect), DOMAllOrderMenu, DOMAllStatusMenu,
  DOMAllAbuseMenu, DOMAllTrainingMenu, DOMAllClothesMenu, DOMAllUpkeepingMenu, DOMAllAttentionMenu; and before `KO 4`
  one row `KO 2` (knocked out: sack). Panel buttons that stop being greyed: bag (tab + command bar), Order to, Follow actor,
  Bathing, Drink this, Rape, Sex, Allowed to climax, Kiss, Inspect, the 7 group buttons, the knocked-out "sack".
  Still greyed: knocked-out "hire" (KO 3).
- Nothing else shared was edited. Read-only use of `MindState.h` (Mind::Find and the mind's getters) and of
  `Interactions::JsonTypes` (Interactions.h, added by fork C).

## Log lines to prove it in game
- `input: N hot key binding(s) installed` (N grows by 36).
- `keys: menu choice N` (only with DebugKeyMode), `keys: a menu is already open - ... not shown`.
- `keys: group order <Order> '<reason>' to N slave(s)`, `keys: bag order <Order> to N slave(s)`.
- `keys: <name> <id> put in a sack <id>`, `keys: <name> <id> taken out of the sack <id>[, tied]`.
- `keys: leash on <name> <id> attached|failed`, `keys: <name> <id> hugs the player`, `keys: special reset of ...`,
  `keys: <witness> <id> witnessed the assault on <id>`, `keys: N spell(s) removed from ...`.
- `keys: <Script>.<fn> - the script's quest is not loaded` = a forwarded order had no target script (forms.json homes).
- Forwarded orders that the other agent has not ported yet show up as `shim: not ported yet - DOM_Interactor.Interact_Drink`
  etc. (expected until the merge).

## Risks
- Wheel: the option calls are queued on the UIExtensions menu object and rely on the VM running them in order before
  OpenMenu (Api.cpp's CreateWheel relies on the same). If a wheel shows stale options, that is the place.
- Every forwarded order lands only when its script's native exists: DOM_Interactor (Interact_Drink, Interact_Grab,
  Interact_VampireKiss, Interact_BathActor/Client, Interact_Sex, Interact_LookAtMe/TurnAround/ComeHere, TrainNb),
  DOM_BurlapSack (SetVictim/GetVictim/SetBehaviour/GetBehaviour - without them TakeOutOfBag finds no victim), DOM_SlaverManager
  (AddActor, Recruit), DOM_Generator.IsWillingToHaveSexWith (the NPC slave menu waits for its answer: unported = 0 = refuses),
  DOM_ZAZ.GetLeashCollarByType, DOM_Dialogue.ChooseAttackAnswer, DOM_Core.SendNotification / SlaveFamilyRansom / ReleaseSlaver
  (fork C/B), and several DOM_Actor slot functions (DoFavor, StartSexOnActor*, StartPunishmentOn, Interact_Mark/Brand,
  SetTrainer, SeparateFromTrainer, SecureTrainees, MasturbateTrainees, EnterTrainSexTrainees, EnterTrainOrgy, EnterTieup,
  SetTravelMode, EnterGotoCamp, MoveBone, DoTest, SendOrderAnimateAbduction*).
- Default keys from DoM's MCM (menu1 Y, menu2 U, menu7 L, leash L, fixme K) now act: a player who had them bound in the old
  DoM gets the wheels back; one who did not expect them may be surprised.
- The bag order sets `the_bag_iam_in` (Auto property) and `behaviour = "wait_in_bag"` through the slot script
  (NG_Set_behaviour); the slot's bag field in ActorAlias (Slave::bag) is not set from here (ActorInternal.h is not for other
  modules) - an ActorAlias reader of Slave::bag will not see the sack.
- LeashFramework calls use the signatures of DoM's calls (ApplyLeashAtPosition / ToBone / ToHand, IsLeashed, GetLeashHolder,
  DisconnectLeash, UnleashAll, IsLeashHolder, GetLeashedActors); no LeashFramework is installed here to check them against.


# Section P - DOM_PlayerAlias (CorePlayer.cpp)


## Ported (P = DOM_PlayerAlias.psc line)
- Events: OnLocationChange 661 (location type + CoreFamily::DoLocationChange), OnSpellCast 58 (self-cast of DoM's
  info / mood / diary / menu spells aimed at nothing), OnVampireFeed 1143 (predator skill +2, the victim's training:
  Mind::TrainForVampireFed for a captive, CoreLib::NpcTrainingRandom(5) otherwise, DoM's HUD line).
- The slave trade of the ledger, P 899-1011: HasBroken / HasRecruited / HasWhored / HasCaptured / HasSold /
  HasSoldAtAuction / HasBought / HasBoughtAtAuction / HasRansomed -> the player's slaver skill (Mind::player_TrainSkill,
  which applies PlayerSkillsSpeed = DoM's skills_difficulty), the player mind's counter, the slave's kink, and
  TrainSlavers / TrainSlaves: DOM_Actor.TrainForSlaver on the attentive slaves / slavers within 2000 units (queued
  call to that DOM_Actor native). Public C++ API in CorePlayer.h for the other modules.
- HasFlingWith / HasSexWith / HasChatWith (P 1013-1086): DOM_Actor.IncrementFling / IncrementRape / IncrementChat on the
  slots of the captives nearby (fling / chat: only those in love, as DoM). The DOMSendEvt.sendDOMEvents branch (the
  same call as a mod event) is not used: the direct call is the same result.
- The player's words (P 671-737): title (by sex, or the one set by string with DoM's trailing space), possessive /
  objective / pronoun / be / have verbs, sex (the gender string override writes DOMActorGender as DOM_Actor does, A 861),
  bad / neutral name; GetPlayerLocationType / SetPlayerLocationType (dungeon 1 / city 2 / wilderness 3, DOM_Core's
  location keywords).
- UpdatePlayerIdentity 94: the base name back on the player (unless it is "Prisoner"), the player mind's display name.
- GetDiaryBook 129: the ledger book's DOM_DiaryBook object (the journal is the player-as-slave diary).
- RemoveTears / RemoveBlush / RemoveDrool 589-603: queued DOM_Actor calls on the player's alias.
- HudNotification / LogInfo / LogTrace (LogTrace only with VerboseMode).

## Quiet (with reason, in the code)
- OnInit, OnPlayerLoadGame, Initialize, InitializePlayer, PreInitializePlayer, ResetInitializePlayer: the start-up is
  main.cpp OnGame; the player's mind is made on first use; DoM's race-menu waits, its "creation successful" box and the
  RegisterForMenu plumbing have no meaning natively.
- InitializeEvts, PlayerIsEnslaved, SetPlayerNewOwner, PlayerIsTied, PlayerIsUnTied, PlayerIsStripped, PlayerIsFreed,
  CheckMood: the player as a slave (owner's decision 26.11).
- RetrieveSkills is a no-op handler: the legacy DOM_Core.__skill_* are 0 on a new game (new game only).

## DoM bugs fixed
1. P 1167 OnVampireFeed: the fifth case tested `hexaco_trait == 3` again - "You feed on a flaccid ..." was never said;
   now trait 4.
2. P 966 HasSoldAtAuction / P 994 HasBoughtAtAuction: kink 97 "being enslaved" was registered under the comment
   "standing on the auction block" - now 95 (the auction-block kink OnSimpleSlaveryAuction uses).
3. P 927 HasWhored: a whored slave was counted as a recruited slaver (number_of_recruitedslavers) - now
   number_of_whoredslaves (the mind has that counter).

## Deviations
- The gender-by-string and the title are kept by CorePlayer (DOM_Actor.SetGenderByString / setTitle of the player's
  alias are the other agent's DOM_Actor): Mind::player_GetPlayerPronoun etc. (MindState.h) still answer from the base
  sex. After the merge they can call CorePlayer::PlayerSex() / PlayerTitle().
- OnSpellCast: a one-second guard per spell against our own self-cast reaching OnSpellCast again (DoM's Spell.Cast does
  not raise the event; CastSpellImmediate may).

## Log lines
- `player: <Spell> aimed at nothing - cast on the player`
- `player: vampire feed on <name> <id> (trait N)`
- `player: sold|bought|ransomed|recruited|broken|captured <name> <id>`, `player: whored <name> <id>`
- `player: N watcher(s) of <name> learn from '<type>' (DOM_SlaveManager|DOM_SlaverManager)`
- `player: gender '<text>' -> actorSex N`, `player: display name set back to the base name '<name>'`

