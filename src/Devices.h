#pragma once

// Restraint devices: Diary of Mine 8.5.6f DOM_ZAZ (Z <line>, ZaZ Animation Pack, the plugin's own items, Leash
// Framework, Home Sweet Home, SBC, Defeat, Display Model) and DOM_ZAD (D <line>, Devious Devices), done natively, plus
// the device orders of DOM_Actor / DOM_Keys / DOM_Interactor (A / K / I <line>) the menus and the dialogue give.
// Contract: docs-bridges-contract.md. Every device keyword list of the plugin lives HERE (Clothes, Mind and the slave
// panel ask these functions); no other file names a device keyword.
//
// Soft dependencies only: ZaZ, Devious Devices, Leash, HSH, AYGAS, SBC, Defeat, Display Model may be missing; every
// form is looked up by its plugin's own FormID or by keyword EditorID at data load, a missing one is simply nullptr.
// Devious Devices' own API is reached only by a Papyrus call by name, and only when DD is loaded.
//
// Owner rule (26.11): restraints are never wardrobe. A device is put on only by the gag / blindfold / plug / cuffs /
// tie orders below; an order never takes off a device it did not put on itself (a worn Devious Devices item, a PAH
// collar, a ZaZ item from another mod stays worn).
//
// Everything runs on the main thread.
namespace CoD::Devices
{
	void Define();   // plugin load: shim handlers
	void Install();  // kDataLoaded, after Forms: resolve every form and keyword, the in-memory keyword additions, one log line
	void OnGame();   // new game / load

	[[nodiscard]] bool HasZaz();        // DOM_ZAZ.has_Zaz
	[[nodiscard]] int  ZazVersion();    // -1 none, 0 ZaZ 8, 1 ZaZ 8+, 2 ZaZ 9 (Z 430-436)
	[[nodiscard]] bool HasDD();         // DOM_ZAD.hasZad (Devious Devices - Assets.esm)
	[[nodiscard]] bool HasGSPoses();    // DOM_ZAZ.has_GSPoses

	// --- what an item is (Z 1227-1455, D 285-398, DOM_PAH 445) -----------------------------------------------------
	[[nodiscard]] bool IsItemRestraint(RE::TESForm* a_form);   // wrist, armbinder or yoke
	[[nodiscard]] bool IsItemCollar(RE::TESForm* a_form);
	[[nodiscard]] bool IsItemMouthGag(RE::TESForm* a_form);
	[[nodiscard]] bool IsItemBlindfold(RE::TESForm* a_form);
	[[nodiscard]] bool IsItemPlugAnal(RE::TESForm* a_form);
	[[nodiscard]] bool IsItemPlugVaginal(RE::TESForm* a_form);
	[[nodiscard]] bool IsItemDevice(RE::TESForm* a_form);      // any of the above or a generic device keyword
	[[nodiscard]] bool IsYoked(RE::TESForm* a_form);
	[[nodiscard]] bool IsWeaponPunishment(RE::TESForm* a_form);
	[[nodiscard]] bool IsFurnitureDevice(RE::TESObjectREFR* a_furniture);
	[[nodiscard]] bool HasFurnitureKeyword(RE::TESForm* a_form);  // DOM_ZAZ.hasKeywordFurniture (Z 1349)
	[[nodiscard]] bool IsMilkingDevice(RE::TESObjectREFR* a_furniture);
	[[nodiscard]] bool IsDDLockable(RE::TESForm* a_form);       // zad_Lockable / zad_InventoryDevice: only DD may take it off

	// --- what an actor wears (Z 1008-1174, 1457-1540, D 128-283) ---------------------------------------------------
	[[nodiscard]] bool WornMouthGag(RE::Actor* a_actor);   // ZaZ / DoM / DD gag
	[[nodiscard]] bool WornBlindfold(RE::Actor* a_actor);
	[[nodiscard]] bool WornCollar(RE::Actor* a_actor);
	[[nodiscard]] bool WornWrist(RE::Actor* a_actor);      // = wornCuffs
	[[nodiscard]] bool WornYoke(RE::Actor* a_actor);
	[[nodiscard]] bool WornArmbinder(RE::Actor* a_actor);
	[[nodiscard]] bool WornRestraints(RE::Actor* a_actor); // wrist, armbinder or yoke
	[[nodiscard]] bool WornLeash(RE::Actor* a_actor);
	[[nodiscard]] bool WornMagicLeash(RE::Actor* a_actor);
	[[nodiscard]] bool WornDevice(RE::Actor* a_actor);
	[[nodiscard]] bool WornPlugAnal(RE::Actor* a_actor);
	[[nodiscard]] bool WornPlugVaginal(RE::Actor* a_actor);
	[[nodiscard]] bool WornBelt(RE::Actor* a_actor);
	[[nodiscard]] bool WornDDPetSuit(RE::Actor* a_actor);
	[[nodiscard]] bool WornDDStraitJacket(RE::Actor* a_actor);
	[[nodiscard]] bool WornDDSuit(RE::Actor* a_actor);
	[[nodiscard]] bool WornDDDisableKick(RE::Actor* a_actor);
	[[nodiscard]] bool WornDDHumiliating(RE::Actor* a_actor);
	[[nodiscard]] bool WornDwarvenDevice(RE::Actor* a_actor);  // DOM_PAH.wornDwarvenDevice
	[[nodiscard]] bool WornCountsAsNaked(RE::Actor* a_actor);  // DOM_PAH.HasCountAsNaked
	[[nodiscard]] bool WornPahRestraint(RE::Actor* a_actor);   // DOM_PAH.wornRestraint (P 415)
	[[nodiscard]] bool WornPahLeash(RE::Actor* a_actor);       // DOM_PAH.wornLeash (P 425)
	[[nodiscard]] bool IsPahRestraint(RE::TESForm* a_form);    // DOM_PAH.hasKeywordRestraint (P 445)
	[[nodiscard]] bool WornArmsDevice(RE::Actor* a_actor);     // DOM_Actor.SetBondageDeviceStatus has_arms_device (A 4706)
	// her arms are held: a worn device that binds them (DD, ZaZ, HSH, SBC, PAH, the plugin's own) or the cuffs of an
	// order. No idle that needs the hands is played on her (Animations::Allowed), and our OAR modesty set does not cover
	[[nodiscard]] bool ArmsBound(RE::Actor* a_actor);
	// a captive's DOMHasArmsDevice flag (mirrored onto the actor: the OAR modesty set reads it) from what she wears
	// now; called on every equip / unequip of hers, so a device another mod (DD's own scripts) put on counts at once
	void RefreshArms(RE::Actor* a_actor);
	// the sheet flags first, then what is worn (Z 1008-1050: hasPlugAnal / hasPlugVaginal / hasBlindfold / hasMouthGag / hasCuffs)
	[[nodiscard]] bool HasMouthGag(RE::Actor* a_actor);
	[[nodiscard]] bool HasBlindfold(RE::Actor* a_actor);
	[[nodiscard]] bool HasCuffs(RE::Actor* a_actor);
	[[nodiscard]] bool HasPlug(RE::Actor* a_actor, bool a_vaginal);

