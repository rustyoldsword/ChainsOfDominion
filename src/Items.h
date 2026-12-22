#pragma once

#include "Forms.h"
#include "legacy/Pump.h"

// Item and inventory helpers shared by Clothes, Devices and the DOM_EquipUtil / DOM_Equip library natives: Diary of
// Mine's DOM_EquipUtil (U <line>) and the item tests of DOM_Equip (E <line>), done on the engine's own data. Moved
// here from Clothes.cpp unchanged (the "DoM bug, fixed" notes travelled with them). Main thread.
namespace CoD::Gear
{
	inline constexpr std::uint32_t kSlotShield = 0x00000200;  // kSlotMask39

	inline RE::BGSKeywordForm* Keywords(RE::TESForm* a_form) { return a_form ? a_form->As<RE::BGSKeywordForm>() : nullptr; }

	inline bool HasKw(RE::TESForm* a_form, std::string_view a_editorID)
	{
		auto* keywords = Keywords(a_form);
		return keywords && keywords->HasKeywordString(a_editorID);
	}

	// any keyword whose EditorID contains a_part (SexLabUtil.HasKeywordSub)
	inline bool HasKwPart(RE::TESForm* a_form, std::string_view a_part)
	{
		auto* keywords = Keywords(a_form);
		if (!keywords) {
			return false;
		}
		for (std::uint32_t i = 0; i < keywords->numKeywords; ++i) {
			const auto* kw = keywords->keywords[i];
			if (kw && std::string_view(kw->GetFormEditorID()).find(a_part) != std::string_view::npos) {
				return true;
			}
		}
		return false;
	}

	inline bool HasAnyKw(RE::TESForm* a_form, std::initializer_list<std::string_view> a_editorIDs)
	{
		for (const auto id : a_editorIDs) {
			if (HasKw(a_form, id)) {
				return true;
			}
		}
		return false;
	}

	inline std::string_view FormName(RE::TESForm* a_form)
	{
		const char* name = a_form ? a_form->GetName() : nullptr;
		return name ? std::string_view(name) : std::string_view{};
	}

	// StringUtil.Find >= 0, which is case-insensitive (SKSE: BSFixedString). Port bug, fixed 18.12: this was case-
	// sensitive, so DoM's name tests ("panties", "heels", "lingerie" ...) missed every capitalised name ("Silk Panties")
	inline bool Contains(std::string_view a_text, std::string_view a_part) { return Lower(a_text).find(Lower(a_part)) != std::string::npos; }

	inline bool StartsWithI(std::string_view a_text, std::string_view a_prefix)  // Papyrus string == is case-insensitive
	{
		return a_text.size() >= a_prefix.size() && Lower(a_text.substr(0, a_prefix.size())) == Lower(a_prefix);
	}

	inline RE::TESObjectARMO* Armo(RE::TESForm* a_form) { return a_form ? a_form->As<RE::TESObjectARMO>() : nullptr; }
	inline bool               IsArmor(RE::TESForm* a_form) { return Armo(a_form) != nullptr; }  // isClothesOrArmor
	inline bool               IsShield(RE::TESForm* a_form) { return IsArmor(a_form) && HasKw(a_form, "ArmorShield"); }  // Armor.IsShield (SKSE)
	inline bool               IsCuirass(RE::TESForm* a_form) { return HasKw(a_form, "ArmorCuirass"); }
	inline int                Rating(RE::TESObjectARMO* a_armor) { return a_armor ? static_cast<int>(a_armor->armorRating / 100) : 0; }  // GetArmorRating
	inline std::uint32_t      Slots(RE::TESObjectARMO* a_armor) { return a_armor ? a_armor->GetSlotMask().underlying() : 0; }
	inline bool IsWeapon(RE::TESForm* a_form) { return a_form && a_form->Is(RE::FormType::Weapon); }
	inline bool IsAmmo(RE::TESForm* a_form) { return a_form && a_form->Is(RE::FormType::Ammo); }
	inline bool IsLight(RE::TESForm* a_form) { return a_form && a_form->Is(RE::FormType::Light); }
	inline bool IsWearable(RE::TESForm* a_form) { return IsArmor(a_form) || IsLight(a_form) || IsWeapon(a_form) || IsAmmo(a_form); }  // U 417
	inline bool IsClothes(RE::TESForm* a_form) { return IsArmor(a_form) && !IsShield(a_form) && Rating(Armo(a_form)) <= 0; }       // U 308
	inline bool IsArmorOrShield(RE::TESForm* a_form) { return IsArmor(a_form) && (Rating(Armo(a_form)) > 0 || IsShield(a_form)); }  // U 246
	inline bool IsWeaponOrShield(RE::TESForm* a_form) { return IsWeapon(a_form) || IsAmmo(a_form) || IsShield(a_form); }            // U 270

