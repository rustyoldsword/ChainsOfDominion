# Port notes: devices, Paradise Halls, DOM_API / DOM_SendEvt, DOM_Util / DOM_EquipUtil / DOM_Equip

Diary of Mine 8.5.6f. Contract: `docs-bridges-contract.md`. Nothing here has run in game.

Coverage of the shim natives of the eight scripts: 625 of 625 have a handler (DOM_ZAZ 138, DOM_ZAD 34, DOM_PAH 143,
DOM_API 76, DOM_SendEvt 35, DOM_Util 69 with 8 of them in Personality.cpp / Diary.cpp, DOM_EquipUtil 43, DOM_Equip 87).
A handler is not always a port: what is only logged is listed under "Not ported".
`python -I tools\check_handlers.py`: 1847 handlers, 0 misses (the checker now also reads the table-driven
registrations: `for (const auto& r : rows) Shim::On("X", r.fn` / `"get:" + r.prop` and `names[i]` arrays).

## 1. Files

New:

| File | What |
|---|---|
| `src\Devices.h/.cpp` | DOM_ZAZ + DOM_ZAD; the device orders (gag, blindfold, plugs, six cuff types) of DOM_Actor / DOM_Keys / DOM_Interactor; SetBondageDeviceStatus; release clean-up. **The only place of the plugin that names a device keyword.** |
| `src\Pah.h/.cpp` | DOM_PAH |
| `src\Api.h/.cpp` | DOM_API, DOM_SendEvt, DOM_Actor.SendExternalEvent* / SetSendExternalEvents*; SKSE ModEvent sending |
| `src\Util.h/.cpp`, `src\UtilTestPoses.inl` | DOM_Util, DOM_EquipUtil (the .inl is GetTestPose, generated from DOM_Util.psc 1260-1826) |
| `src\Items.h` | item helpers moved out of Clothes.cpp unchanged (namespace `CoD::Gear`): keywords, item types, inventory, equip / unequip, item values |

Changed (for the hand merge; line counts of the diff against the copy as it was handed over):

| File | Change |
|---|---|
| `src\Captivity.cpp` (6 lines) | includes `Api.h`, `Devices.h`; `Api::OnBehaviourChange` after `Diary::NotifyChangeBehaviour` in SetBehaviour; `Devices::OnRelease` before `TakeOff(a_actor, Cuffs())` in Release; `Api::OnReleased` after `Diary::NotifyRelease`; `Api::OnCaptured` after `Diary::NotifyIsCaptured` in Inform. **Not changed but superseded:** its handlers DOM_Interactor.DoEquipGag / DoRemoveGag and DOM_Keys.DOMDoEquipBlindfold / DOMDoRemoveBlindfold stay in the file; `Devices::Define` runs later (main.cpp) and takes them over. They can be deleted in the merge. |
| `src\Mind.cpp` (59 lines) | include `Devices.h`; aa_has_collar / device / leash / armbinder / yoke / petsuit / straitjacket / disablekick / dwarven_device now ask Devices; the file-local `HasWornKeyword` (no caller left) removed. Nothing else. |
| `src\Clothes.cpp` | (1) generic helpers cut out to `Items.h` (`using namespace Gear;`); (2) ProcessItemDevice, HasCuffs, IsBounded, HasEquippedClothes (PAHCountsAsNaked), ShouldEquipWeapon (punishment weapon), OnAdded (DD lockable) ask Devices instead of their own keyword lists; (3) ApplyEquipmentEffects calls `Devices::RefreshStatus` first (A 5774); (4) new `DefineLibrary()` with the DOM_Equip library natives, called at the end of Define. |
| `src\Personality.h/.cpp` | `SetTraits` (SetNPCTraits branch A) and `TraitName` made public for DOM_API |
| `src\Diary.h`, `src\DiaryText.cpp` | `Diary::ActorPrice` (the existing DOM_Generator.getActorPrice code) made public for DOM_API.GetDOMPrice |
| `src\Vm.h` | `Vm::Property(form, class, property)`: read / write an auto property of a bound script now |
| `src\main.cpp` | includes; Devices / Util / Pah / Api `Define` after Diary::Define (order matters, see Captivity); Devices / Pah `Install` after Captivity::Install; Devices / Pah `OnGame` after Captivity::OnGame |
| `src\legacy\Actions.cpp` | the tie-up menu's gag / plug / blindfold / cuffs branches routed to Devices (K 3796-3864, 7619-7651); follow / wait menu "uncuff"; three new rows in the Restrain tab: Gags and plugs, Blindfolds and hoods, Cuffs and arm devices |
| `src\legacy\Slave.h/.cpp` | the view's gag / blindfold / collar / cuffs from Devices; new `gagKind`, `cuffsKind`, `plugAnal`, `plugVaginal` |
| `src\legacy\Forms.h/.cpp` | the four device keyword vectors removed (Devices owns them) |
| `src\legacy\Panel.cpp` | the new buttons reuse existing icons (Art aliases; Icon uses `Glyph(Art(id))`) |
| `tools\check_handlers.py` | table-driven registrations checked too |

