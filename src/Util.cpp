#include "Util.h"

#include "Devices.h"
#include "Forms.h"
#include "Items.h"
#include "MindState.h"
#include "Personality.h"
#include "Registry.h"
#include "Shim.h"
#include "Vm.h"
#include "legacy/Pump.h"

#include <numbers>
#include <random>

// Diary of Mine 8.5.6f DOM_Util.psc (U) and DOM_EquipUtil.psc (EU), line numbers in the comments. FindSplitPoint,
// SendMessage and SendMessage2 stay with Diary.cpp (the message boxes).
namespace CoD::Util
{
	namespace
	{
		using namespace Gear;

#include "UtilTestPoses.inl"

		std::mt19937& Rng()
		{
			static std::mt19937 rng{ std::random_device{}() };
			return rng;
		}
		float RandomFloat() { return std::uniform_real_distribution<float>(0.0f, 1.0f)(Rng()); }  // Utility.RandomFloat()
		int   RandomInt(int a_min, int a_max) { return a_max <= a_min ? a_min : std::uniform_int_distribution<int>(a_min, a_max)(Rng()); }

		std::string Name(RE::TESForm* a_form)
		{
			const char* name = a_form ? a_form->GetName() : nullptr;
			return name ? name : "";
		}

		// Papyrus string == and StringUtil.Find are case-insensitive
		std::size_t FindI(std::string_view a_text, std::string_view a_part, std::size_t a_from = 0)
		{
			if (a_part.empty() || a_from > a_text.size()) {
				return a_part.empty() ? std::min(a_from, a_text.size()) : std::string::npos;
			}
			return Lower(a_text).find(Lower(a_part), a_from);
		}

		// Papyrus float to string: "1.500000"
		std::string Num(float a_value) { return std::format("{:.6f}", a_value); }

		bool IsInterior(RE::TESObjectREFR* a_ref)
		{
			auto* cell = a_ref ? a_ref->GetParentCell() : nullptr;
			return cell && cell->IsInteriorCell();
		}

		float Distance(RE::TESObjectREFR* a, RE::TESObjectREFR* b) { return a->GetPosition().GetDistance(b->GetPosition()); }

		bool IsTogetherWithFast(RE::TESObjectREFR* a_subject, RE::TESObjectREFR* a_object, float a_distance)  // U 11
		{
			if (!a_subject || !a_object) {
				return false;
			}
			if (IsInterior(a_object)) {
				return IsInterior(a_subject) && a_subject->GetParentCell() == a_object->GetParentCell() && Distance(a_subject, a_object) < a_distance;
			}
			if (IsInterior(a_subject) || a_subject->GetWorldspace() != a_object->GetWorldspace()) {
				return false;
			}
			return Distance(a_subject, a_object) < a_distance;
		}

		float ObjectDistance(RE::TESObjectREFR* a_subject, RE::TESObjectREFR* a_object)  // U 38
		{
			if (!a_subject || !a_object) {
				return -1.0f;
			}
			if (IsInterior(a_object)) {
				return IsInterior(a_subject) && a_subject->GetParentCell() == a_object->GetParentCell() ? Distance(a_subject, a_object) : -1.0f;
			}
			if (IsInterior(a_subject) || a_subject->GetWorldspace() != a_object->GetWorldspace()) {
				return -1.0f;
			}
			return Distance(a_subject, a_object);
		}

		int WeatherType(RE::Actor* a_actor)  // U 131: Weather.GetClassification, -2 inside
		{
			if (!a_actor || IsInterior(a_actor)) {
				return -2;
			}
			auto* sky = RE::Sky::GetSingleton();
			auto* weather = sky ? sky->currentWeather : nullptr;
			if (!weather) {
				return -1;
			}
			using F = RE::TESWeather::WeatherDataFlag;
			const auto flags = weather->data.flags;
			if (flags.any(F::kPleasant)) {
				return 0;
			}
			if (flags.any(F::kCloudy)) {
				return 1;
			}
			if (flags.any(F::kRainy)) {
				return 2;
			}
			if (flags.any(F::kSnow)) {
				return 3;
			}
			return -1;
		}

		// --- facing and placing (U 233-264); Papyrus angles are degrees, Math.Sin / Cos take degrees
		float Deg(float a_radians) { return a_radians * 180.0f / std::numbers::pi_v<float>; }
		float Rad(float a_degrees) { return a_degrees * std::numbers::pi_v<float> / 180.0f; }

		float HeadingAngle(RE::TESObjectREFR* a_ref, RE::TESObjectREFR* a_other)  // ObjectReference.GetHeadingAngle
		{
			const auto d = a_other->GetPosition() - a_ref->GetPosition();
			float angle = Deg(std::atan2(d.x, d.y)) - Deg(a_ref->GetAngleZ());
			while (angle > 180.0f) {
				angle -= 360.0f;
			}
			while (angle < -180.0f) {
				angle += 360.0f;
			}
			return angle;
		}

		void SetAngleZ(RE::Actor* a_actor, float a_degrees)  // akRef.SetAngle(X, Y, Z)
		{
			Vm::CallNative(a_actor, "SetAngle", Vm::Callback{}, Deg(a_actor->GetAngleX()), Deg(a_actor->GetAngleY()), a_degrees);
		}

