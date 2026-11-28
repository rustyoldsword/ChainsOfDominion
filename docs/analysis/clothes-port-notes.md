# Clothes port - notes for the merge

Diary of Mine 8.5.6f slave clothing (strip / stay naked / wear armour / hold weapons / dress again, the bundle, the
outfit) as native code in Chains of Dominion. Specification: `docs-clothes-contract.md` (line-referenced; section
numbers are quoted in the comments of `src\Clothes.cpp`). Also the coordinator's addition: `Captivity::SetCuffs` and the
panel `cuffs` switch.

Build: `BUILD OK build\windows\x64\releasedbg\ChainsOfDominion.dll 1760768 bytes, MD5 0D89E20C357F001C39FE3485BD77BC69`.
The DLL contains no local paths or machine names (checked as ASCII and UTF-16). Not tested in game.

## New files

| File | What |
|---|---|
| `src\Clothes.h` | public API: `Define`, `Install`, `SetNaked`, `ToggleWeapons`, `ToggleArmor`, `WearAll`, `RipOff`, `OrderStrip`, `Busy`, `OnRelease`, `OnGame`, `OnPostLoad`, `Tick` |
| `src\Clothes.cpp` | item classification, equip rules, strip/drop, bundle, outfit, orders, NPC dress/undress, re-checks, all Shim handlers, two hot keys |
| `docs-clothes-contract.md` | the contract (not code) |

## Changes to existing modules (merge by hand, exactly these)

### `src\main.cpp`
```cpp
#include "Clothes.h"                         // after #include "Captivity.h"
CoD::Clothes::Tick();                        // ticker task, right after CoD::Captivity::Tick();  (throttles itself to 1 s)
CoD::Clothes::OnGame();                      // OnGame(), right after CoD::Captivity::OnGame();
CoD::Clothes::OnPostLoad();                  // OnGame(), inside if (a_loaded), right after CoD::Captivity::OnPostLoad();
CoD::Clothes::Install();                     // kDataLoaded, right after CoD::Captivity::Install();
CoD::Clothes::Define();                      // plugin load, right after CoD::Captivity::Define();
```
No save/load/revert callback: the new persistent data lives in the registry (below).