## 2. Ported

- **DOM_ZAZ / DOM_ZAD** (Z 192-1747, D 39-398): everything Initialize looked up (by the plugins' own FormIDs and by
  keyword EditorID, case-insensitive, as Keyword.GetKeyword), the keyword additions DoM's Initialize made in memory
  (Leash Framework items get DOMWornLeash / Device / Wrist / Collar / CollarLeash, DoM's leashes get lf_leash, DoM's X
  cross gets the ZaZ furniture keywords, DD's primitive plugs get DOMWornPlug*, DOMNotDevice removed from ZaZ and
  vanilla items, the ZaZ milking machines join DOMMilkMachineList), ZaZ version, every getter (items with their ZaZ /
  vanilla fall-backs, furniture with ZaZ / AYGAS / HSH / DoM fall-backs), every has / worn / keyword / Is test, the
  ZaZ factions, ZaZ's RegisterForSexLab and override setting (by name), DD's ManipulateGenericDevice (by name, DD only).
- **Device orders** for a captive and for an NPC that is not one: gag (cloth, ball, ring, log bit), blindfold (6 kinds
  + random), vaginal / anal plug, cuffs behind / front / crossed / box-tied / yoke / armbinder, uncuff; the stranger
  branches train the sheet as DoM did (TrainFactionWithFacetByName, TrainNb). Panel, dialogue fragments
  (DOMSlaveGag, DOMSlaveCuffs*, DOMSlavePlug*, DOMSlaveBlindfold and their removals) and DOM_Actor's own functions reach
  the same code.
- **SetBondageDeviceStatus** (A 4687): DOMHasArmsDevice, DOMHasPlugAnal / Vaginal (+ diary note), DOMHasBlindfold,
  DOMHasMouthGag from what is worn, the collar diary note, the gagged Nord thrall leaving DLC1ThrallFaction.
- **DOM_PAH**: all faction work (has / Get*FromFaction / copy to and from PAH / clear / capture flags / moods / cleaned),
  messages, PAHSlave training on the alias's own properties, summoning and releasing through PAHCore by name, PAH
  configuration through JsonUtil by name, DOM_HasPAH and DOMPAH.esp stage 10 at every game start.
- **DOM_API**: all 76 functions with DoM's names and arguments; **DOM_SendEvt**: all 35; DOM_Actor's per-actor event
  switches and SendExternalEvent*; "Captured", "Released" and "BehaviourChange" raised by Captivity where DoM raised them.
- **DOM_Util / DOM_EquipUtil / DOM_Equip**: every library function (section 4 of the contract).

## 3. Diary of Mine bugs fixed

| Where | DoM did | Now |
|---|---|---|
| Z 1574 GetEquippedCuffs | returned any restraint of the inventory, worn or not; RemoveCuffs then deleted spare cuffs, EquipCuffs swapped unworn ones | worn only |
| Z 1612 / 1640 GetEquippedGag / Blindfold | fell back to an unworn one of the inventory | worn only |
| Z 922, 929 GetGagRing / GetGagLog | tested zbfGagBall instead of their own gag | own gag |
| Z 646 GetFurniturePillorySingle | tested ZbfPillory01, returned ZbfPillorySingle (None possible) | tests what it returns |
| A 5810-5811 EquipGag | unequipped and removed the NEW gag instead of the worn one | the worn one |
| A 6552 / 6577 EnterGagged / EnterBlindfolded | diary note only when akAbuser == None, never from the player's orders | always (as Captivity already did) |
| K 4584 DOMDoRemoveBlindfold (not a captive) | took off the GAG | the blindfold |
| K 4649 DOMDoRemovePlug (anal) | cleared DOMHasPlugVaginal | DOMHasPlugAnal |
| P 1394 ReleaseSlave | called PAH.GetSlave without PAH (Papyrus error) | tested |
| API 184 RegisterDrink | added "the_drink as Faction" = None, nothing registered | the drink itself |
| API 256 SetFACET | returned nothing (always false) | SetPRISM's result |
| API 199 / 188 Get/SetHEXACOValue | `index > n` (read past the end) | `index >= n` |
| API 394 ForceOrgasm | read slave.mind before testing slave | tested |
| API 414-415 ForceOrgasm | raised smartness and submissivity, its comments say submissivity and sensuality | submissivity and sensuality |
| A 2141 SendExternalEventSASB (per actor) | sent as SSB without the other actor, never matching the documented listener | the other actor pushed |
| U 263 MoveToFrontActorSide | side step as (cos, sin): not at a right angle | (cos, -sin) |
| U 317 GetTagByIndex(-1) | read the count into an undeclared variable | a random tag of the list |
| old Clothes / Mind lists | SBC devices looked up as "sbcWornWrist" (DoM: keyword "SBCK0977"), Mind counted zbfWornWrist as an armbinder | DoM's lists |

## 4. Deviations (each commented in the code)