		void Face(RE::Actor* a_actor, RE::Actor* a_other, float a_extra)  // U 233 FaceActor / U 238 BackActor
		{
			if (a_actor && a_other) {
				SetAngleZ(a_actor, Deg(a_actor->GetAngleZ()) + HeadingAngle(a_actor, a_other) + a_extra);
			}
		}

		void MoveToFront(RE::Actor* a_actor, RE::Actor* a_other, float a_distance, float a_side)  // U 252 / 259
		{
			if (!a_actor || !a_other) {
				return;
			}
			const float az = Rad(Deg(a_other->GetAngleZ()));
			// DoM bug, fixed: the side step was added as (cos, sin) (U 263), which is not at a right angle to the facing
			// direction except at 45 degrees; the side direction of a heading (sin, cos) is (cos, -sin)
			const float x = a_distance * std::sin(az) + a_side * std::cos(az);
			const float y = a_distance * std::cos(az) - a_side * std::sin(az);
			Vm::CallNative(a_actor, "MoveTo", Vm::Callback{}, static_cast<RE::TESObjectREFR*>(a_other), x, y, 1.0f, false);
		}

		// --- tags (U 268-351)
		std::vector<std::string> Split(std::string_view a_tags)
		{
			std::vector<std::string> out;
			std::size_t              start = 0;
			for (;;) {
				const auto comma = a_tags.find(',', start);
				out.emplace_back(a_tags.substr(start, comma == std::string_view::npos ? std::string_view::npos : comma - start));
				if (comma == std::string_view::npos) {
					break;
				}
				start = comma + 1;
			}
			return out;
		}

		int NumberOfTags(std::string_view a_tags) { return a_tags.empty() ? 0 : static_cast<int>(std::min<std::size_t>(Split(a_tags).size(), 128)); }  // U 289

		std::string TagByIndex(int a_index, std::string_view a_tags)  // U 312
		{
			if (a_tags.empty()) {
				return {};
			}
			// DoM bug, fixed: a negative index asked for a random tag but read the count into an undeclared variable
			// (U 317); here it is a random tag of the list, as the comment there says
			const auto tags = Split(a_tags);
			if (a_index < 0) {
				a_index = RandomInt(0, NumberOfTags(a_tags) - 1);
			}
			return a_index >= 0 && a_index < static_cast<int>(tags.size()) && a_index < 128 ? tags[static_cast<std::size_t>(a_index)] : std::string{};
		}

		std::string ReplaceText(std::string_view a_src, std::string_view a_find, std::string_view a_repl)  // U 803: the first match only
		{
			const auto i = FindI(a_src, a_find);
			if (i == std::string::npos) {
				return std::string(a_src);
			}
			return std::string(a_src.substr(0, i)) + std::string(a_repl) + std::string(a_src.substr(std::min(a_src.size(), i + a_find.size())));
		}

		std::string Pad(std::string_view a_s, int a_len, bool a_lead)  // U 895 LeadString / U 913 TailString
		{
			std::string s(a_s.substr(0, a_len > 0 ? std::min<std::size_t>(a_s.size(), static_cast<std::size_t>(a_len)) : 0));
			const std::string spaces(static_cast<std::size_t>(std::max<int>(0, a_len - static_cast<int>(s.size()))), ' ');
			return a_lead ? spaces + s : s + spaces;
		}

		std::string Times(std::string_view a_header, int a_n, std::string_view a_one, std::string_view a_many)  // U 544-569
		{
			if (a_n == 1) {
				return std::string(a_header) + std::string(a_one);
			}
			return a_n > 1 ? std::format("{}{}{}", a_header, a_n, a_many) : std::string{};
		}

		std::string PluginName(RE::TESForm* a_form)  // U 862
		{
			if (!a_form) {
				return {};
			}
			const auto id = a_form->GetFormID();
			if ((id >> 24) == 0xFF) {
				return "Runtime-created";
			}
			const auto* file = a_form->GetFile(0);
			return file ? std::string(file->GetFilename()) : std::string{};
		}

		bool IsCuteGSPose(int a_pose)  // U 1035
		{
			static constexpr int cute[] = { 1, 2, 3, 5, 10, 14, 17, 20, 23, 24, 25, 26, 27, 28, 29, 34, 35, 36, 38, 39, 41, 42, 43, 44, 47, 49, 50, 51, 57, 91, 93,
				94, 96, 101, 103, 118, 121, 123, 124, 143, 149, 167, 171, 180, 181, 183, 200, 201, 202, 203, 204, 206, 208, 214, 215, 230, 231, 232, 235, 245,
				246, 256, 257, 260, 261, 271, 275, 276, 279, 288, 295, 298, 299, 304, 306, 308, 310, 311, 315, 316, 323, 325, 334, 336, 337, 340, 342, 344,
				346, 348, 356, 363, 364, 378, 382, 388, 389, 394, 395, 401, 402, 451, 452, 454, 462, 464, 465, 478, 487, 489 };
			return std::ranges::find(cute, a_pose) != std::end(cute);
		}

		std::string Rival(RE::Actor*) { return {}; }  // U 623: rivals are not ported (DOM_Actor.GetMyRival / GetMeRival)

