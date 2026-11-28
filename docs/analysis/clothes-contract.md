# Slave clothing - behaviour contract (Diary of Mine 8.5.6f)

Source of every rule below. Line numbers: `mods\PAH Diary Of Mine\Scripts\Source\<script>.psc`.
A = DOM_Actor, E = DOM_Equip, U = DOM_EquipUtil, M = DOM_Mind, K = DOM_Keys, Z = DOM_ZAZ, D = DOM_ZAD.
Port: `src\Clothes.cpp` (section numbers of this file are quoted in its comments).

## 1. State

| State | Where DoM keeps it | Default for a new slave | Port |
|---|---|---|---|
| should_be_naked | M 16630 property, mirrored to faction `DOMShouldBeNaked` (rank 1 / removed, U `SetBoolFaction` = DOM_Util 481) | false (M 957) | registry rank `DOMShouldBeNaked` (projected) |
| should_wear_armor | M 16659, faction `DOMShouldWearArmor` | **true** (M 958) - the faction is NOT read back for slaves (M 1101-1110) | registry rank `DOMShouldWearArmor`; set to 1 once per captive (Person flag `kClothesInit`) |
| should_hold_weapons | M 16690, faction `DOMShouldHoldWeapons`; the getter is also true for `DOMShouldFightForPlayer` / `DOMPlayerEnemyFaction` (M 16693-16700); "override" = the plain value (M 16686) | false (M 959); a new slave's hand-held items are unequipped (M 1113 `UnequipHandheld`, U 113) | registry ranks |
| is_naked | A 4004, faction `DOMIsNaked`; = no strippable item worn in body/head/hands/feet (E 2507 `HasEquippedClothes`, PAH "counts as naked" keyword excepted) | computed | registry rank `DOMIsNaked`, recomputed after every change (A 5769 `OnApplyEquipmentEffects`) |
| has_weapon / has_body_armor / has_shield / has_armor | A 4380/4467/4502/4487, int factions `DOMHasWeapon` etc. (values U 467-588, U 621-690) | computed | registry ranks, same values |
| `DOMShouldNotWearGear` | E 2582, set from M 1184: naked slave (or creature) -> member; else only if `AllowSlavesGear` is off | | registry rank |
| outfit | E 2765-2851, faction `DOMNoOutfitFaction` (1 cleared by DoM, 2 already DOMNothingOutfit, 3 none, 0 kept), `old_outfit` on the alias (A 14596) | | registry rank + `Person.oldOutfit` |
| bundle (inventory bag) | A 5131 `the_bag_inventory`: a `DOMInventoryBag` container placed at `DOMTonyMarker` in the hidden cell `AAADOMTestTony` (E 185), named "<name>'s bundle" | created on first use when `UseActorBundle` (default on) | `Person.bag` (FormID of the placed container) |

## 2. Classification of an item (E 2123-2316, E 1529-1870, U 207-439)

* **wearable** = armor, light, weapon, ammo (U 417).
* **ignore** (never touched): armor named "" or containing "OBody Nude" (E 1780). Cached on the form with keywords `DOMIsIgnore`/`DOMNotIgnore` when `UseStripKeywords` (E 2170).
* **special** (kept on, re-equipped tight): wigs (E 1908: keyword `ArmorMaterialKSWigs`, name prefixes KSSMP/[KS]/[HG]/[HH]/[SG]/[FUSE]/"YD "/[BDOR Hair]) or an armor whose slot mask **& 0x2FFF** is exactly hair (31), long hair (41) or both (E 1797). DoM also tests slots 48/50-55/60/61 there, but after the `& 0x2FFF` mask those tests can never match - ported as is (such items are usually unnamed and so "ignore" anyway).
* **device** (kept on): armor carrying any restraint keyword - DoM's own `DOMIsDevice DOMWornDevice DOMWornGag DOMWornBlindfold DOMWornWrist DOMWornYoke DOMWornArmbinder DOMWornCollar DOMWornPlugAnal DOMWornPlugVaginal`, ZaZ `zbfWorn*` (device, gag, blindfold, wrist, yoke, elbows, collar, plugs), Devious Devices `zad_Lockable zad_InventoryDevice zad_DeviousGag zad_DeviousCuffsFront zad_DeviousArmCuffs zad_DeviousPlugAnal zad_DeviousPlugVaginal zad_DeviousArmbinder zad_DeviousArmbinderElbow zad_DeviousYoke`, `dse_PlugAnal`, PAH `PAHRestraint PAHRestraintLeash`, HSH `PHHSHWornDevice PHHSHWornWrist PHHSHWornYoke`, `DefeatWornDevice`, SBC `sbcWornWrist sbcWornCollar` (Z 1330-1428, D 285-399, DOM_PAH 445).
* **to be stripped** (E 2257, E 1529): non-armor -> yes. Shield -> `StripShieldsToggle`. Keywords `DOMNoStrip`/`DOMAlwaysStrip` (cache). Else: ignore/special/device -> no; SexLab "NoStrip" keyword -> no, "AlwaysStrip" -> yes; jewelry (keywords `JewelryExpensive VendorItemJewelry ArmorJewelry ClothingJewelry`) -> no unless `StripJewelryToggle`; lingerie (`ClothingLingerie`, underwear keywords, name contains lingerie/panties/panty/underwear/stocking/nightie/garter/bikini/" bra ") -> only if `StripUnderwearToggle`; heels (`ClothingHeels` or name contains "heels") -> only if `StripHeelsToggle`; else yes.
* clothes vs armor: clothes = armor, not a shield (`ArmorShield` keyword), armor rating 0 (U 308).

