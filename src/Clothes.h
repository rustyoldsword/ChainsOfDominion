#pragma once

// A slave's clothes: Diary of Mine's DOM_Actor / DOM_Equip / DOM_Mind clothing behaviour (strip, stay naked, wear
// armour, hold weapons, dress again, the bundle, the outfit) done natively on the same actor. Every rule is in
// docs-clothes-contract.md (section numbers in the comments of Clothes.cpp). The three orders live where DoM's
// dialogue reads them: the factions DOMShouldBeNaked / DOMShouldWearArmor / DOMShouldHoldWeapons (registry ranks).
// Nothing here writes to an actor base shared with other NPCs (Registry::kSharedBase).
namespace CoD::Clothes
{
	void Define();   // plugin load: shim handlers
	void Install();  // kDataLoaded: forms, one log line

	// --- orders, as the dialogue and the slave panel give them (main thread, captives only) ---
	void SetNaked(RE::Actor* a_actor, bool a_naked);  // DOM_Actor.SetShouldBeNaked / UnsetShouldBeNaked
	void ToggleWeapons(RE::Actor* a_actor);           // DOM_Keys.DOMDoHoldWeapons
	void ToggleArmor(RE::Actor* a_actor);             // DOM_Keys.DOMDoWearArmor
	void WearAll(RE::Actor* a_actor);                 // DOM_Actor.SetWearAll
	void DressAgain(RE::Actor* a_actor);              // the panel's Dress: naked order off, armor order back on
	void OpenBundle(RE::Actor* a_actor);              // DOM_Actor.OpenInventoryBag (the bundle as a container)
	void RipOff(RE::Actor* a_actor, bool a_all);      // DOM_Actor.Interact_Undress / Interact_UndressAll
	void OrderStrip(RE::Actor* a_actor, bool a_all);  // DOM_Actor.Interact_Strip / Interact_StripAll
	[[nodiscard]] bool Busy(RE::Actor* a_actor);      // DoM's equip_inventory_busy: the clothes menu refuses
	void TryWearClothes(RE::Actor* a_actor, bool a_anim);  // DOM_Actor.TryWearClothes: the equip pass a mood change asks for
	void EquipNow(RE::Actor* a_actor, bool a_anim, const char* a_why);  // DOM_Actor.SendOrderEquipInventory: the pass of the current orders
	// DOM_Actor.SendOrderEquipInventoryForced: every piece on whatever the orders say (EquipInventory() defaults); a_msg,
	// when set, is the "covering self" punishment reason for a slave that should be naked or is running away
	void EquipForced(RE::Actor* a_actor, const std::string& a_msg, bool a_anim);
	// the sex and bathing code (MindSex.cpp): DOM_Mind's should_* property setters (M 16634 / 16663 / 16700) change the
	// three orders without a refusal, then the equip pass of the new orders runs (worn devices stay on)
	void SetOrders(RE::Actor* a_actor, bool a_naked, bool a_armor, bool a_weapons, bool a_anim, const char* a_why);
	// DOM_Actor.Interact_StripNoChoice / Interact_UndressNoChoice (A 16998 / 16943): strip without a refusal (devices stay)
	void StripNoRefusal(RE::Actor* a_actor, RE::Actor* a_abuser, bool a_anim, bool a_forced);

	// Captivity::Release, before the slot is cleared: the bundle goes to the player (or back), the outfit is restored
	void OnRelease(RE::Actor* a_actor);

	void OnGame();      // new game / load
	void OnPostLoad();  // the next tick re-applies the rules to every loaded captive
	void Tick();        // main thread, about once a second
	// DOM_Actor's status setters (A 4680-4842 Set*Status, 5750 ApplyEquipmentEffects) and its clothing flags
	// (has_shame_clothes A 4517, has_lingerie 4529, has_heels 4542), for the leftovers port
	void RefreshStatus(RE::Actor* a_actor);
	[[nodiscard]] bool WearsShameClothes(RE::Actor* a_actor);
	[[nodiscard]] bool WearsLingerie(RE::Actor* a_actor);
	[[nodiscard]] bool WearsHeels(RE::Actor* a_actor);
	// DOM_Interactor.DressUpNPC / UnDressNPC (I 497 / 522) of an actor that is not a captive: the outfit and the inventory
	// through the rules of the order (a_naked: nothing; else armor, no weapons), then DOMIsNaked by what is worn
	void DressNpc(RE::Actor* a_actor, bool a_naked);
}