		// --- DOM_EquipUtil (EU) beyond Items.h
		bool IsPotion(RE::TESForm* f) { return f && f->Is(RE::FormType::AlchemyItem); }                                    // EU 11
		bool IsPotionOrIngredient(RE::TESForm* f) { return f && (f->Is(RE::FormType::AlchemyItem) || f->Is(RE::FormType::Ingredient)); }  // EU 22

		float AlcoholLevel(RE::TESForm* a_form)  // EU 36: by name, the first match of the list wins
		{
			if (!IsPotionOrIngredient(a_form)) {
				return 0.0f;
			}
			static constexpr std::pair<std::string_view, float> drinks[] = { { "Ale", 1.0f }, { "Mead", 1.2f }, { "Matze", 1.4f }, { "Black-Briar Reserve", 1.5f },
				{ "Argonian Bloodwine", 2.5f }, { "Bloodwine", 2.4f }, { "Spiced Wine", 2.2f }, { "Wine", 2.0f }, { "Shein", 2.1f }, { "Brandy", 3.5f },
				{ "Flin", 4.0f }, { "Sujamma", 4.2f }, { "Rum", 4.5f }, { "Velvet LeChance", 6.0f }, { "White-Gold Tower", 6.0f }, { "Cliff Racer", 6.0f } };
			const auto name = Name(a_form);
			for (const auto& [part, level] : drinks) {
				if (FindI(name, part) != std::string::npos) {
					return level;
				}
			}
			return 0.0f;
		}

		bool IsArmorSlot(RE::TESForm* a_form, std::uint32_t a_slot) { return IsArmor(a_form) && (Slots(Armo(a_form)) & a_slot) != 0; }  // EU 224

		int UnequipWeapon(RE::Actor* a_actor)  // EU 136
		{
			int bits = 0;
			if (auto* weapon = EquippedWeapon(a_actor)) {
				UnequipLoose(a_actor, weapon);
				bits += 8;
			}
			if (auto* ammo = LeftHandAmmo(a_actor)) {
				UnequipLoose(a_actor, ammo);
				bits += 16;
			}
			return bits;
		}

		RE::TESObjectARMO* EquippedShield(RE::Actor* a_actor)  // Actor.GetEquippedShield
		{
			auto* left = a_actor ? a_actor->GetEquippedObject(true) : nullptr;
			auto* armor = left ? left->As<RE::TESObjectARMO>() : nullptr;
			return armor ? armor : WornForm(a_actor, kSlotShield);
		}

		int UnequipShield(RE::Actor* a_actor)  // EU 151
		{
			if (auto* shield = EquippedShield(a_actor)) {
				UnequipLoose(a_actor, shield);
				return 4;
			}
			return 0;
		}

		int EquipShield(RE::Actor* a_actor)  // EU 160: the best shield of her inventory
		{
			auto* current = EquippedShield(a_actor);
			auto* best = current;
			float bestValue = current ? ArmorValue(a_actor, current) : 0.0f;  // as DoM: the worn one by ArmorValue, the others by ShieldValue
			bool  changed = false;
			for (const auto& item : Items(a_actor)) {
				auto* armor = Armo(item.object);
				if (armor && armor != best && IsShield(armor) && !Devices::IsItemDevice(armor)) {
					const float x = ShieldValue(armor);
					if (x > bestValue) {
						best = armor;
						bestValue = x;
						changed = true;
					}
				}
			}
			if (changed) {
				EquipLoose(a_actor, best);
			}
			return best ? 4 : 0;
		}

		float MagicActorValue(RE::Actor* a_actor)  // EU 443 (the raw skill, as DoM)
		{
			return a_actor ? MagicSkill(a_actor) : 0.0f;
		}

		float WornArmorValue(RE::Actor* a_actor, std::uint32_t a_slot) { return ArmorValue(a_actor, WornForm(a_actor, a_slot)); }  // EU 642-680

		float HasEquippedWeapon(RE::Actor* a_actor)  // EU 621: right hand first
		{
			for (const bool left : { false, true }) {
				auto* object = a_actor ? a_actor->GetEquippedObject(left) : nullptr;
				if (auto* weapon = object ? object->As<RE::TESObjectWEAP>() : nullptr) {
					return WeaponValue(a_actor, weapon);
				}
			}
			return 0.0f;
		}

		void PrintCurrentEquipment(RE::Actor* a_actor)  // EU 704
		{
			if (!a_actor) {
				return;
			}
			auto* base = a_actor->GetActorBase();
			if (auto* outfit = base ? base->defaultOutfit : nullptr) {
				logger::info("DOM_EquipUtil: PrintCurrentEquipment {} outfit={:08X} # items={}", a_actor->GetDisplayFullName(), outfit->GetFormID(), outfit->outfitItems.size());
				for (auto* part : outfit->outfitItems) {
					logger::info("DOM_EquipUtil:   outfit part {} equipped={}", Name(part), Equipped(a_actor, part));
				}
			}
			const auto items = Items(a_actor);
			logger::info("DOM_EquipUtil: PrintCurrentEquipment {} inventory # items={}", a_actor->GetDisplayFullName(), items.size());
			for (const auto& item : items) {
				auto* armor = Armo(item.object);
				logger::info("DOM_EquipUtil:   {} {} equipped={}{}", armor ? "armor" : "item", Name(item.object), Equipped(a_actor, item.object),
					armor ? std::format(" mask={:X}", Slots(armor) & 0x2FFF) : std::string{});
			}
		}
	}