## 3. "Rip off" - where the clothes go

`Interact_UndressNoAnim(abuser)` (A 16959), `Interact_Undress` (A 16931, + paired undress animation + answer line), `Interact_UndressAll` (A 16968):
1. already naked -> "<name> is already naked", stop.
2. `mind.StartUndressingForced` (M 19968): training/arousal (mind - not ported) and the notification "Ripping <mood> <name> off of <her> clothes".
3. `StripAndDrop` (A 15184) / `StripAndDropAll` (A 15289): first `CheckAndSetOutfit` (section 6), then every inventory item:
   * armor (A 15154): ignore -> untouched; special -> force-equipped; device -> force-equipped (stays); not to be stripped -> force-equipped; **unequipped** armor is taken too when `StripUnequippedToggle` (default **on**); then `DropItem`.
   * weapon / ammo (A 15140 / 15126): only with `StripWeaponsToggle` (default on), equipped or (with StripUnequipped) not; then `DropItem`.
   * other items: only with `stripItemsToggle` (default off).
   * `DropItem` (A 15072): `StripDeleteToggle` -> deleted; else **`StripLootToggle` (default on) -> into the abuser's inventory (the player's)**; else dropped on the ground at the slave's feet.
   * "All" variant (A 15107): also items that are not "to be stripped" (jewelry, underwear, heels).
4. status update (A 5750).

So with default settings ripping-off moves every strippable piece of clothing/armor and every weapon/ammo of the slave into the **player's** inventory; restraints, wigs/hair, body/FX items stay on.

## 4. Orders (should_* setters)

* `SetShouldBeNaked(abuser)` (A 17967): running away -> refuses; bound/restrained (`is_bounded` A 4571: restrained state, cuffs, arm device) -> obeys; else `mind.WillObey(2,-15,...)` or naivety/humiliation roll. Refusal: punishment reason "does not want to go around naked" (or "already naked and doesn't like it"), `ChooseAnswerNo`, angry, should_be_naked = false. Creatures that are already naked: `SetShouldBeNakedSoft`. Obeys: `ChooseAnswerYes`; not naked -> "<name> is being ripped-off of <her> clothes" (bound) or "<name> starts undressing"; naked -> "<name> is already naked"; should_be_naked = true, should_wear_armor = false, should_hold_weapons = false (each setter, M 16630-16712, moves the matching items to the bundle: section 5); `SendOrderEquipInventory(do_anim)` -> A 5233 `EquipInventoryNow`: strip animation when not naked (A 8352 `Anim_Strip`: only if it can move and is not bound); then "<name> will go around naked".
* `UnsetShouldBeNaked` (A 18032): should_be_naked = false (clothes come back from the bundle), re-equip with animation; "Thanks" answer if it was naked and has clothes.
* `SetWearAll` (A 18048): naked false, armor true, weapons true, bundle check, re-equip.
* `HoldWeapons` / `HoldNoWeapons` / `WearArmor` / `WearNoArmor` / `HoldWeaponsAndWearArmor` / `HoldNoWeaponsAndWearNoArmor` (A 14647-14785), with their notifications ("hastily equips her weapons", "agrees but doesn't have any suitable weapon", "hastily puts on her armor", ...).
* `StripMaybeDrop*` (A 14787-14841): sets the flags; with `StripAndDropToggle` (default off) rips off as section 3, else `StripMore*` (A 14951-15070): unequips "loose" and **keeps the items in the slave's inventory**.
* `Interact_Strip` (A 16979, order, not forced): naked -> "already naked"; tied -> "<name> is restrained and can't move enough to undress!"; `mind.StartUndressing` (may refuse); strip animation; `StripMaybeDrop`. `Interact_StripAll` (A 17011): same with `StripMaybeDropAll`.
* panel menu (K 6180 `DOMDoClothesMenu`): 0 Undress (rip-off), 1 UndressAll, 2 Strip, 3 StripAll, 4 toggle naked (K 6752), 5 WearAll, 6 toggle weapons (K 6790), 7 toggle armor (K 6815). Refused while the slave flees (cowers).