	// --- the actor's worn device of a kind (Z 1542-1649) ------------------------------------------------------------
	[[nodiscard]] RE::TESForm* EquippedCuffs(RE::Actor* a_actor);
	[[nodiscard]] RE::TESForm* EquippedCollar(RE::Actor* a_actor);
	[[nodiscard]] RE::TESForm* EquippedGag(RE::Actor* a_actor);
	[[nodiscard]] RE::TESForm* EquippedBlindfold(RE::Actor* a_actor);

	// --- the items Diary of Mine puts on (Z 813-1006: ZaZ first, else the plugin's or the game's own) ---------------
	[[nodiscard]] RE::TESForm* Gag(int a_index);        // 1 cloth, 2 ball, 3 ring, other log (DOM_ZAZ.GetGag)
	[[nodiscard]] RE::TESForm* Blindfold(int a_index);  // 1 eye mask, 2 DD mesh, 3 mask 01, 4 hood, 5 execution hood, other DB hood
	[[nodiscard]] RE::TESForm* Plug(bool a_vaginal);    // DOMPlugAnal / DOMPlugVaginal
	[[nodiscard]] RE::TESForm* WristRope();             // DOMWristRope
	[[nodiscard]] RE::TESForm* CuffsRope();             // DOMCuffsRope

	// --- the cuff types of the cuffs menu (DOM_Actor.EnterCuffed itype) ---------------------------------------------
	enum class Cuffs : int { Back = 0, Front, Crossed, BoxTied, Yoke, Armbinder, None = -1 };
	[[nodiscard]] Cuffs       CuffsOf(RE::Actor* a_actor);  // the sheet flag set by the last cuff order, None
	[[nodiscard]] const char* CuffsName(Cuffs a_cuffs);

	// --- orders: a captive (DOM_Actor) or anyone else (the stranger branches of DOM_Keys / DOM_Interactor) ---------
	// a_item nullptr = DoM's default; a_abuser = who does it (the player from the menus and the dialogue)
	void PutGag(RE::Actor* a_actor, RE::TESForm* a_item, RE::Actor* a_abuser);   // K 3865 DOMDoGag / I 610 DoEquipGag
	void TakeGag(RE::Actor* a_actor, RE::Actor* a_abuser);                        // I 571 DoRemoveGag
	void PutBlindfold(RE::Actor* a_actor, RE::TESForm* a_item, RE::Actor* a_abuser);  // K 4545
	void TakeBlindfold(RE::Actor* a_actor, RE::Actor* a_abuser);                      // K 4572
	void PutPlug(RE::Actor* a_actor, bool a_vaginal, RE::Actor* a_abuser);            // K 4595
	void TakePlug(RE::Actor* a_actor, bool a_vaginal, RE::Actor* a_abuser);           // K 4630
	void TogglePlug(RE::Actor* a_actor, bool a_vaginal);                              // K 3846 DOMDoPlug
	// K 7619 DOMDoWearCuffs: the type on, or off again when that type is worn. False = refused (held, fleeing, a
	// device that is not ours is in the way)
	bool ToggleCuffs(RE::Actor* a_actor, Cuffs a_type);
	void Uncuff(RE::Actor* a_actor);  // K 7639 DOMDoUnCuff

	// DOM_Actor.SetBondageDeviceStatus (A 4687): the sheet flags DoM's dialogue reads, from what she wears. Clothes
	// calls it from ApplyEquipmentEffects (A 5774: "should be before naked status").
	void RefreshStatus(RE::Actor* a_actor);
	// Captivity::Release, before the slot is cleared: what the device orders put on comes off (DOM_Actor.ExitCuffed in
	// ReleaseOrDelete, A 1298); a device of another mod stays
	void OnRelease(RE::Actor* a_actor);
}