	// ============================================================================================== factions
	bool IsContentFaction(const RE::TESFaction* a_faction)
	{
		const auto* file = a_faction ? a_faction->GetFile(0) : nullptr;
		return file && file->GetFilename() == kContent;
	}

	int RawRank(RE::Actor* a_actor, RE::TESFaction* a_faction)
	{
		if (!a_actor || !a_faction) {
			return Registry::kNotMember;
		}
		if (IsContentFaction(a_faction)) {
			return Registry::Rank(a_actor, a_faction);
		}
		const auto rank = Forms::FactionRank(a_actor, a_faction);
		return rank && *rank != -1 ? *rank : Registry::kNotMember;
	}

	bool InFaction(RE::Actor* a_actor, RE::TESFaction* a_faction)
	{
		if (!a_actor || !a_faction) {
			return false;
		}
		return IsContentFaction(a_faction) ? Registry::In(a_actor, a_faction) : Forms::InFaction(a_actor, a_faction);
	}

	void SetRawRank(RE::Actor* a_actor, RE::TESFaction* a_faction, int a_rank)
	{
		if (!a_actor || !a_faction) {
			return;
		}
		if (IsContentFaction(a_faction)) {
			Registry::SetRank(a_actor, a_faction, a_rank);
		} else {
			Forms::SetFaction(a_actor, a_faction, a_rank);
		}
	}

	void RemoveFromFaction(RE::Actor* a_actor, RE::TESFaction* a_faction)  // U 100
	{
		if (!a_actor || !a_faction || !InFaction(a_actor, a_faction)) {
			return;
		}
		if (IsContentFaction(a_faction)) {
			Registry::Remove(a_actor, a_faction);
		} else {
			Forms::RemoveFaction(a_actor, a_faction);
		}
	}

	int GetFactionRank(RE::Actor* a_actor, RE::TESFaction* a_faction)  // U 378
	{
		if (!a_faction || !a_actor) {
			return 0;
		}
		const int x = RawRank(a_actor, a_faction);
		if (x < 0) {
			return InFaction(a_actor, a_faction) ? 256 + x : 0;
		}
		return x;
	}

	float GetFactionRankFloat(RE::Actor* a_actor, RE::TESFaction* a_faction)  // U 407
	{
		if (!InFaction(a_actor, a_faction)) {
			return 0.0f;
		}
		const float x = static_cast<float>(RawRank(a_actor, a_faction));
		return x < 0.0f ? 256.0f + x : x;
	}

	float GetFactionRankDate(RE::Actor* a_actor, RE::TESFaction* a_days, RE::TESFaction* a_months, RE::TESFaction* a_years)  // U 393
	{
		if (!InFaction(a_actor, a_days)) {
			return 0.0f;
		}
		float x = static_cast<float>(RawRank(a_actor, a_days));
		for (auto* f : { a_months, a_years }) {
			if (InFaction(a_actor, f)) {
				x += static_cast<float>(RawRank(a_actor, f));
			}
		}
		return x;
	}

	void SetFactionRank(RE::Actor* a_actor, RE::TESFaction* a_faction, int a_rank)  // U 418
	{
		if (!a_faction || !a_actor) {
			return;
		}
		if (a_rank > 0) {
			SetRawRank(a_actor, a_faction, std::min(a_rank, 127));
		} else {
			RemoveFromFaction(a_actor, a_faction);
		}
	}

	void SetFactionRankFloat(RE::Actor* a_actor, RE::TESFaction* a_faction, float a_value)  // U 436
	{
		if (!a_actor || !a_faction) {
			return;
		}
		if (a_value == 0.0f) {
			RemoveFromFaction(a_actor, a_faction);
			return;
		}
		a_value = std::min(a_value, 256.0f);
		int rank = static_cast<int>(a_value + 0.5f);
		if (rank > 127) {
			rank -= 256;  // 250 -> -6, 128 -> -128
		}
		SetRawRank(a_actor, a_faction, rank);
	}

	void SetBoolFaction(RE::Actor* a_actor, RE::TESFaction* a_faction, bool a_on)  // U 481
	{
		if (a_on) {
			SetRawRank(a_actor, a_faction, 1);
		} else {
			RemoveFromFaction(a_actor, a_faction);
		}
	}

	// ================================================================================================= texts
	std::string ConvertIDToHex(std::uint32_t a_id) { return std::format("{:08x}", a_id); }

	std::string FormIDString(const RE::TESForm* a_form) { return a_form ? ConvertIDToHex(a_form->GetFormID()) : std::string{}; }

	std::string FeelingsLine(RE::Actor* a_actor, std::string_view a_line, RE::TESFaction* a_faction)  // U 571
	{
		const int rank = RawRank(a_actor, a_faction);
		return rank <= 0 ? std::string{} : std::format("{}{}\n", a_line, rank);
	}

	std::string FeelingsLineInt(std::string_view a_line, int a_rank) { return a_rank <= 0 ? std::string{} : std::format("{}{}\n", a_line, a_rank); }  // U 579