### `src\Registry.h`
* `enum Flag`: `kCaptive = 1 << 5,` gets a comma, new `kClothesInit = 1 << 6` (the captive got DoM's default clothing orders once; saved with the existing `flags`, no format change).
* `struct Person`: two new fields after `ranks`: `RE::FormID bag{ 0 };` (the slave's bundle) and `RE::FormID oldOutfit{ 0 };` (outfit taken off its own base, restored on release).

### `src\Registry.cpp` - PERS record version 1 -> 2
* `kVersion = 2`.
* `Save`: after the ranks loop of each entry: `WriteRecordData(p.bag); WriteRecordData(p.oldOutfit);`.
* `Load`: accepts version 1 and 2 (`if (a_version != kVersion && a_version != 1)`); for v2 reads `p.bag`, `p.oldOutfit` after the ranks (`if (!cut && a_version >= 2) ...`); both are resolved with `ResolveFormID` next to `crimeFaction`.
* Old saves load (v1: no bag, no old outfit). A save written by this build is NOT readable by an older build (it skips the whole PERS record with a warning) - merge the registry change and the clothes module together.

### `src\Captivity.h` / `src\Captivity.cpp`
* new public `void SetCuffs(RE::Actor*, bool)`: `Wear` / `TakeOff` of `Cuffs()` (DOMCuffsRope). On: a captive that is not held (tied/chained/restrained/fleeing) gets `DOMHasCuffsBack` 1 + `offsetBoundStandingStartBack`, exactly as `SetBehaviour` 4.3 does. Off: `DOMHasCuffsBack` removed + `OffsetStop` (the offset only when not held), as `Release`. `EvaluatePackage` (the package tree has cuffed branches). One log line.
* new public `bool HasCuffs(RE::Actor*)` (`Worn(Cuffs())`) and `bool IsRestraintItem(const RE::TESForm*)` (= `Cuffs()`, `Gag()` or `Blindfold()`: the strip code treats them as devices whatever keywords their fall-backs carry).
* `Release`: one line before the `ClearFactions` loop: `Clothes::OnRelease(a_actor);` + `#include "Clothes.h"`.

### `src\legacy\Actions.cpp`
* `#include "../Clothes.h"`.
* routes added in `FindRoute`:
  * `{ "DOMDoTieUpMenu", 7, 7, "cuffs on/off" }` -> `Captivity::SetCuffs(actor, !view.cuffs)`.
  * `{ "DOMDoClothesMenu", 0, 7, "clothes" }` -> 0 `Clothes::RipOff(a,false)` (DOMDoUndress -> Interact_Undress), 1 `RipOff(a,true)` (UndressAll), 2 `OrderStrip(a,false)` (Interact_Strip), 3 `OrderStrip(a,true)` (StripAll), 4 `SetNaked(a, !view.naked)` (DOMDoBeNaked), 5 `WearAll` (DOMDoWearAll -> SetWearAll), 6 `ToggleWeapons` (DOMDoHoldWeapons), 7 `ToggleArmor` (DOMDoWearArmor). Refused (returns false) while the slave cowers (`view.behaviour == "flee_and_cower"`, DoM's `IsFleeing`) or `Clothes::Busy`.
  * This makes the whole Clothes tab (`naked`, `wear_armor`, `hold_weapons`, `rip_off`, `rip_off_all`, `order_strip`, `strip_all`, `re_equip`) and the command bar `cmd_strip` / `cmd_dress` routed.
* the `cuffs` action changed from `More(...)` to `Tog("cuffs", "Cuffs", "Rope cuffs on her wrists, or off again. Iron cuffs, yoke and armbinder are not ported yet", "DOMDoTieUpMenu", { 7 }, v.cuffs)`.

### `src\legacy\Slave.cpp`
* `#include "../Captivity.h"`; `v.cuffs = WearsAny(worn, f.cuffs) || CoD::Captivity::HasCuffs(a_actor);` (DOMCuffsRope may carry none of the cuff keywords of the list, so the switch would never show "on").

## Shim handlers added (script.function)

DOM_Actor (captive = the alias's actor, captives only): `Interact_UndressNoAnim`, `Interact_Undress`, `Interact_UndressAll`,
`Interact_UndressNoChoice`, `Interact_Strip`, `Interact_StripAll`, `Interact_StripNoChoice`, `SetShouldBeNaked`,
`UnsetShouldBeNaked`, `SetWearAll`, `HoldWeapons`, `HoldNoWeapons`, `WearArmor`, `WearNoArmor`, `HoldWeaponsAndWearArmor`,
`HoldNoWeaponsAndWearNoArmor`, `StripMaybeDrop`, `StripMaybeDropWeapons`, `StripMaybeDropArmor`,
`StripMaybeDropWeaponsAndArmor`, `StripMaybeDropAll`, `SetOldOutfit`, `EquipOutfit`, `TryWearClothes`, `UnequipAll`,
getter `is_naked`; events `OnObjectEquipped`, `OnObjectUnEquipped` (does nothing, as DoM), `OnItemAdded`, `OnItemRemoved`
(each event is queued once with `AddTask` and checked again on the main thread).
DOM_Mind: `SetShouldBeNakedSoft`. DOM_Equip: `CheckAndTransferOutfit`, `TransferOutfitIfSettings`, `TransferOutfitIfUnique`.
DOM_Keys: `DOMDoNPCDressUp`, `DOMDoNPCUnDress` (the [Redress] / [Undress] lines for an NPC that is not a slave).
Hot keys (`Input::Bind`): `stripkey` (order strip; with the modifier: rip off), `ripoffkey` (rip off - an NPC that is not a slave is undressed; with the modifier: order strip). Both unbound by default (-1).

All dialogue clothing calls found in `shims\src\*.psc` are covered: DOMRipSlaveTopic, DOMSlaveDressUp, DOMSlaveHoldNoWeapons,
DOMSlaveHoldWeapons, DOMSlaveShouldBeNaked, DOMSlaveShouldNotBeNaked, DOMSlaveStrip(empty fragment), DOMSlaveStripArmor,
DOMSlaveStripNew, DOMSlaveStripTopic, DOMSlaveStripWeapons, DOMSlaveStripWeaponsAndArmor, DOMSlaveTransferOutfit,
DOMSlaveWearArmor, DOMSlaveWearNoArmor, DOMNPCRedress, DOMNPCUndress.

## Registry / co-save

* The three orders are DoM's own factions, as registry ranks (all three are projected, so dialogue conditions and the panel see them): `DOMShouldBeNaked`, `DOMShouldWearArmor`, `DOMShouldHoldWeapons` (rank 1 / removed = DOM_Util.SetBoolFaction). No new Person field for them.
* `DOMShouldWearArmor` defaults to TRUE for a new slave in DoM (the faction is not read back): set once per captive (`kClothesInit`), from the clothes tick or the first clothing order. The same step unequips hand-held weapons (DOM_Mind.SetPersonality) and writes `DOMShouldNotWearGear`.
* Status ranks written after every change: `DOMIsNaked` (projected), `DOMHasWeapon`, `DOMHasBodyArmor`, `DOMHasShield`, `DOMHasArmor` (DoM's int values), `DOMNoOutfitFaction` (1 cleared by us, 2 already empty, 3 no outfit, 0 kept).
* `Person.bag`, `Person.oldOutfit` (PERS v2, above).

## Settings read (DoM keys, settings-schema.json; none added)

`StripAndDropToggle StripDeleteToggle StripLootToggle stripItemsToggle StripUnequippedToggle StripWeaponsToggle
StripShieldsToggle StripHeelsToggle StripUnderwearToggle StripJewelryToggle MaskPubicArea MaskFillHerUp neverStripFX
UseStripKeywords UseActorBundle OwnerGetsBundle NeverAutoEquip InstantEquipToggle InstantUnEquipToggle AllowSlavesGear
CleanUniqueOutfit CleanSpawnOutfit RestoreOutfitUnique RestoreOutfitSpawn RestoreOutfitAlways(not needed: on_release is
always true) MessageLevel4` (order notifications are shown only with "Show response messages", as DoM). Key settings
`stripkey`, `ripoffkey`.

## Contract decisions

* **Rip-off ("drop")**: with DoM's defaults every strippable clothing/armor piece and every weapon/ammo (worn or not: `StripUnequippedToggle` on), and torches, go **into the abuser's inventory = the player's** (`StripLootToggle`). `StripDeleteToggle` deletes; both off = dropped at the slave's feet. Not the bundle.
* **Kept on**: devices (DoM/ZaZ/DD/PAH/HSH/Defeat/SBC restraint keywords + the cuffs, gag and blindfold this plugin puts on), special items (wigs, hair-slot items), ignored items (unnamed / "OBody Nude"), and by the strip toggles: jewelry, underwear/lingerie, heels. `ForceEquip` puts such pieces back on.
* **Order strip** (`Interact_Strip`, `StripMaybeDrop*` with `StripAndDropToggle` off): items are only unequipped and stay in the slave's inventory.
* **Bundle**: DoM's `DOMInventoryBag` container placed at `DOMTonyMarker` (hidden cell), "<name>'s bundle", one per slave (`UseActorBundle`, default on). Items the orders forbid go in; allowed ones come back (best per slot). On release: to the player (`OwnerGetsBundle`), else back to the slave; a dead slave's bundle always goes to the player (the corpse is not touched). The bundle is then disabled and deleted.
* **Outfit**: DoM's transfer (`SetOutfit(DOMNothingOutfit)` + re-adding the worn items) and the restore on release are done ONLY for a base that is the captive's own (`Registry::kSharedBase` not set; for non-captives: dynamic or unique base). Shared base: the outfit is never touched (`DOMNoOutfitFaction` 0); the slave is kept naked per actor - its own equip events and every 3D load re-apply the orders - and items the engine put on from that outfit (`ExtraOutfitItem`) are only unequipped, never moved out of its inventory (no loot, no bundle), so a reload cannot duplicate them.
* **Re-checks**: `OnObjectEquipped` (item put on by the NPC/AI against the orders -> taken off), `OnItemAdded` (given/picked up -> by the rules), `OnItemRemoved` (status), inventory menu closed after a change (`TryEquipInventory`), and **every 3D load** of a captive with any restriction (silent equip pass). The 3D-load pass replaces DoM's `LocationEquipToggle` / `CellEquipToggle` re-checks (the port has no location event for slaves) and is what keeps a shared-base slave naked.
* **Obedience**: `WillObeyClothes(actor)` in Clothes.cpp answers every mind question (SetShouldBeNaked's WillObey/naivety/humiliation, Interact_Strip's StartUndressing, TryWearClothes' "dares to dress") with "obeys" until the mind is ported. DoM's branches that do not need the mind are kept: running away -> refuses (never true here: escape is not ported), bound/restrained (DOMHasRestrains, cuffs, arm devices) -> obeys.
* **Animation**: strip `DOMArrok_Undress_G1` (female) / `_G0` (male), dress `DOMZapRedress01` then ~2 s later `DOMZapRedress02` (DoM's Animations.json lists hold exactly these defaults), sent with `NotifyAnimationGraph` through `Captivity::AnimationAllowed` (the Amputee veto). As DoM: only when the slave can move (not tied/chained/restrained/cowering/caged/bagged/posing) and is not bound. A freshly captured slave cowers, so the first-dialogue strip plays no animation, as in DoM.

## First dialogue "naked" line (DOMSlaveStripNew), step by step

1. `DOM_Actor.Interact_UndressNoAnim(player)` -> `Clothes` (clothing defaults set up if the tick has not done it yet).
2. Not naked -> HUD "Ripping <name> off of <her> clothes" (DoM inserts the mood word; the mind is not ported).
3. `CheckAndSetOutfit`: own base -> the base outfit becomes `DOMNothingOutfit`, the worn pieces stay as ordinary inventory (`DOMNoOutfitFaction` 1, old outfit kept for the release); shared base -> left alone, logged.
4. Every item: strippable clothes/armor (worn or not), weapons, ammo, torches -> player's inventory; restraints/wigs/hair/jewelry/underwear/heels stay (put back on if needed). Shared base: outfit pieces only unequipped.
5. Status: `DOMIsNaked` 1, weapon/armor ranks 0.
6. `DOM_Actor.SetShouldBeNaked(player)`: she cowers in the capture pose = restrained -> obeys. HUD "<name> is already naked" (see deviations), `DOMShouldBeNaked` 1, `DOMShouldWearArmor` removed, `DOMShouldHoldWeapons` stays off; `DOMShouldNotWearGear`; the bundle is created (empty).
7. One equip pass by the orders (nothing left to take off), bundle check, status. Log: `clothes: <name> <id> equip pass (should be naked): naked order true, armor false, weapons false -> naked true, items 0x00`.
8. From now on: anything she or the engine puts on is taken off again (equip event), and on every 3D load the pass runs again.

Log lines to look for: `clothes: installed, 0 required form(s) missing ...`, `clothes: <name> <id> - clothing orders set up ...`,
`clothes: "Ripping ..."`, `clothes: <name> <id> ripped off by 00000014 -> naked true`, `clothes: <name> <id> - outfit of its own base set to ...`
or `... outfit left alone (transfer refused): its base is shared with other NPCs`, `clothes: bundle <id> made for ...`.

## Deviations and unsure points

* Status is updated synchronously (DoM sends it as an event, so in DoM `is_naked` was still false when `SetShouldBeNaked` ran right after the rip-off). Result: after the first-dialogue line the HUD says "<name> is already naked" instead of DoM's "<name> is being ripped-off of her clothes" + "<name> will go around naked". Behaviour is the same.
* DoM caches each item classification by ADDING keywords to the form (PO3). Here the cache keywords are only read (honoured if a plugin ships them); nothing is written to forms.
* DoM's own bugs ported as written: the hair/FX special-slot tests after `& 0x2FFF` (only hair slots 31/41 can match); `GetEquippedObject(0)` (left hand) used as "equipped ammo" (always none: every ammo stack gets an equip call, the last one wins); the circlet/head steps of the bundle look for the "bag" item in the slave's own inventory (a better circlet/hood she carries can push her helmet into the bundle); the arrow count in GetWeaponsFromContainer uses the bag's count of her own ammo; clothes `ArmorValue` uses the raw magic skill (not /100). Flagged in comments; changing any of them is an owner decision.
* The setters' own re-equip events (`SendOrderEquipInventoryRefresh` inside each should_* setter) are folded into the one equip pass each order makes at its end. DoM's `was_inventory_changed` short-cut is not kept (every pass runs; all passes are idempotent).
* Not ported (counted as "not ported" or simply absent): the answer lines `ChooseAnswerYes/No/Thanks/Strip` (DOM_Actor, dialogue-side, still unported natives - the clothing code does not call them); the paired undress animation of `Interact_Undress` (JSON "DOMUndress" with the abuser); the mind side (punishment reasons, arousal, shame/training, anger, kinks of being stripped); the bundle being dropped next to a waiting slave (`DropActorBundle`, behaviour hooks) and `DOMDoOpenInventoryBag`; `TryWearClothes` on every behaviour change (Captivity::SetBehaviour does not call clothes); the torch in pose 99; tools/whips of working/training/punishing slaves beyond the faction checks DoM makes in ShouldEquipWeapon/Shield; the alcohol-gift branch of `OnItemAdded` (now claimed by this module - the drink port must add it there); jewelry/gold status (`DOMHasJewelry`); `SetShameClothesStatus`; DD lockables are left to DD (not equipped by OnItemAdded, as DoM).
* `OnItemAdded/OnItemRemoved` of DOM_Actor are now "ported" for the unported-report: their alcohol branch is not.
* Unsure: whether the engine re-adds outfit pieces to a shared-base NPC on reload when they are gone; the port avoids the question by never moving them out. If the owner prefers looting them too, `KeepInInventory` in Clothes.cpp is the one switch.
* Unsure: `ActorEquipManager` is called with `queueEquip = false` (as Captivity's `Wear`) and "tight" = `forceEquip` (Papyrus `abPreventRemoval`).
* `Clothes::Busy` is checked by the panel route, but every operation finishes inside one call, so it is practically never true.