	inline int WeaponType(RE::TESObjectWEAP* a_weapon) { return a_weapon ? static_cast<int>(a_weapon->GetWeaponType()) : 0; }
	inline bool IsWeaponMissile(RE::TESForm* a_form)
	{
		const int t = WeaponType(a_form ? a_form->As<RE::TESObjectWEAP>() : nullptr);
		return IsWeapon(a_form) && (t == 7 || t == 9);
	}
	inline bool IsWeaponMelee(RE::TESForm* a_form)
	{
		const int t = WeaponType(a_form ? a_form->As<RE::TESObjectWEAP>() : nullptr);
		return IsWeapon(a_form) && t != 0 && t != 7 && t != 9;
	}
	inline bool IsCompatibleAmmo(RE::TESForm* a_form, int a_missileType)
	{
		if (a_missileType == 0) {
			return true;
		}
		auto* ammo = a_form ? a_form->As<RE::TESAmmo>() : nullptr;
		if (!ammo) {
			return false;
		}
		return (a_missileType == 7 && !ammo->IsBolt()) || (a_missileType == 9 && ammo->IsBolt());
	}

	inline bool IsItemSpecialNeverStrip(RE::TESForm* a_form)  // U 207
	{
		auto* armor = Armo(a_form);
		return armor && (Slots(armor) & 0xC0400802) != 0;
	}

	// ---------------------------------------------------------------------------------- inventory helpers
	struct Item
	{
		RE::TESBoundObject* object;
		std::int32_t        count;
	};

	inline std::vector<Item> Items(RE::TESObjectREFR* a_ref)  // GetNumItems / GetNthForm
	{
		std::vector<Item> out;
		if (!a_ref) {
			return out;
		}
		for (const auto& [object, count] : a_ref->GetInventoryCounts([](RE::TESBoundObject& a_obj) { return !a_obj.Is(RE::FormType::LeveledItem); })) {
			if (object && count > 0) {
				out.push_back({ object, count });
			}
		}
		return out;
	}

	inline std::int32_t Count(RE::TESObjectREFR* a_ref, RE::TESBoundObject* a_object)
	{
		if (!a_ref || !a_object) {
			return 0;
		}
		const auto counts = a_ref->GetInventoryCounts([a_object](RE::TESBoundObject& a_obj) { return &a_obj == a_object; });
		const auto it = counts.find(a_object);
		return it == counts.end() ? 0 : it->second;
	}

	inline bool Equipped(RE::Actor* a_actor, RE::TESForm* a_form)  // Actor.IsEquipped
	{
		auto* object = a_form ? a_form->As<RE::TESBoundObject>() : nullptr;
		if (!a_actor || !object) {
			return false;
		}
		const auto inventory = a_actor->GetInventory([object](RE::TESBoundObject& a_obj) { return &a_obj == object; });
		const auto it = inventory.find(object);
		return it != inventory.end() && it->second.second && it->second.second->IsWorn();
	}

	// the AI process still holds it in a hand (Actor.GetEquippedObject). It can outlive the inventory's worn marker:
	// a drawn bow unequipped at the capture stayed in the hand, was then moved to the bundle and became an invisible
	// bow the slave kept "holding" (18.12, Hunting Longbow in her hand, the item in her bundle)
	inline bool InHand(RE::Actor* a_actor, RE::TESForm* a_form)
	{
		if (!a_actor || !a_form) {
			return false;
		}
		return a_actor->GetEquippedObject(false) == a_form || a_actor->GetEquippedObject(true) == a_form;
	}

	// the inventory stack carries an outfit marker: the engine put it there from the actor's (base) outfit
	inline bool FromOutfit(RE::Actor* a_actor, RE::TESBoundObject* a_object)
	{
		const auto inventory = a_actor->GetInventory([a_object](RE::TESBoundObject& a_obj) { return &a_obj == a_object; });
		const auto it = inventory.find(a_object);
		if (it == inventory.end() || !it->second.second || !it->second.second->extraLists) {
			return false;
		}
		for (auto* list : *it->second.second->extraLists) {
			if (list && list->HasType(RE::ExtraDataType::kOutfitItem)) {
				return true;
			}
		}
		return false;
	}