	std::string FeelingsLine2(RE::Actor* a_actor, std::string_view a_line1, RE::TESFaction* a_faction1, std::string_view a_line2, RE::TESFaction* a_faction2,
		bool a_header)  // U 592 / 609
	{
		const int rank = std::max(0, RawRank(a_actor, a_faction1));
		if (rank >= 100) {
			if (const int rank2 = RawRank(a_actor, a_faction2); rank2 > 0) {
				return std::format("{}{}\n", a_line2, rank2);
			}
		}
		if (rank <= 0 && !a_header) {
			return {};
		}
		return std::format("{}{}\n", a_line1, rank);
	}

	std::string LocationName(RE::Actor* a_actor)  // U 62
	{
		if (!a_actor) {
			return "the wilderness";
		}
		const auto cellName = [a_actor]() -> std::string {
			auto* cell = a_actor->GetParentCell();
			const char* name = cell ? cell->GetName() : nullptr;
			return name && *name ? name : "the wilderness";
		};
		auto* location = a_actor->GetCurrentLocation();
		const char* name = location ? location->GetName() : nullptr;
		return name && *name ? std::string(name) : cellName();
	}

	float RandG1() { return 0.25f * (RandomFloat() + RandomFloat() + RandomFloat() + RandomFloat()); }    // U 746
	float RandG50() { return 12.5f * (RandomFloat() + RandomFloat() + RandomFloat() + RandomFloat()); }   // U 741
	float RandG100() { return 25.0f * (RandomFloat() + RandomFloat() + RandomFloat() + RandomFloat()); }  // U 736
	float Random3G() { return 34.0f * (RandomFloat() + RandomFloat() + RandomFloat()) - 1.0f; }           // U 731

	// ================================================================================================ actors
	void CalmActorFast(RE::Actor* a_actor)  // U 216 (U 197 CalmActor is the same with Wait(1.0) between the steps)
	{
		if (!a_actor) {
			return;
		}
		Vm::CallNative(a_actor, "StopCombatAlarm", Vm::Callback{});
		if (a_actor->IsInCombat()) {
			Vm::CallNative(a_actor, "StopCombat", Vm::Callback{});
		}
		if (a_actor->AsActorState()->IsWeaponDrawn()) {
			Vm::CallNative(a_actor, "SheatheWeapon", Vm::Callback{});
		}
		// U 227: DoM called StartSneaking on a sneaking actor, which keeps her sneaking; nothing is done for sneaking here
	}

	bool WeaponOut(RE::Actor* a_actor)
	{
		const auto* state = a_actor ? a_actor->AsActorState() : nullptr;
		return state && state->GetWeaponState() != RE::WEAPON_STATE::kSheathed;
	}

	void AfterSheathe(RE::Actor* a_actor, const char* a_why, std::function<void()> a_then)
	{
		if (!a_actor || !WeaponOut(a_actor)) {
			a_then();
			return;
		}
		a_actor->DrawWeaponMagicHands(false);
		logger::info("util: {:08X} weapon out - put away before {}", a_actor->GetFormID(), a_why);
		const auto handle = a_actor->GetHandle();
		auto       left = std::make_shared<int>(15);  // 15 x 100 ms
		auto       then = std::make_shared<std::function<void()>>(std::move(a_then));
		DOMFW::RunEvery(std::chrono::milliseconds(100), [handle, left, then] {
			auto actor = handle.get();
			if (actor && WeaponOut(actor.get()) && --*left > 0) {
				return true;
			}
			if (actor && WeaponOut(actor.get())) {
				logger::info("util: {:08X} weapon still out after 1.5 s - the animation plays anyway", actor->GetFormID());
			}
			(*then)();
			return false;
		});
	}

	float FormAlcoholLevel(RE::TESForm* a_form) { return AlcoholLevel(a_form); }  // EU 36, for the drinks (Rest)

	void StandUpActorFast(RE::Actor* a_actor)  // U 174 (U 148 StandUpActor adds Wait(2.0))
	{
		if (!a_actor) {
			return;
		}
		using S = RE::SIT_SLEEP_STATE;
		const auto state = a_actor->AsActorState()->GetSitSleepState();
		if (state == S::kWantToSit || state == S::kWaitingForSitAnim || state == S::kIsSitting || state == S::kWantToStand) {
			if (state != S::kWantToStand) {
				a_actor->NotifyAnimationGraph(RE::BSFixedString("ExitChairFront"));
			}
			return;
		}
		if (state == S::kWantToSleep || state == S::kWaitingForSleepAnim || state == S::kIsSleeping || state == S::kWantToWake) {
			if (state != S::kWantToWake) {
				a_actor->NotifyAnimationGraph(RE::BSFixedString("ExitBed"));
			}
			return;
		}
		if (a_actor->IsOnMount()) {
			Vm::CallNative(a_actor, "Dismount", Vm::Callback{});
		}
	}