## 5. Bundle (A 5166-5230, E 209-830)

`CheckInventoryBag`: bundle off -> its content is given back and it is deleted. Else
* send (A 5182): weapons/ammo/shields -> bundle (equipped ones too when weapons are not allowed; else only spare copies); clothes -> bundle (equipped too when naked); armor that is to be stripped -> bundle (equipped too when armor is not allowed).
* get back (A 5193): weapons allowed -> best melee, best missile weapon + best matching ammo from the bundle (the worse own one goes in); armor allowed and not naked -> best body/hands/feet/head/circlet armor; armor+weapons -> best shield; armor not allowed and not naked -> best clothes per slot.
* on release (A 1243 `EmptyInventoryBag`): bundle content -> the owner/player (`OwnerGetsBundle`, default on) else back to the slave.
* DoM bugs ported as they are: the circlet / head steps of E 590-625 and E 693-725 look for the "bag" item in the slave's own inventory, so a better circlet/hood in her inventory can push her helmet into the bundle.

## 6. Outfit (E 2765-2851, A 14596-14636)

Every strip starts with `CheckAndSetOutfit` -> `TransferOutfitIfSettings`: already processed (`DOMNoOutfitFaction` present) -> nothing; `OutfitIsToBeCleared` (CleanUniqueOutfit / CleanSpawnOutfit, both default on) -> `CheckAndTransferOutfit`: remember the worn items, **`Actor.SetOutfit(DOMNothingOutfit)` - this writes the ACTOR BASE** - re-add/re-equip the remembered items so they become ordinary inventory, rank 1. Not cleared: rank 0/2/3. The old outfit is kept for the release, where `RestoreOutfit` (E 2853) gives it back (or picks one by love/resignation).

**Port rule:** the outfit is cleared and restored only when the base is the captive's own (`Registry::kSharedBase` not set). For a shared base the outfit is never touched: the slave is kept naked per actor (re-strip on its equip events and on every 3D load), and items the engine put on from that outfit (`ExtraOutfitItem`) are only unequipped, never moved out of its inventory (no loot, no bundle), so a reload cannot duplicate them.

## 7. When the rules are re-applied

* `OnObjectEquipped` (A 5028): an item the slave put on by itself that is not ignore/device/special/light/tool -> `EquipItemWearable` with the current flags (unequips it again when not allowed). `OnObjectUnEquipped` (A 5072): nothing.
* `OnItemAdded` (A 4939): a wearable item that is not a DD lockable -> equipped by the rules (when the inventory menu is open only with `InstantEquipToggle`, default on). `OnItemRemoved` (A 4990): status update; with the menu open and `InstantUnEquipToggle` (off) re-equip all.
* closing the inventory (A 4930 `CloseInventory` -> A 18100 `TryEquipInventory`): re-equip by the rules (a naked slave that "dares" may dress - mind).
* location change (A 1987, `LocationEquipToggle` on) / cell load (A 1977, `CellEquipToggle` off): re-equip by the rules without animation.
* behaviour change (A 18164 `TryWearClothes`).

## 8. Equip rules (E 869-1530)

For each inventory item, `EquipItemWearable`: not wearable / ignore -> nothing; special -> equip tight; device -> equip tight unless a device/special already holds the slot; else `EquipItemForm` (skipped for armor/weapons/ammo when `NeverAutoEquip` or `DOMNoAutoEquip`, unless just captured or the order bypasses it):
* armor: a device in its slot -> nothing; shield -> only when `ShouldEquipShield` (not cuffed, tied, kneeling, posing, working, punishing, training, jailed, sweeping, masturbating), worn only when weapons AND armor are allowed (best by `ShieldValue`), else unequipped; **naked -> everything that is to be stripped is unequipped, the rest is (re)equipped**; armor not allowed -> clothes kept/equipped (best `ClothesValue`), armor unequipped; armor allowed -> best by `ArmorValue` per slot.
* weapon: not when cuffed/tied/kneeling/... (E 2407); unequipped when weapons are not allowed; else the best by `WeaponValue`.
* ammo: unequipped when weapons are not allowed; else equipped.
* torch: only in pose 99.
Returned bits (clothes 1, armor 2, shield 4, weapon 8, ammo 16, cuirass 32, jewelry 64) feed `has_*_in_inventory`.