	// Actor.GetWornForm(mask) (SKSE): the first worn armor that uses any slot of the mask
	inline RE::TESObjectARMO* WornForm(RE::Actor* a_actor, std::uint32_t a_mask)
	{
		if (!a_actor || !a_mask) {
			return nullptr;
		}
		for (auto& [object, data] : a_actor->GetInventory([](RE::TESBoundObject& a_obj) { return a_obj.IsArmor(); })) {
			auto* armor = object->As<RE::TESObjectARMO>();
			if (armor && data.first > 0 && data.second && data.second->IsWorn() && (Slots(armor) & a_mask) != 0) {
				return armor;
			}
		}
		return nullptr;
	}

	inline RE::TESObjectWEAP* EquippedWeapon(RE::Actor* a_actor)  // U 593
	{
		auto* right = a_actor->GetEquippedObject(false);
		if (auto* weapon = right ? right->As<RE::TESObjectWEAP>() : nullptr) {
			return weapon;
		}
		auto* left = a_actor->GetEquippedObject(true);
		return left ? left->As<RE::TESObjectWEAP>() : nullptr;
	}

	// DoM bug, fixed: DoM asked the LEFT HAND for the ammo (GetEquippedObject(0) as Ammo), which never holds any, so
	// a bow always valued 0.5 and the arrows were never compared; here the actor's equipped ammo
	inline RE::TESAmmo* LeftHandAmmo(RE::Actor* a_actor)
	{
		return a_actor ? a_actor->GetCurrentAmmo() : nullptr;
	}

	inline void EquipItem(RE::Actor* a_actor, RE::TESForm* a_form, bool a_tight)  // U 81 / 97
	{
		auto* object = a_form ? a_form->As<RE::TESBoundObject>() : nullptr;
		if (!a_actor || !object || Equipped(a_actor, object)) {
			return;
		}
		if (auto* manager = RE::ActorEquipManager::GetSingleton()) {
			manager->EquipObject(a_actor, object, nullptr, 1, nullptr, false, a_tight, false);
		}
	}

	inline void UnequipItem(RE::Actor* a_actor, RE::TESForm* a_form, bool a_tight)  // U 89 / 105
	{
		auto* object = a_form ? a_form->As<RE::TESBoundObject>() : nullptr;
		if (!a_actor || !object) {
			return;
		}
		const bool hand = InHand(a_actor, object);  // held but not marked worn: the hand still needs the unequip
		if (!hand && !Equipped(a_actor, object)) {
			return;
		}
		if (auto* manager = RE::ActorEquipManager::GetSingleton()) {
			manager->UnequipObject(a_actor, object, nullptr, 1, nullptr, false, a_tight, false, hand);  // a hand item: apply now
		}
	}

	inline void EquipLoose(RE::Actor* a, RE::TESForm* f) { EquipItem(a, f, false); }
	inline void EquipTight(RE::Actor* a, RE::TESForm* f) { EquipItem(a, f, true); }
	inline void UnequipLoose(RE::Actor* a, RE::TESForm* f) { UnequipItem(a, f, false); }
	inline void UnequipTight(RE::Actor* a, RE::TESForm* f) { UnequipItem(a, f, true); }

	// ------------------------------------------------------------------------ taking an item away (R6, audit 19.12)
	// The one rule for taking an item out of an actor's inventory: never UnequipItem and RemoveItem in the same frame.
	// Taking a weapon off makes the engine queue her best weapon straight back on, holding its inventory entry; a
	// RemoveItem in the same frame freed that entry and the queued equip crashed the game on it (Hunting Shortbow,
	// ActorEquipManager::EquipObject, 18.12). DoM made the two steps as separate frame-synced Papyrus calls, so they
	// never shared a frame. Here:
	// - RemoveItem alone for anything worn the normal way: RemoveItem takes an equipped item off itself;
	// - a "ghost" - a hand still holds it but the inventory entry is no longer marked worn (the invisible bow, 18.12) -
	//   only when the whole stack leaves: unequipped now (applied at once), removed on a later frame;
	// - a_wornCopyFirst (part of the stack leaves and DoM unequipped first, so the worn copy is not the one kept on):
	//   unequipped now, removed on a later frame. Moving spare copies (MoveToBag's count-1) does not set it.
	// The later step re-resolves both references by handle and skips when either is gone, the actor is dead or deleted,
	// or a save was loaded since (WorldSession epoch); it moves at most what she still has. Main thread.
	enum class Away : std::uint8_t
	{
		kDelete,  // RemoveItem(form, n)
		kStore,   // RemoveItem(form, n, true, other): into a_to (silent); no a_to = removed, as Papyrus does
		kDrop     // DropObject(form, n): at the actor's feet
	};