	// ================================================================================================ natives
	void Define()
	{
		using C = Shim::Call;
		const auto U = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Util", a_fn, std::move(a_handler)); };
		const auto A = [](C& c, std::size_t i) { return c.Arg<RE::Actor*>(i); };
		const auto F = [](C& c, std::size_t i) { return c.Arg<RE::TESFaction*>(i); };
		const auto S = [](C& c, std::size_t i) { return c.Arg<std::string>(i); };

		// GetLocalFormID, ConvertIDToHex, FacetToModifier, ModifierToFacet, IsSmallKink: Personality.cpp (the generator needs them)
		U("LogUtil", [S](C& c) { logger::info("DOM_Util: {}", S(c, 0)); });
		U("IsTogetherWithFast", [](C& c) { c.Return(IsTogetherWithFast(c.Arg<RE::TESObjectREFR*>(0), c.Arg<RE::TESObjectREFR*>(1), c.Arg<float>(2))); });
		U("GetObjectDistance", [](C& c) { c.Return(ObjectDistance(c.Arg<RE::TESObjectREFR*>(0), c.Arg<RE::TESObjectREFR*>(1))); });
		U("GetLocationName", [A](C& c) { c.Return(LocationName(A(c, 0))); });
		U("GetLocationTypeName", [](C& c) {  // U 91
			const int type = c.Arg<std::int32_t>(0);
			c.Return(std::string(type == 1 ? "dungeon" : type == 2 ? "city" : "wilderness"));
		});
		U("RemoveFromFaction", [A, F](C& c) { RemoveFromFaction(A(c, 0), F(c, 1)); });
		U("DiffAsString", [](C& c) {  // U 110
			const float x2 = c.Arg<float>(0), x1 = c.Arg<float>(1);
			c.Return(x2 >= x1 ? "+" + Num(x2 - x1) : "-" + Num(x1 - x2));
		});
		U("AddStringsWithComma", [S](C& c) { c.Return(S(c, 0).empty() ? S(c, 1) : S(c, 0) + ", " + S(c, 1)); });  // U 117
		U("getMax", [](C& c) { c.Return(std::max(c.Arg<float>(0), c.Arg<float>(1))); });                          // U 124
		U("GetWeatherType", [A](C& c) { c.Return(static_cast<std::int32_t>(WeatherType(A(c, 0)))); });
		U("StandUpActor", [A](C& c) { StandUpActorFast(A(c, 0)); });  // the 2 s Wait cannot be made by a native: the caller does not wait
		U("StandUpActorFast", [A](C& c) { StandUpActorFast(A(c, 0)); });
		U("CalmActor", [A](C& c) { CalmActorFast(A(c, 0)); });  // as StandUpActor: without the waits
		U("CalmActorFast", [A](C& c) { CalmActorFast(A(c, 0)); });
		U("FaceActor", [A](C& c) { Face(A(c, 0), A(c, 1), 0.0f); });
		U("BackActor", [A](C& c) { Face(A(c, 0), A(c, 1), 180.0f); });
		U("FrontActor", [A](C& c) {  // U 243: 64 units in front of the other, then facing it
			auto* actor = A(c, 0);
			auto* other = A(c, 1);
			MoveToFront(actor, other, 64.0f, 0.0f);
			if (actor && other) {
				// after the move the actor stands in front of the other: it faces it when turned to the other's heading + 180
				SetAngleZ(actor, Deg(other->GetAngleZ()) + 180.0f);
			}
		});
		U("MoveToFrontActor", [A](C& c) { MoveToFront(A(c, 0), A(c, 1), c.Arg<float>(2), 0.0f); });
		U("MoveToFrontActorSide", [A](C& c) { MoveToFront(A(c, 0), A(c, 1), c.Arg<float>(2), c.Arg<float>(3)); });
		U("AddTag", [S](C& c) {  // U 268
			const auto tags = S(c, 0), value = S(c, 1);
			c.Return(value.empty() ? tags : tags.empty() ? value : tags + "," + value);
		});
		U("HasTag", [S](C& c) {  // U 278
			const auto tags = c.Arg<std::vector<std::string>>(0);
			const auto tag = S(c, 1);
			c.Return(!tag.empty() && std::ranges::any_of(tags, [&tag](const std::string& t) { return Lower(t) == Lower(tag); }));
		});
		U("StringHasTag", [S](C& c) { c.Return(FindI(S(c, 0), S(c, 1)) != std::string::npos); });  // U 282
		U("GetNumberOfTags", [S](C& c) { c.Return(static_cast<std::int32_t>(NumberOfTags(S(c, 0)))); });
		U("GetTagByIndex", [S](C& c) { c.Return(TagByIndex(c.Arg<std::int32_t>(0), S(c, 1))); });
		U("IsSmallReason", [](C& c) { c.Return(c.Arg<std::int32_t>(0) < 12); });  // U 355
		U("IsVeryImportantReason", [](C& c) { c.Return(c.Arg<std::int32_t>(0) > 24); });  // U 362
		U("GetFactionRank", [A, F](C& c) { c.Return(static_cast<std::int32_t>(GetFactionRank(A(c, 0), F(c, 1)))); });
		U("GetFactionRankDate", [A, F](C& c) { c.Return(GetFactionRankDate(A(c, 0), F(c, 1), F(c, 2), F(c, 3))); });
		U("GetFactionRankFloat", [A, F](C& c) { c.Return(GetFactionRankFloat(A(c, 0), F(c, 1))); });
		U("SetFactionRank", [A, F](C& c) { SetFactionRank(A(c, 0), F(c, 1), c.Arg<std::int32_t>(2)); });
		U("SetFactionRankFloat", [A, F](C& c) { SetFactionRankFloat(A(c, 0), F(c, 1), c.Arg<float>(2)); });
		U("GetFactionRankInt", [A, F](C& c) {  // U 453
			auto* actor = A(c, 0);
			auto* faction = F(c, 1);
			c.Return(static_cast<std::int32_t>(InFaction(actor, faction) ? RawRank(actor, faction) : 0));
		});
		U("SetFactionRankInt", [A, F](C& c) {  // U 461
			const int rank = c.Arg<std::int32_t>(2);
			if (rank <= 0) {
				RemoveFromFaction(A(c, 0), F(c, 1));
			} else {
				SetRawRank(A(c, 0), F(c, 1), rank);
			}
		});
		U("SetIntFaction", [A, F](C& c) { SetFactionRank(A(c, 0), F(c, 1), c.Arg<std::int32_t>(2)); });  // U 471 = U 418
		U("SetBoolFaction", [A, F](C& c) { SetBoolFaction(A(c, 0), F(c, 1), c.Arg<bool>(2)); });
		U("GetInFactionAsInt", [A, F](C& c) { c.Return(static_cast<std::int32_t>(InFaction(A(c, 0), F(c, 1)) ? 1 : 0)); });  // U 489
		U("SetInFactionAsInt", [A, F](C& c) { SetBoolFaction(A(c, 0), F(c, 1), c.Arg<std::int32_t>(2) > 0); });             // U 496
		U("DOMTimesMessage", [S](C& c) { c.Return(Times(S(c, 0), c.Arg<std::int32_t>(1), "once", " times")); });
		U("DOMTimesSlavesMessage", [S](C& c) { c.Return(Times(S(c, 0), c.Arg<std::int32_t>(1), "one slave", " slaves")); });
		U("DOMTimesOtherSlavesMessage", [S](C& c) { c.Return(Times(S(c, 0), c.Arg<std::int32_t>(1), "one other slave", " other slaves")); });
		U("DOMFeelingsLine", [A, F, S](C& c) { c.Return(FeelingsLine(A(c, 0), S(c, 1), F(c, 2))); });
		U("DOMFeelingsLineInt", [S](C& c) { c.Return(FeelingsLineInt(S(c, 1), c.Arg<std::int32_t>(2))); });
		U("DOMFeelingsHeaderLine", [A, F, S](C& c) { c.Return(std::format("{}{}\n", S(c, 1), RawRank(A(c, 0), F(c, 2)))); });  // U 586
		U("DOMFeelingsLine2", [A, F, S](C& c) { c.Return(FeelingsLine2(A(c, 0), S(c, 1), F(c, 2), S(c, 3), F(c, 4), false)); });
		U("DOMFeelingsHeaderLine2", [A, F, S](C& c) { c.Return(FeelingsLine2(A(c, 0), S(c, 1), F(c, 2), S(c, 3), F(c, 4), true)); });
		U("GetRivalMessage", [](C& c) { c.Return(Rival(c.SelfActor())); });
		U("GetOldFriendMessage", [](C& c) { c.Return(std::string{}); });  // U 638: old friends are not ported (DOM_Actor.GetOldFriend)
		U("Random3G", [](C& c) { c.Return(Random3G()); });
		U("RandG100", [](C& c) { c.Return(RandG100()); });
		U("RandG50", [](C& c) { c.Return(RandG50()); });
		U("RandG1", [](C& c) { c.Return(RandG1()); });
		U("RandomizePc", [](C& c) { c.Return(RandomFloat() * 0.24f + 0.88f); });  // U 951
		U("ReplaceText", [S](C& c) { c.Return(ReplaceText(S(c, 0), S(c, 1), S(c, 2))); });
		U("GetPluginName", [](C& c) { c.Return(PluginName(c.Arg<RE::TESForm*>(0))); });
		U("GetFormIDString", [](C& c) { c.Return(FormIDString(c.Arg<RE::TESForm*>(0))); });
		U("LeadString", [S](C& c) { c.Return(Pad(S(c, 0), c.Arg<std::int32_t>(1), true)); });
		U("TailString", [S](C& c) { c.Return(Pad(S(c, 0), c.Arg<std::int32_t>(1), false)); });
		U("AddIndefiniteArticle", [S](C& c) { c.Return(Mind::AddIndefiniteArticle(S(c, 0))); });
		U("IsCuteGSPose", [](C& c) { c.Return(IsCuteGSPose(c.Arg<std::int32_t>(0))); });
		U("GetTestPose", [](C& c) { c.Return(TestPose(c.Arg<std::int32_t>(0))); });
		U("QueueNiNodeUpdate", [A](C& c) {  // U 2195
			auto* actor = A(c, 0);
			if (actor && actor->Is3DLoaded() && !actor->IsOnMount()) {
				Vm::CallNative(actor, "QueueNiNodeUpdate", Vm::Callback{});
			}
		});

		// ------------------------------------------------------------------------------------- DOM_EquipUtil
		const auto E = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_EquipUtil", a_fn, std::move(a_handler)); };
		const auto I = [](C& c, std::size_t i) { return c.Arg<RE::TESForm*>(i); };
		E("LogEquipUtil", [S](C& c) { logger::info("DOM_EquipUtil: {}", S(c, 0)); });
		E("IsPotion", [I](C& c) { c.Return(IsPotion(I(c, 0))); });
		E("IsPotionOrIngredient", [I](C& c) { c.Return(IsPotionOrIngredient(I(c, 0))); });
		E("GetAlcoholLevel", [I](C& c) { c.Return(AlcoholLevel(I(c, 0))); });
		E("EquipItemTight", [A, I](C& c) { EquipTight(A(c, 0), I(c, 1)); });
		E("UnEquipItemTight", [A, I](C& c) { UnequipTight(A(c, 0), I(c, 1)); });
		E("EquipItemLoose", [A, I](C& c) { EquipLoose(A(c, 0), I(c, 1)); });
		E("UnEquipItemLoose", [A, I](C& c) { UnequipLoose(A(c, 0), I(c, 1)); });
		E("UnequipHandheld", [A](C& c) { if (auto* a = A(c, 0)) { UnequipHandheld(a); } });
		E("UnEquipWeapon", [A](C& c) { c.Return(static_cast<std::int32_t>(UnequipWeapon(A(c, 0)))); });
		E("UnEquipShield", [A](C& c) { c.Return(static_cast<std::int32_t>(UnequipShield(A(c, 0)))); });
		E("EquipShield", [A](C& c) { c.Return(static_cast<std::int32_t>(EquipShield(A(c, 0)))); });
		E("IsItemSpecialNeverStrip", [I](C& c) { c.Return(IsItemSpecialNeverStrip(I(c, 0))); });
		E("isArmorSlot", [I](C& c) { c.Return(IsArmorSlot(I(c, 0), static_cast<std::uint32_t>(c.Arg<std::int32_t>(1)))); });
		E("isArmorOrShield", [I](C& c) { c.Return(IsArmorOrShield(I(c, 0))); });
		E("isWeaponOrShield", [I](C& c) { c.Return(IsWeaponOrShield(I(c, 0))); });
		E("IsAShield", [I](C& c) { c.Return(IsShield(I(c, 0))); });
		E("isClothesOrArmor", [I](C& c) { c.Return(IsArmor(I(c, 0))); });
		E("isClothes", [I](C& c) { c.Return(IsClothes(I(c, 0))); });
		E("isWeaponOrAmmo", [I](C& c) { c.Return(IsWeapon(I(c, 0)) || IsAmmo(I(c, 0))); });
		E("isWeapon", [I](C& c) { c.Return(IsWeapon(I(c, 0))); });
		E("isWeaponMissile", [I](C& c) { c.Return(IsWeaponMissile(I(c, 0))); });
		E("isCompatibleAmmo", [I](C& c) { c.Return(IsCompatibleAmmo(I(c, 0), c.Arg<std::int32_t>(1))); });
		E("isWeaponMelee", [I](C& c) { c.Return(IsWeaponMelee(I(c, 0))); });
		E("isWeaponAmmo", [I](C& c) { c.Return(IsAmmo(I(c, 0))); });
		E("isWearable", [I](C& c) { c.Return(IsWearable(I(c, 0))); });
		E("GetMagicActorValue", [A](C& c) { c.Return(MagicActorValue(A(c, 0))); });
		E("WeaponValue", [A](C& c) { c.Return(WeaponValue(A(c, 0), c.Arg<RE::TESObjectWEAP*>(1))); });
		E("AmmoValue", [A](C& c) { c.Return(AmmoValue(A(c, 0), c.Arg<RE::TESAmmo*>(1))); });
		E("ArmorValue", [A](C& c) { c.Return(ArmorValue(A(c, 0), c.Arg<RE::TESObjectARMO*>(1))); });
		E("ClothesValue", [](C& c) { c.Return(ClothesValue(c.Arg<RE::TESObjectARMO*>(0))); });
		E("ShieldValue", [](C& c) { c.Return(ShieldValue(c.Arg<RE::TESObjectARMO*>(0))); });
		E("GetEquippedWeapon", [A](C& c) { c.Return(A(c, 0) ? EquippedWeapon(A(c, 0)) : nullptr); });
		E("GetEquippedNecklace", [A](C& c) { c.Return(static_cast<RE::TESForm*>(WornForm(A(c, 0), 0x00000020))); });  // EU 601
		E("GetEquippedWrist", [A](C& c) { c.Return(static_cast<RE::TESForm*>(WornForm(A(c, 0), 0x00000008))); });     // EU 610
		E("HasEquippedWeapon", [A](C& c) { c.Return(HasEquippedWeapon(A(c, 0))); });
		E("HasEquippedHeadArmor", [A](C& c) { c.Return(WornArmorValue(A(c, 0), 0x00000001)); });
		E("HasEquippedBodyArmor", [A](C& c) { c.Return(WornArmorValue(A(c, 0), 0x00000004)); });
		E("HasEquippedHandsArmor", [A](C& c) { c.Return(WornArmorValue(A(c, 0), 0x00000008)); });
		E("HasEquippedFeetArmor", [A](C& c) { c.Return(WornArmorValue(A(c, 0), 0x00000080)); });
		E("HasEquippedShield", [A](C& c) { c.Return(ShieldValue(EquippedShield(A(c, 0)))); });
		E("AddItemNoChange", [A, I](C& c) {  // EU 694
			auto* actor = A(c, 0);
			auto* object = I(c, 1) ? I(c, 1)->As<RE::TESBoundObject>() : nullptr;
			if (actor && object && Count(actor, object) <= 0) {
				actor->AddObjectToContainer(object, nullptr, 1, nullptr);
			}
		});
		E("PrintCurrentEquipment", [A](C& c) { PrintCurrentEquipment(A(c, 0)); });
	}
}