- **Owner's rule, restraints are never wardrobe**: DOM_Equip.EquipItemDevice refuses; EquipItemArmorNaked,
  EquipItemSpecial, RestoreCurrentEquipment, CheckCloneEquipment never put on a device; an order never takes off a
  device it could not have put on (Devious Devices lockables, PAH, other mods' items): it is refused with the log line
  `devices: ... refused - ... is another mod's device and stays worn` and one HUD line. Changing the cuff type or the
  gag over such a device is refused before anything changes.
- The plugin's fall-back items without keywords (ArmorGag, Moth Priest blindfold, execution hoods, prisoner cuffs,
  DOMCuffsRope / DOMWristRope / DOMYokeWood / DOMWristArmbinder / DOMPlug*) count as the device they are, so the sheet
  flags from what is worn agree with the orders.
- EnterCuffed's EquipInventoryNow(false) is reduced to emptying the hands (the only effect of that pass on a cuffed
  slave).
- Release takes off what the orders put on (gag, blindfold, plugs, cuffs), as Captivity already did for its own gag and
  blindfold; DoM took off only the cuffs.
- CheckTrainingFactions with PAH loaded compares DoM's mind stats and the two factions, not the PAH alias's stats.
- Waits are dropped (CalmActor, StandUpActor, EnsurePAHStarted, SetAllTraits): a native cannot wait.
- Strangers' plug orders do not raise arousal (DOMInteract.IncreaseArousal, SexLab part).
- DOM_Equip's saved-equipment scratch list lives in memory, not in the DOMSavedEquipment form list.
- DOM_API.CreateWheel / SetWheelEntry fill UIExtensions' wheel by queued Papyrus calls; the menu returns at once.

## 5. Not ported

- DOM_ZAD.GetRenderedDevice (needs DD's script answer now; no caller in DoM 8.5.6f).
- Display Model 3 lock-in (DSE_DM_*): logged only; DOM_Actor's on-duty states are not ported.
- ZaZ AddExtFurniture lists for ZaZ older than 8.
- PAH: slave transfer both ways (TransferPAHEtoDOM / TransferDOMtoPAHE / MoveActorToDOM / MoveActorToPAH), the PAH slave
  wheels and group orders (Do*, Show*, All*), TrainingMessage, MoodInfo, InfoTrainingAdjust, GetSlaveCount, GetActorData,
  GetSlaveAlias, IsLeashPointInUse, ChanceRecoverAfraid / ChanceRunaway: with PAH loaded they log
  `pah: Paradise Halls is loaded - DOM_PAH.<fn> needs a PAH slave object and is not ported` and one HUD line; without
  PAH they do what DoM did without it (nothing). The transfer dialogue (DOMSlaveMoveToDOM / ToPAH) is gated by DOM_HasPAH.
- DOM_API.TryOrgasm (arousal), ForceOrgasm's SexLab orgasm animation, SendNotification's message widget sections.
- Mind events (mood, training, orgasm, punishment, praise, diary, notifications): the mind's code raises them through
  `Api::ActorEvent(actor, "<signature>", "<event>", {args})` - for the Mind merge.
- SOS_SKSE.IsRevealing in HasShameClothes; kinks registered by SetBondageDeviceStatus.

## 6. Log lines to look for (SKSE\ChainsOfDominion.log)

- data load: `devices: ZaZ true (version N), Devious Devices true, ... N keyword(s)/list entries added in memory, 0 DOM_ZAZ binding(s) missing`
  and `pah: Paradise Halls not found`.
- panel / dialogue: `actions: gag_ball -> gags and plugs on <name> <id>`, then `devices: <name> <id> gagged (Ball Gag) by the player`;
  `devices: <name> <id> cuffs yoke (...)`, `devices: <name> <id> uncuffed`, `devices: <name> <id> blindfolded (...)`.
- a refused order: `devices: <name> <id>: cuffs refused - <item> <id> is another mod's device and stays worn`.
- API, when a mod turns events on: `api: global external events, level N, on`; with VerboseMode `api: mod event DOMOnCaptured (3 argument(s))`.

## 7. Risks

- ModEvents are built by a chain of queued Papyrus calls (Create, Push*, Send, one per frame step): an event reaches
  listeners a few frames later than in DoM, and relies on SKSE keeping several ModEvent handles open at once.
- `Vm::Property` reads auto properties only; if PAH / AYGAS / HSH / UIExtensions declare those properties as full
  properties, the read answers nothing (logged as a missing value, no crash).
- The cuff types use DoM's offset animations (offsetBoundStanding*); with the plugin's own tie-up holding DOMCuffsRope and
  DOMHasCuffsBack, "Behind" toggles the same flag: untested together in game.
- Devices::RefreshStatus now owns DOMHasMouthGag / DOMHasBlindfold / DOMHasPlug* / DOMHasArmsDevice from what is worn
  (as DoM); a gag of another mod without ZaZ / DD / DoM keywords clears DOMHasMouthGag at the next equip event.
- Captivity's four superseded handlers stay registered first; if the merge reorders the Define calls, Captivity's
  gag-only version wins again.