	inline void RemoveNow(RE::TESObjectREFR* a_from, RE::TESBoundObject* a_object, std::int32_t a_count, Away a_how, RE::TESObjectREFR* a_to)
	{
		switch (a_how) {
		case Away::kDelete:
			a_from->RemoveItem(a_object, a_count, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
			break;
		case Away::kStore:
			a_from->RemoveItem(a_object, a_count, RE::ITEM_REMOVE_REASON::kStoreInContainer, nullptr, a_to);
			break;
		case Away::kDrop:
			{
				const auto pos = a_from->GetPosition();
				const auto rot = a_from->GetAngle();
				a_from->RemoveItem(a_object, a_count, RE::ITEM_REMOVE_REASON::kDropping, nullptr, nullptr, &pos, &rot);
			}
			break;
		}
	}

	inline void RemoveLater(RE::Actor* a_actor, RE::TESBoundObject* a_object, std::int32_t a_count, Away a_how, RE::TESObjectREFR* a_to, bool a_ghost)
	{
		const auto actorHandle = a_actor->GetHandle();
		const auto toHandle = a_to ? a_to->GetHandle() : RE::ObjectRefHandle{};
		const bool hadTo = a_to != nullptr;
		const auto objectID = a_object->GetFormID();
		const auto epoch = WorldSession::Current();
		// one step after 100 ms on the main thread (a later frame); returns false = runs once
		DOMFW::RunEvery(std::chrono::milliseconds(100), [=] {
			auto  actor = actorHandle.get();
			auto* object = RE::TESForm::LookupByID<RE::TESBoundObject>(objectID);
			auto  to = hadTo ? toHandle.get() : RE::NiPointer<RE::TESObjectREFR>{};
			if (!WorldSession::Valid(epoch) || !actor || !object || actor->IsDeleted() || Forms::IsDeadState(actor.get()) || (hadTo && (!to || to->IsDeleted()))) {
				logger::info("gear: {:08X} - removal of {:08X} dropped (actor or target gone, dead, or a save was loaded)", actor ? actor->GetFormID() : 0, objectID);
				return false;
			}
			const auto n = std::min(a_count, Count(actor.get(), object));
			if (n <= 0) {
				return false;
			}
			if (a_ghost && InHand(actor.get(), object) && !Equipped(actor.get(), object)) {
				logger::info("gear: {:08X} still holds {:08X} - not moved this time", actor->GetFormID(), objectID);
				return false;
			}
			RemoveNow(actor.get(), object, n, a_how, to.get());
			return false;
		});
	}

	inline void TakeAway(RE::TESObjectREFR* a_from, RE::TESBoundObject* a_object, std::int32_t a_count, Away a_how, RE::TESObjectREFR* a_to = nullptr,
		bool a_wornCopyFirst = false, bool a_tight = false)
	{
		if (!a_from || !a_object || a_count <= 0) {
			return;
		}
		if (auto* actor = a_from->As<RE::Actor>()) {
			const bool whole = a_count >= Count(actor, a_object);
			const bool worn = Equipped(actor, a_object);
			const bool hand = InHand(actor, a_object);
			const bool ghost = whole && hand && !worn && !actor->IsPlayerRef();
			if (ghost || (a_wornCopyFirst && !whole && (worn || hand))) {
				UnequipItem(actor, a_object, a_tight);
				logger::info("gear: {:08X} - {:08X} unequipped now, taken away on a later frame ({})", actor->GetFormID(), a_object->GetFormID(),
					ghost ? "held but not worn" : "part of the stack");
				RemoveLater(actor, a_object, a_count, a_how, a_to, ghost);
				return;
			}
		}
		RemoveNow(a_from, a_object, a_count, a_how, a_to);
	}

	// ObjectReference.RemoveItem(form, n, true, other): into another container (silent), by the rule above
	inline void MoveItem(RE::TESObjectREFR* a_from, RE::TESBoundObject* a_object, std::int32_t a_count, RE::TESObjectREFR* a_to, bool a_tight = false)
	{
		if (a_to) {
			TakeAway(a_from, a_object, a_count, Away::kStore, a_to, false, a_tight);
		}
	}

	inline void UnequipHandheld(RE::Actor* a_actor)  // U 113
	{
		if (auto* shield = WornForm(a_actor, kSlotShield)) {
			UnequipLoose(a_actor, shield);
		}
		if (auto* right = a_actor->GetEquippedObject(false); right && right->Is(RE::FormType::Weapon)) {
			UnequipLoose(a_actor, right);
		}
		if (auto* left = a_actor->GetEquippedObject(true); left && left->Is(RE::FormType::Weapon)) {
			UnequipLoose(a_actor, left);
		}
		if (auto* ammo = LeftHandAmmo(a_actor)) {
			UnequipLoose(a_actor, ammo);
		}
	}

	// ---------------------------------------------------------------------------------------- values (U 443-588)
	inline float AV(RE::Actor* a_actor, RE::ActorValue a_value)
	{
		auto* owner = a_actor ? a_actor->AsActorValueOwner() : nullptr;
		return owner ? owner->GetActorValue(a_value) : 0.0f;
	}

	inline float MagicSkill(RE::Actor* a_actor)
	{
		float x = AV(a_actor, RE::ActorValue::kAlteration);
		for (const auto v : { RE::ActorValue::kConjuration, RE::ActorValue::kDestruction, RE::ActorValue::kIllusion, RE::ActorValue::kRestoration }) {
			x = std::max(x, AV(a_actor, v));
		}
		return x;
	}

	inline float ArmorValue(RE::Actor* a_actor, RE::TESObjectARMO* a_armor)
	{
		if (!a_armor) {
			return 0.0f;
		}
		float skill = 1.0f;
		if (a_actor) {
			if (IsShield(a_armor)) {
				skill = AV(a_actor, RE::ActorValue::kBlock) / 100.0f;
			} else {
				const auto type = a_armor->bipedModelData.armorType.get();
				if (type == RE::BIPED_MODEL::ArmorType::kLightArmor) {
					skill = AV(a_actor, RE::ActorValue::kLightArmor) / 100.0f;
				} else if (type == RE::BIPED_MODEL::ArmorType::kHeavyArmor) {
					skill = AV(a_actor, RE::ActorValue::kHeavyArmor) / 100.0f;
				} else {
					skill = MagicSkill(a_actor) / 100.0f;  // DoM bug, fixed: DoM did not divide the magic skill by 100
				}
			}
			skill = std::max(skill, 0.01f);
		}
		const float y = static_cast<float>(Rating(a_armor));
		const float x = (y + static_cast<float>(a_armor->GetGoldValue()) / 50.0f) * skill;
		return y <= 0.0f && x >= 1.0f ? 1.0f : x;
	}

	inline float ClothesValue(RE::TESObjectARMO* a_armor)
	{
		if (!a_armor) {
			return 0.0f;
		}
		return Rating(a_armor) > 1 ? 0.0f : static_cast<float>(a_armor->GetGoldValue()) / 50.0f;
	}

	inline float ShieldValue(RE::TESObjectARMO* a_armor)
	{
		return a_armor ? (static_cast<float>(Rating(a_armor)) + static_cast<float>(a_armor->GetGoldValue()) / 50.0f) / 10.0f : 0.0f;
	}

	inline float WeaponValue(RE::Actor* a_actor, RE::TESObjectWEAP* a_weapon)
	{
		if (!a_weapon) {
			return 0.0f;
		}
		float skill = 1.0f;
		if (a_actor) {
			const int type = WeaponType(a_weapon);
			if (type == 7 || type == 9) {
				auto* ammo = LeftHandAmmo(a_actor);
				if (!ammo || ammo->IsBolt() != (type == 9)) {
					return 0.5f;
				}
				skill = AV(a_actor, RE::ActorValue::kArchery) / 100.0f;
			} else if (type <= 4) {
				skill = AV(a_actor, RE::ActorValue::kOneHanded) / 100.0f;
			} else if (type <= 6) {
				skill = AV(a_actor, RE::ActorValue::kTwoHanded) / 100.0f;
			}
			skill = std::max(skill, 0.01f);
		}
		const float x = ((static_cast<float>(a_weapon->GetAttackDamage()) - 2.0f) * a_weapon->GetSpeed() * 5.0f + static_cast<float>(a_weapon->GetGoldValue()) / 50.0f) / 2.0f * skill;
		return x <= 1.0f ? 1.0f : x;
	}

	inline float AmmoValue(RE::Actor* a_actor, RE::TESAmmo* a_ammo)
	{
		if (!a_ammo) {
			return 0.0f;
		}
		if (auto* weapon = a_actor ? EquippedWeapon(a_actor) : nullptr) {
			const int type = WeaponType(weapon);
			if ((type == 7 && a_ammo->IsBolt()) || (type == 9 && !a_ammo->IsBolt())) {
				return 0.5f;
			}
		}
		const float x = a_ammo->GetRuntimeData().data.damage + static_cast<float>(a_ammo->GetGoldValue()) / 50.0f;
		return x <= 1.0f ? 1.0f : x;
	}
}
