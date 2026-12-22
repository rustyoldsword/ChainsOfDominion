#include "Clothes.h"

#include "ActorAlias.h"
#include "Animations.h"
#include "Captivity.h"
#include "Devices.h"
#include "Pah.h"
#include "Forms.h"
#include "Input.h"
#include "Items.h"
#include "Mind.h"
#include "MindState.h"
#include "Registry.h"
#include "Rest.h"
#include "Settings.h"
#include "Shim.h"
#include "Vm.h"
#include "legacy/Pump.h"

#include <random>

// Source of every step: docs-clothes-contract.md (Diary of Mine 8.5.6f, DOM_Actor / DOM_Equip / DOM_EquipUtil /
// DOM_Mind / DOM_Keys), section numbers in the comments. Everything runs on the main thread: shim natives are run
// frame-synced by the VM, the shim's equip/item events are queued once more with AddTask, the rest comes from the tick.
namespace CoD::Clothes
{
	namespace
	{
		using Behaviour = Registry::Behaviour;

		// Papyrus slot masks (kSlotMask30 head .. kSlotMask42 circlet); DoM masks every slot test with 0x2FFF
		constexpr std::uint32_t kHead = 0x00000001, kHair = 0x00000002, kBody = 0x00000004, kHands = 0x00000008, kFeet = 0x00000080,
								kShieldSlot = 0x00000200, kLongHair = 0x00000800, kCirclet = 0x00001000, kMask = 0x00002FFF;

		std::unordered_set<RE::FormID> g_busy;         // DoM's equip_inventory_busy: a strip or an equip pass is running
		std::unordered_set<RE::FormID> g_loaded;       // captives whose 3D was loaded at the last tick
		std::unordered_set<RE::FormID> g_changedOpen;  // inventory changed while the container menu was open (7)
		bool                           g_menuWasOpen{ false };
		std::unordered_map<RE::FormID, std::pair<float, float>> g_wealth;  // SetJewelryStatus: jewelry points, gold of the last reading

		struct BusyGuard
		{
			RE::FormID id;
			explicit BusyGuard(RE::Actor* a_actor) : id(a_actor->GetFormID()) { g_busy.insert(id); }
			~BusyGuard() { g_busy.erase(id); }
		};

		std::mt19937& Rng()
		{
			static std::mt19937 rng{ std::random_device{}() };
			return rng;
		}

		// ---------------------------------------------------------------------------------------------- texts
		std::string Name(RE::Actor* a_actor) { return a_actor->GetDisplayFullName(); }

		std::string Possessive(RE::Actor* a_actor)
		{
			const auto* base = a_actor->GetActorBase();
			return base && base->GetSex() == RE::SEX::kFemale ? "her" : "his";
		}

		// DOM_Actor.SendNotificationOrder -> DOM_Core.SendNotificationOrder: shown when "Show response messages" is on
		void Order(const std::string& a_text)
		{
			logger::info("clothes: \"{}\"", a_text);
			if (Settings::Bool("MessageLevel4")) {
				Notify(a_text);
			}
		}

		bool Opt(std::string_view a_key) { return Settings::Bool(a_key); }

		// ------------------------------------------------------------------------------------ the three orders (1)
		bool In(RE::Actor* a_actor, std::string_view a_faction) { return Registry::In(a_actor, a_faction); }

		void SetBool(RE::Actor* a_actor, std::string_view a_faction, bool a_value)  // DOM_Util.SetBoolFaction
		{
			if (a_value) {
				Registry::SetRank(a_actor, a_faction, 1);
			} else if (In(a_actor, a_faction)) {
				Registry::Remove(a_actor, a_faction);
			}
		}

		void SetInt(RE::Actor* a_actor, std::string_view a_faction, int a_value)  // DOM_Util.SetIntFaction
		{
			if (a_value > 127) {
				Registry::SetRank(a_actor, a_faction, 127);
			} else if (a_value > 0) {
				Registry::SetRank(a_actor, a_faction, a_value);
			} else if (In(a_actor, a_faction)) {
				Registry::Remove(a_actor, a_faction);
			}
		}

		bool ShouldBeNaked(RE::Actor* a_actor) { return In(a_actor, "DOMShouldBeNaked"); }
		bool ShouldWearArmor(RE::Actor* a_actor) { return In(a_actor, "DOMShouldWearArmor"); }
		bool HoldOverride(RE::Actor* a_actor) { return In(a_actor, "DOMShouldHoldWeapons"); }  // DOM_Mind.GetShouldHoldWeaponsOverride
		bool ShouldHoldWeapons(RE::Actor* a_actor)                                           // DOM_Mind.should_hold_weapons get (M 16692)
		{
			return In(a_actor, "DOMShouldFightForPlayer") || In(a_actor, "DOMPlayerEnemyFaction") || HoldOverride(a_actor);
		}

		// Every obedience question of the clothing orders is the mind's (Mind.h): SetShouldBeNaked asks
		// Mind::AcceptsNakedOrder (WillObey(2,-15,2), naivety, humiliation), Interact_Strip Mind::StartUndressing,
		// TryEquipInventory / TryWearClothes Mind::TryWearClothes (a naked slave that dares to dress).

		bool IsRunningAway(RE::Actor* a_actor) { return ActorAlias::IsRunningAway(a_actor); }  // A 19510 is_running_away (was a stub "not ported" returning false after the escape was ported, 16.12)

		bool IsHumanoid(RE::Actor* a_actor)  // DOM_Actor.actorType == 0
		{
			const auto* race = a_actor->GetRace();
			return race && race->HasKeywordString("ActorTypeNPC");
		}

		// DOM_Actor.canMove A 170-205: the one shared getter (R7, 19.12) - not held, not in any scene (a SexLab scene
		// another mod started stripped her: no re-dressing in it), not passed out, not sleeping. This copy also refused a
		// posing slave, which DoM does not: its pose behaviour sets canMove = true (A 19588)
		bool CanMove(RE::Actor* a_actor) { return ActorAlias::CanMove(a_actor); }

		// ------------------------------------------------------------------------------- forms and keywords (2)
		using namespace Gear;  // Items.h: keywords, item types, inventory, equip, values

		// ---- E 1780 / 1797 / 1771 / 2123-2316 -------------------------------------------------------------------
		// The New Gentleman's own service armor (TNG_GenitalCover, slot 52) carries its TNG_Ignored keyword; TNG puts it
		// on and takes it off itself. Not in DoM, fixed here: being slot 52 with no clothing keyword it read as pubic
		// hair (ProcessItemSpecial), so every equip pass and strip forced it back on and hid the slave's genitals for good
		// (Jervar, 08.12). Such a piece is ignored and never special - the wardrobe leaves it to TNG.
		// Fixed 19.12: the keyword alone is not the test. TNG also puts TNG_Ignored on ordinary armor it has nothing to
		// say about (TAWOBA's Leather Thong C, slot 52, with ClothingPanties and an armor rating), so a rip-off left the
		// thong on the new slave (owner, Bandit 000E5F75). Only TNG's own forms are its service items.
		bool IsTngServiceItem(RE::TESForm* a_form)
		{
			if (!a_form || !HasKw(a_form, "TNG_Ignored")) {
				return false;
			}
			const auto* file = a_form->GetFile(0);
			return file && _stricmp(file->GetFilename().data(), "TheNewGentleman.esp") == 0;
		}

		// TNG equips its cover when a covering piece goes on and removes it only from the unequip event of the last
		// covering piece. A slave stripped by the wardrobe (RemoveItem straight out of the inventory) kept the cover and
		// with it a hidden penis for good (Jervar 08.12, Skulvar 15.12: only a ring and the neck chain worn, cover on).
		// TNG's own rule (Core::UpdateBlock / Util::IsCovering, TNG 4.2.7) is applied after every wardrobe pass: the
		// cover goes when nothing worn covers - TNG_Covering, or TNG_RevealingOnlyWomen on a man / OnlyMen on a woman.
		// A piece still flagged worn while its unequip is queued counts as covering, so nothing is removed early.
		bool IsTngCovering(RE::TESForm* a_form, bool a_female)
		{
			return HasKw(a_form, "TNG_Covering") || (!a_female && HasKw(a_form, "TNG_RevealingOnlyWomen")) ||
			       (a_female && HasKw(a_form, "TNG_RevealingOnlyMen"));
		}

		void DropStaleTngCover(RE::Actor* a_actor, const char* a_why)
		{
			static auto* const cover = RE::TESDataHandler::GetSingleton()->LookupForm<RE::TESObjectARMO>(0xAFF, "TheNewGentleman.esp");
			const auto* base = a_actor ? a_actor->GetActorBase() : nullptr;
			if (!cover || !base) {
				return;
			}
			const bool    female = base->IsFemale();
			std::int32_t  coverCount = 0;
			bool          coverWorn = false, covered = false;
			for (auto& [object, data] : a_actor->GetInventory([](RE::TESBoundObject& a_obj) { return a_obj.IsArmor(); })) {
				if (data.first <= 0) {
					continue;
				}
				if (object == cover) {
					coverCount = data.first;
					coverWorn = data.second && data.second->IsWorn();
				} else if (data.second && data.second->IsWorn() && IsTngCovering(object, female)) {
					covered = true;
				}
			}
			if (coverWorn && !covered) {
				a_actor->RemoveItem(cover, coverCount, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
				logger::info("clothes: {} {:08X} - TNG cover removed, nothing worn covers ({})", Name(a_actor), a_actor->GetFormID(), a_why);
			}
		}

		bool ProcessItemIgnore(RE::TESForm* a_form)
		{
			if (!IsArmor(a_form)) {
				return false;
			}
			if (IsTngServiceItem(a_form)) {
				return true;
			}
			const auto name = FormName(a_form);
			return Contains(name, "OBody Nude") || name.empty();
		}

		bool IsWig(RE::TESObjectARMO* a_armor)  // E 1908
		{
			if (!a_armor) {
				return false;
			}
			if (HasKw(a_armor, "ArmorMaterialKSWigs")) {
				return true;
			}
			const auto name = FormName(a_armor);
			for (const auto prefix : { "KSSMP"sv, "[KS]"sv, "[HG]"sv, "[HH]"sv, "[SG]"sv, "[FUSE]"sv, "YD "sv, "[BDOR Hair]"sv }) {
				if (StartsWithI(name, prefix)) {
					return true;
				}
			}
			return false;
		}

		// the underwear keywords of ProcessItemLingerie after ClothingLingerie / ClothingNotLingerie (E 1701-1717)
		bool HasUnderwearKw(RE::TESForm* a_form)
		{
			return HasAnyKw(a_form, { "ClothingUnderwear", "ClothingPanties", "ClothingBra", "Panties", "Bra", "Lingerie", "Underwear", "FemalePanties" });
		}

		// lingerie by keyword alone, DoM's order (E 1697-1717): ClothingLingerie, then ClothingNotLingerie, then the rest
		bool IsLingerieByKeyword(RE::TESForm* a_form)
		{
			if (HasKw(a_form, "ClothingLingerie")) {
				return true;
			}
			return !HasKw(a_form, "ClothingNotLingerie") && HasUnderwearKw(a_form);
		}

		bool ProcessItemSpecial(RE::TESForm* a_form)
		{
			auto* armor = Armo(a_form);
			if (!armor || IsTngServiceItem(armor)) {
				return false;
			}
			if (IsWig(armor)) {
				return true;
			}
			// DoM bug, fixed: DoM masked the slots with 0x2FFF first, so only the hair tests could ever match; the slot
			// 50-61 tests (decapitation, overlays, pubic area, "fill her up") are made against the item's real slots
			const std::uint32_t slots = Slots(armor);
			if (slots == 0x40000000 || slots == 0x80000000 || slots == kHair || slots == kLongHair || slots == (kHair | kLongHair) || slots == 0x00100000 ||
				slots == 0x00200000) {
				return true;
			}
			// slot 52 is pubic hair and 48 / 53-55 the "fill her up" meshes - parts of the body that a strip leaves on. DoM
			// masked the slots with 0x2FFF (E 1813), so these two options never matched there; the port made them live
			// and so must say what such a body part is (audit 19.12, row 11). It is special (never stripped, put back on
			// tight) only when it is no clothing at all:
			// - no clothing or armour keyword: Beeing Female's sanitary napkin (52) and tampon (54) carry one and are
			//   clothing (owner, 05.12);
			// - no armor rating: a piece that protects is armour;
			// - no underwear keyword: underwear in those slots follows "Include underwear" like any lingerie.
			const bool clothing = HasAnyKw(armor, { "ArmorClothing", "ArmorLight", "ArmorHeavy", "VendorItemClothing", "VendorItemArmor" }) ||
			                      Rating(armor) > 0 || IsLingerieByKeyword(armor);
			if (Opt("MaskPubicArea") && slots == 0x00400000 && !clothing) {
				return true;
			}
			if (Opt("MaskFillHerUp") && (slots == 0x00040000 || slots == 0x00800000 || slots == 0x01000000 || slots == 0x02000000) && !clothing) {
				return true;
			}
			return false;
		}

		// Z 1330-1428, D 285-399, DOM_PAH 445: every keyword Diary of Mine reads as "a restraint"
		bool ProcessItemDevice(RE::TESForm* a_form)
		{
			if (!IsArmor(a_form)) {
				return false;
			}
			// DOM_ZAZ.IsItemDevice (Devices.cpp: the one list of device keywords, the plugin's own items included, so
			// that a strip never takes off the rope cuffs, the gag or the blindfold the orders put on)
			return Devices::IsItemDevice(a_form);
		}

		// DoM caches each answer on the form with a pair of keywords (PO3 AddKeywordToForm) when "Use DOM fast strip
		// keywords" is on. Here the keywords are only READ (a plugin may ship items that carry them); nothing is added.
		bool Cached(RE::TESForm* a_form, std::string_view a_yes, std::string_view a_no, bool (*a_process)(RE::TESForm*))
		{
			if (!IsArmor(a_form)) {
				return false;
			}
			if (Opt("UseStripKeywords")) {
				if (HasKw(a_form, a_yes)) {
					return true;
				}
				if (HasKw(a_form, a_no)) {
					return false;
				}
			}
			return a_process(a_form);
		}

		bool IsItemDevice(RE::TESForm* a_form) { return Cached(a_form, "DOMIsDevice", "DOMNotDevice", ProcessItemDevice); }
		bool IsItemIgnore(RE::TESForm* a_form) { return Cached(a_form, "DOMIsIgnore", "DOMNotIgnore", ProcessItemIgnore); }
		bool IsItemSpecial(RE::TESForm* a_form) { return Cached(a_form, "DOMIsSpecial", "DOMNotSpecial", ProcessItemSpecial); }


		bool ProcessItemJewelry(RE::TESForm* a_form)  // E 1752
		{
			return IsArmor(a_form) && HasAnyKw(a_form, { "JewelryExpensive", "VendorItemJewelry", "ArmorJewelry", "ClothingJewelry" });
		}

		bool ProcessItemLingerie(RE::TESForm* a_form)  // E 1695
		{
			if (HasKw(a_form, "ClothingLingerie")) {
				return true;
			}
			if (HasKw(a_form, "ClothingNotLingerie")) {
				return false;
			}
			// Fixed 18.12: a piece with an armor rating is armour, not underwear. Object Categorization Framework's KID
			// (ABA_KW-OCF_ARMO_KID.ini) puts ClothingBra / ClothingPanties on every OCF_BodyTypeUnderwearF top/bottom -
			// TAWOBA's bikini ARMOR too (Iron Bikini Top II, rating 7) - so a strip or "Keep her naked" left the bikini on
			// her (DevBench 18.12: IsToBeStripped false, ProcessItemLingerie true, keyword ClothingBra). Only the explicit
			// ClothingLingerie above still marks armour as underwear.
			if (Rating(Armo(a_form)) > 0) {
				return false;
			}
			if (HasUnderwearKw(a_form)) {
				return true;
			}
			const auto name = FormName(a_form);
			for (const auto part : { "lingerie"sv, "panties"sv, "panty"sv, "underwear"sv, "stocking"sv, "nightie"sv, "garter"sv, "bikini"sv, " bra "sv }) {
				if (Contains(name, part)) {
					return true;
				}
			}
			return false;
		}

		bool ProcessItemHeels(RE::TESForm* a_form)  // E 1680
		{
			if (HasKw(a_form, "ClothingHeels")) {
				return true;
			}
			if (HasKw(a_form, "ClothingNotHeels")) {
				return false;
			}
			// Fixed 19.12 (audit row 12), the rule of the lingerie fix above: a piece with an armor rating is armour, not
			// heels - armoured boots named "... Heels" were left on and put back on by the "naked" pass. Only the explicit
			// ClothingHeels above still marks armour as heels.
			if (Rating(Armo(a_form)) > 0) {
				return false;
			}
			return Contains(FormName(a_form), "heels");
		}

		bool SexLabLoaded()
		{
			auto* data = RE::TESDataHandler::GetSingleton();
			return data && data->LookupModByName("SexLab.esm"sv);
		}

		bool ProcessToBeStripped(RE::TESForm* a_form)  // E 1529
		{
			if (!IsArmor(a_form) || IsItemIgnore(a_form) || IsItemSpecial(a_form) || IsItemDevice(a_form)) {
				return false;
			}
			const bool sexlab = SexLabLoaded();
			if (HasKw(a_form, "SexLabNoStrip") || (sexlab && HasKwPart(a_form, "NoStrip"))) {  // DOM_Sexlab.HasNoStripKeyword
				return false;
			}
			if (HasKw(a_form, "SexLabAlwaysStrip") || (sexlab && HasKwPart(a_form, "AlwaysStrip"))) {
				return true;
			}
			if (Opt("neverStripFX") && IsItemSpecialNeverStrip(a_form)) {
				return false;
			}
			if (!Opt("StripJewelryToggle") && ProcessItemJewelry(a_form)) {
				return false;
			}
			if (HasKw(a_form, "ClothingLingerie")) {
				return Opt("StripUnderwearToggle");
			}
			if (!HasKw(a_form, "ClothingNotLingerie") && ProcessItemLingerie(a_form)) {
				return Opt("StripUnderwearToggle");
			}
			if (HasKw(a_form, "ClothingHeels")) {
				return Opt("StripHeelsToggle");
			}
			if (!HasKw(a_form, "ClothingNotHeels") && ProcessItemHeels(a_form)) {
				return Opt("StripHeelsToggle");
			}
			return true;
		}

		bool IsToBeStripped(RE::TESForm* a_form)  // E 2257
		{
			if (!IsArmor(a_form)) {
				return true;
			}
			if (IsShield(a_form)) {
				return Opt("StripShieldsToggle");
			}
			if (Opt("UseStripKeywords")) {
				if (HasKw(a_form, "DOMNoStrip")) {
					return false;
				}
				if (HasKw(a_form, "DOMAlwaysStrip")) {
					return true;
				}
			}
			return ProcessToBeStripped(a_form);
		}


		// the captive's flag from the capture; for anyone else the same test Captivity::Enslave makes (own = a spawn's
		// temporary base or a unique NPC)
		bool SharedBase(RE::Actor* a_actor)
		{
			if (const auto* person = Registry::Find(a_actor); person && person->Is(Registry::kCaptive)) {
				return person->Is(Registry::kSharedBase);
			}
			const auto* base = a_actor->GetActorBase();
			return !(base && (base->IsDynamicForm() || base->IsUnique()));
		}

		// contract 6: on a shared base the engine-given outfit pieces never leave the actor (no loot, no bundle)
		bool KeepInInventory(RE::Actor* a_actor, RE::TESBoundObject* a_object) { return SharedBase(a_actor) && FromOutfit(a_actor, a_object); }


		// ------------------------------------------------------------------------------ restraint state (A 4571)
		bool HasCuffs(RE::Actor* a_actor)  // DOM_ZAZ.hasCuffs (the cuff flags, then wornWrist); the plugin's rope cuffs count too
		{
			return Captivity::HasCuffs(a_actor) || Devices::HasCuffs(a_actor);
		}

		bool IsBounded(RE::Actor* a_actor) { return ActorAlias::IsBounded(a_actor); }  // A 4571, the one shared getter

		bool IsWeaponMineTool(RE::TESForm* a_form)  // E 2039
		{
			auto* list = Forms::PropAs<RE::BGSListForm>("DOM_Equip", "mineOreToolsList");
			return list && a_form && list->HasForm(a_form);
		}

		bool ShouldEquipWeapon(RE::Actor* a_actor, RE::TESObjectWEAP* a_weapon)  // E 2407
		{
			if (In(a_actor, "DOMActionWorking") && Registry::Rank(a_actor, "DOMWorkMode") == 1) {
				if (IsWeaponMineTool(a_weapon)) {
					return true;
				}
			} else if (In(a_actor, "DOMActionPunishing") && Devices::IsWeaponPunishment(a_weapon)) {
				return true;
			}
			if (HasCuffs(a_actor)) {
				return false;
			}
			for (const char* faction : { "DOMActionTied", "DOMActionKneeling", "DOMActionMasturbating", "DOMActionPosing", "DOMActionTraining", "DOMActionJailed" }) {
				if (In(a_actor, faction)) {
					return false;
				}
			}
			return true;
		}

		bool ShouldEquipShield(RE::Actor* a_actor)  // E 2435
		{
			if (HasCuffs(a_actor)) {
				return false;
			}
			for (const char* faction : { "DOMActionTied", "DOMActionSweeping", "DOMActionKneeling", "DOMActionMasturbating", "DOMActionPosing", "DOMActionWorking",
					 "DOMActionPunishing", "DOMActionTraining", "DOMActionJailed" }) {
				if (In(a_actor, faction)) {
					return false;
				}
			}
			return true;
		}

		// --------------------------------------------------------------------------------- equip rules (8)
		struct Flags
		{
			bool light{ false }, naked{ false }, armor{ true }, weapons{ true };
		};

		// EquipItemDevice (E 938) is NOT ported, by the owner's rule: restraints (ZaZ, DD, PAH, the plugin's own ropes,
		// gag, blindfold) are put on only by the tie / gag / blindfold / cuffs orders, never by the wardrobe. An equip
		// pass, a strip or a gift leaves a device in the inventory as it is; a device that is worn stays worn.

		void EquipItemArmorClothes(RE::Actor* a_actor, RE::TESObjectARMO* a_item, RE::TESObjectARMO* a_inSlot)  // E 969
		{
			if (!IsToBeStripped(a_item)) {
				if (!a_inSlot) {
					EquipLoose(a_actor, a_item);
					return;
				}
				if (a_inSlot == a_item) {
					return;
				}
				const float y = ClothesValue(a_inSlot);
				if (y == 0.0f) {
					UnequipLoose(a_actor, a_inSlot);
					EquipLoose(a_actor, a_item);
					return;
				}
				const float x = ClothesValue(a_item);
				if (x == 0.0f) {
					return;
				}
				if (IsItemSpecial(a_inSlot)) {
					UnequipTight(a_actor, a_inSlot);
					EquipLoose(a_actor, a_item);
					return;
				}
				if (x > y) {
					UnequipLoose(a_actor, a_inSlot);
					EquipLoose(a_actor, a_item);
				}
				return;
			}
			if (!a_inSlot) {
				if (ClothesValue(a_item) == 0.0f) {
					return;
				}
				EquipLoose(a_actor, a_item);
				return;
			}
			if (!IsToBeStripped(a_inSlot)) {
				if (ClothesValue(a_item) == 0.0f) {
					return;
				}
				if (IsItemSpecial(a_inSlot)) {
					UnequipTight(a_actor, a_inSlot);
					EquipLoose(a_actor, a_item);
				}
				return;
			}
			if (a_inSlot == a_item) {
				if (ClothesValue(a_item) == 0.0f) {
					UnequipLoose(a_actor, a_item);
				}
				return;
			}
			const float x = ClothesValue(a_item);
			if (x == 0.0f) {
				return;
			}
			if (x > ClothesValue(a_inSlot)) {
				UnequipLoose(a_actor, a_inSlot);
				EquipLoose(a_actor, a_item);
			}
		}

		void EquipItemShield(RE::Actor* a_actor, RE::TESObjectARMO* a_item, RE::TESObjectARMO* a_inSlot, const Flags& a_flags)  // E 1072
		{
			if (a_inSlot == a_item && a_flags.armor) {
				return;
			}
			if (a_flags.weapons && a_flags.armor) {
				if (!a_inSlot) {
					EquipLoose(a_actor, a_item);
					return;
				}
				if (ShieldValue(a_item) > ShieldValue(a_inSlot)) {
					UnequipLoose(a_actor, a_inSlot);
					EquipLoose(a_actor, a_item);
				}
				return;
			}
			UnequipLoose(a_actor, a_item);
		}

		void EquipItemArmor(RE::Actor* a_actor, RE::TESObjectARMO* a_item, const Flags& a_flags)  // E 1110
		{
			auto* inSlot = WornForm(a_actor, Slots(a_item) & kMask);
			if ((inSlot && IsItemDevice(inSlot)) || IsItemDevice(a_item)) {
				return;  // a device: never put on here (see above)
			}
			if (IsShield(a_item)) {
				EquipItemShield(a_actor, a_item, inSlot, a_flags);
				return;
			}
			if (a_flags.naked) {  // EquipItemArmorNaked (E 960): only what may not be stripped stays on
				if (!IsToBeStripped(a_item)) {
					EquipLoose(a_actor, a_item);
				} else {
					UnequipLoose(a_actor, a_item);
				}
				return;
			}
			if (!a_flags.armor) {
				EquipItemArmorClothes(a_actor, a_item, inSlot);
				return;
			}
			if (!inSlot) {
				EquipLoose(a_actor, a_item);
				return;
			}
			if (inSlot == a_item) {
				return;
			}
			if (!IsToBeStripped(a_item)) {
				const float y = ArmorValue(a_actor, inSlot);
				if (y < 1.0f) {
					UnequipLoose(a_actor, inSlot);
					EquipLoose(a_actor, a_item);
					return;
				}
				const float x = ArmorValue(a_actor, a_item);
				if (x < 1.0f) {
					return;
				}
				if (IsItemSpecial(inSlot)) {
					UnequipTight(a_actor, inSlot);
					EquipLoose(a_actor, a_item);
					return;
				}
				if (x > y) {
					UnequipLoose(a_actor, inSlot);
					EquipLoose(a_actor, a_item);
				}
				return;
			}
			if (!IsToBeStripped(inSlot)) {
				if (IsItemSpecial(inSlot)) {
					UnequipTight(a_actor, inSlot);
					EquipLoose(a_actor, a_item);
				}
				return;
			}
			const float x = ArmorValue(a_actor, a_item);
			if (x < 1.0f) {
				return;
			}
			if (x > ArmorValue(a_actor, inSlot)) {
				UnequipLoose(a_actor, inSlot);
				EquipLoose(a_actor, a_item);
			}
		}

		bool EquipItemTool(RE::Actor* a_actor, RE::TESObjectWEAP* a_item, RE::TESObjectWEAP* a_equipped)  // E 1237
		{
			if (In(a_actor, "DOMActionWorking") && Registry::Rank(a_actor, "DOMWorkMode") == 1) {
				if (IsWeaponMineTool(a_equipped)) {
					return true;
				}
				if (IsWeaponMineTool(a_item)) {
					UnequipLoose(a_actor, a_equipped);
					EquipLoose(a_actor, a_item);
					return true;
				}
			}
			return false;
		}

		void EquipItemWeapon(RE::Actor* a_actor, RE::TESObjectWEAP* a_item, bool a_hold)  // E 1252
		{
			if (!ShouldEquipWeapon(a_actor, a_item)) {
				return;
			}
			if (!a_hold) {
				UnequipLoose(a_actor, a_item);
				return;
			}
			auto* equipped = EquippedWeapon(a_actor);
			if (!equipped) {
				EquipLoose(a_actor, a_item);
				return;
			}
			if (equipped == a_item || EquipItemTool(a_actor, a_item, equipped)) {
				return;
			}
			if (WeaponValue(a_actor, a_item) > WeaponValue(a_actor, equipped)) {
				UnequipLoose(a_actor, equipped);
				EquipLoose(a_actor, a_item);
			}
		}

		void EquipItemAmmo(RE::Actor* a_actor, RE::TESAmmo* a_item, bool a_hold)  // E 1295
		{
			if (!a_hold) {
				UnequipLoose(a_actor, a_item);
				return;
			}
			auto* equipped = LeftHandAmmo(a_actor);
			if (!equipped) {
				EquipLoose(a_actor, a_item);
				return;
			}
			if (equipped != a_item && AmmoValue(a_actor, a_item) > AmmoValue(a_actor, equipped)) {
				UnequipLoose(a_actor, equipped);
				EquipLoose(a_actor, a_item);
			}
		}

		// the bit a piece of armor adds to EquipInventory's result (E 1355-1375)
		int ArmorBits(RE::TESObjectARMO* a_armor)
		{
			if (IsShield(a_armor)) {
				return 4;
			}
			if (IsCuirass(a_armor)) {
				return Rating(a_armor) > 0 ? 33 : 32;
			}
			if (ProcessItemJewelry(a_armor)) {
				return 64;
			}
			return Rating(a_armor) > 0 ? 3 : 1;
		}

		bool NoAutoEquip(RE::Actor* a_actor, bool a_bypass)  // E 1335
		{
			if (a_bypass) {
				return false;
			}
			return !In(a_actor, "DOMMoodJustCaptured") && !In(a_actor, "DOMBeingCaptured") && (Opt("NeverAutoEquip") || In(a_actor, "DOMNoAutoEquip"));
		}

		// EquipItemForm (E 1332), or EquipItemFormForced (E 1396) when a_forced
		int EquipItemForm(RE::Actor* a_actor, RE::TESForm* a_form, const Flags& a_flags, bool a_forced, bool a_bypass)
		{
			const bool noAuto = !a_forced && NoAutoEquip(a_actor, a_bypass);
			if (auto* armor = Armo(a_form)) {
				if (noAuto) {
					return 0;
				}
				if (IsShield(armor)) {
					if (ShouldEquipShield(a_actor)) {
						EquipItemArmor(a_actor, armor, a_flags);
					}
					return 4;
				}
				EquipItemArmor(a_actor, armor, a_flags);
				return ArmorBits(armor);
			}
			if (auto* weapon = a_form->As<RE::TESObjectWEAP>()) {
				if (EquipItemTool(a_actor, weapon, EquippedWeapon(a_actor)) || noAuto) {
					return 0;
				}
				EquipItemWeapon(a_actor, weapon, a_flags.weapons);
				return 8;
			}
			if (auto* ammo = a_form->As<RE::TESAmmo>()) {
				if (noAuto) {
					return 0;
				}
				EquipItemAmmo(a_actor, ammo, a_flags.weapons);
				return 16;
			}
			if (a_flags.light && IsLight(a_form)) {  // EquipItemMisc: a torch only in pose 99
				EquipLoose(a_actor, a_form);
			}
			return 0;
		}

		int EquipItemWearable(RE::Actor* a_actor, RE::TESForm* a_form, const Flags& a_flags, bool a_forced = false, bool a_bypass = false)  // E 1445 / 1466
		{
			if (!IsWearable(a_form) || IsItemIgnore(a_form)) {
				return 0;
			}
			if (IsItemSpecial(a_form)) {
				EquipTight(a_actor, a_form);  // EquipItemSpecial
				return 0;
			}
			if (IsItemDevice(a_form)) {
				return 0;  // a device: never put on by the wardrobe
			}
			return EquipItemForm(a_actor, a_form, a_flags, a_forced, a_bypass);
		}

		// DOM_Actor.EquipInventory / EquipInventoryRefresh (A 5615 / 5682): every item through the rules, bits OR-ed
		int EquipInventory(RE::Actor* a_actor, const Flags& a_flags, bool a_forced, bool a_bypass)
		{
			int bits = 0;
			for (const auto& item : Items(a_actor)) {
				bits |= EquipItemWearable(a_actor, item.object, a_flags, a_forced, a_bypass);
			}
			return bits;
		}

		// what EquipInventory would report, without equipping anything (has_*_in_inventory of the previous pass)
		int InventoryBits(RE::Actor* a_actor)
		{
			int bits = 0;
			for (const auto& item : Items(a_actor)) {
				auto* form = item.object;
				if (!IsWearable(form) || IsItemIgnore(form) || IsItemSpecial(form) || IsItemDevice(form)) {
					continue;
				}
				if (auto* armor = Armo(form)) {
					bits |= ArmorBits(armor);
				} else if (IsWeapon(form)) {
					bits |= 8;
				} else if (IsAmmo(form)) {
					bits |= 16;
				}
			}
			return bits;
		}

		Flags Current(RE::Actor* a_actor)
		{
			// OnEquipInventory (A 5458): weapons only when not restrained; pose 99 (torch) is not ported
			return { false, ShouldBeNaked(a_actor), ShouldWearArmor(a_actor), ShouldHoldWeapons(a_actor) && !In(a_actor, "DOMHasRestrains") };
		}

		// ---------------------------------------------------------------------------- status (A 5769-5785)
		bool HasEquippedClothes(RE::Actor* a_actor)  // E 2507
		{
			if (Devices::WornCountsAsNaked(a_actor)) {  // DOM_PAH.HasCountAsNaked
				return false;
			}
			for (const auto mask : { kBody, kHead, kHands, kFeet }) {
				if (auto* worn = WornForm(a_actor, mask); worn && IsToBeStripped(worn)) {
					return true;
				}
			}
			return false;
		}

		bool IsNaked(RE::Actor* a_actor) { return In(a_actor, "DOMIsNaked"); }

		void SetJewelryStatus(RE::Actor* a_actor);  // below HasJewelry

		void ApplyEquipmentEffects(RE::Actor* a_actor)
		{
			Devices::RefreshStatus(a_actor);  // A 5774 SetBondageDeviceStatus: "should be before naked status"
			SetBool(a_actor, "DOMIsNaked", !HasEquippedClothes(a_actor));  // SetNakedStatus
			auto* weapon = EquippedWeapon(a_actor);
			SetInt(a_actor, "DOMHasWeapon", static_cast<int>(weapon ? WeaponValue(a_actor, weapon) : 0.0f));  // SetWeaponStatus
			const float body = ArmorValue(a_actor, WornForm(a_actor, kBody));                                    // SetArmorStatus
			const float armor = body + ArmorValue(a_actor, WornForm(a_actor, kHead)) + ArmorValue(a_actor, WornForm(a_actor, kHands)) +
			                    ArmorValue(a_actor, WornForm(a_actor, kFeet));
			SetInt(a_actor, "DOMHasBodyArmor", static_cast<int>(body));
			SetInt(a_actor, "DOMHasShield", static_cast<int>(ShieldValue(WornForm(a_actor, kShieldSlot))));
			SetInt(a_actor, "DOMHasArmor", static_cast<int>(armor));
			// A 5780. Port bug, fixed: SetJewelryStatus was left out, so DOMHasJewelry was never written and a slave
			// never reacted to her jewelry or gold being taken or given
			SetJewelryStatus(a_actor);
		}

		// ------------------------------------------------------------------------------------ animations
		void Anim(RE::Actor* a_actor, std::string_view a_event) { Animations::Send(a_actor, a_event); }  // the one send (R7)

		void AnimStrip(RE::Actor* a_actor)  // A 8352 Anim_Strip; DOM_Animator.GetStripPose (Animations.json lists = these defaults)
		{
			if (!CanMove(a_actor) || IsBounded(a_actor)) {
				return;
			}
			const auto* base = a_actor->GetActorBase();
			Anim(a_actor, base && base->GetSex() == RE::SEX::kFemale ? "DOMArrok_Undress_G1" : "DOMArrok_Undress_G0");
		}

		void AnimDressUp(RE::Actor* a_actor)  // A 8370 Anim_DressUp(true): bottom, about 2 s later top
		{
			if (!CanMove(a_actor) || IsBounded(a_actor)) {
				return;
			}
			Anim(a_actor, "DOMZapRedress01");
			const auto handle = a_actor->GetHandle();
			DOMFW::After(2s, [handle] {  // the shared delayed step: not after a load (R8)
				if (auto actor = handle.get(); actor && actor->Is3DLoaded()) {
					Anim(actor.get(), "DOMZapRedress02");
				}
			});
		}

		// ----------------------------------------------------------------------------------- the bundle (5)
		RE::TESObjectREFR* Bag(RE::Actor* a_actor, bool a_create)  // A 5131 GetInventoryBag / E 185 CreateInventoryBag
		{
			auto* person = Registry::Find(a_actor);
			if (!person) {
				return nullptr;
			}
			if (person->bag) {
				if (auto* bag = RE::TESForm::LookupByID<RE::TESObjectREFR>(person->bag); bag && !bag->IsDeleted()) {
					return bag;
				}
				person->bag = 0;
			}
			if (!a_create || !Opt("UseActorBundle")) {
				return nullptr;
			}
			auto* marker = Forms::Get<RE::TESObjectREFR>("DOMTonyMarker");
			auto* base = Forms::PropAs<RE::TESObjectCONT>("DOM_Equip", "DOMInventoryBag");
			if (!base) {
				base = Forms::Get<RE::TESObjectCONT>("DOMInventoryBag");
			}
			if (!marker || !base) {
				logger::warn("clothes: the bundle of {} could not be made (marker {}, container {})", Name(a_actor), marker != nullptr, base != nullptr);
				return nullptr;
			}
			auto bag = marker->PlaceObjectAtMe(base, true);
			if (!bag) {
				return nullptr;
			}
			bag->SetDisplayName(Name(a_actor) + "'s bundle", true);
			person->bag = bag->GetFormID();
			logger::info("clothes: bundle {:08X} made for {} {:08X}", person->bag, Name(a_actor), a_actor->GetFormID());
			return bag.get();
		}

		// E 232 / 442 / 472: the matching items go to the bundle; equipped ones too when a_equipped
		void MoveToBag(RE::Actor* a_actor, RE::TESObjectREFR* a_bag, bool a_equipped, bool (*a_matches)(RE::TESForm*), bool a_spareAmmoToo)
		{
			if (!a_bag) {
				return;
			}
			for (const auto& item : Items(a_actor)) {
				if (!a_matches(item.object) || KeepInInventory(a_actor, item.object)) {
					continue;
				}
				if (a_equipped) {
					// E 249 / 460 / 490 UnEquipItemTight + RemoveItem. Deviation (R6): no unequip in the same frame - the whole
					// stack leaves, RemoveItem takes a worn item off itself; a held-but-not-worn one is unequipped
					// (tight) now and moved on a later frame (Gear::TakeAway)
					MoveItem(a_actor, item.object, item.count, a_bag, true);
				} else if (!Equipped(a_actor, item.object)) {
					MoveItem(a_actor, item.object, item.count, a_bag);
				} else if ((a_spareAmmoToo || !IsAmmo(item.object)) && item.count > 1) {
					MoveItem(a_actor, item.object, item.count - 1, a_bag);
				}
			}
		}

		bool WeaponOrShield(RE::TESForm* f) { return IsWeaponOrShield(f); }
		bool ArmorToStrip(RE::TESForm* f) { return IsArmorOrShield(f) && IsToBeStripped(f); }
		bool ClothesToStrip(RE::TESForm* f) { return IsClothes(f) && IsToBeStripped(f); }

		void MoveWeaponsToContainer(RE::Actor* a, RE::TESObjectREFR* b, bool e) { MoveToBag(a, b, e, WeaponOrShield, false); }
		void MoveArmorToContainer(RE::Actor* a, RE::TESObjectREFR* b, bool e) { MoveToBag(a, b, e, ArmorToStrip, true); }
		void MoveClothesToContainer(RE::Actor* a, RE::TESObjectREFR* b, bool e) { MoveToBag(a, b, e, ClothesToStrip, true); }

		using Value = std::function<float(RE::TESForm*)>;

		// the best item of a container (or of the actor itself) that matches; a_best is the one to beat
		RE::TESForm* Best(RE::TESObjectREFR* a_container, const std::function<bool(RE::TESForm*)>& a_matches, const Value& a_value, RE::TESForm* a_best)
		{
			if (!a_container) {
				return nullptr;
			}
			float x = a_best ? a_value(a_best) : -1.0f;
			for (const auto& item : Items(a_container)) {
				if (a_matches(item.object)) {
					const float y = a_value(item.object);
					if (y > x) {
						x = y;
						a_best = item.object;
					}
				}
			}
			return a_best;
		}

		// one "from the bag" step of E 526-752: the bag's best replaces the actor's best, which goes into the bag.
		// a_bagSource is where DoM looked for the bag's item (the actor itself in its circlet/head steps: contract 5).
		RE::TESForm* Swap(RE::Actor* a_actor, RE::TESObjectREFR* a_bag, RE::TESObjectREFR* a_bagSource, RE::TESForm* a_mine,
			const std::function<bool(RE::TESForm*)>& a_matches, const Value& a_value)
		{
			auto* theirs = Best(a_bagSource, a_matches, a_value, a_mine);
			if (theirs && theirs != a_mine) {
				auto* object = theirs->As<RE::TESBoundObject>();
				MoveItem(a_bag, object, std::min(1, Count(a_bag, object)), a_actor);  // nothing when the item is not in the bag
				if (auto* mine = a_mine ? a_mine->As<RE::TESBoundObject>() : nullptr; mine && !KeepInInventory(a_actor, mine)) {
					MoveItem(a_actor, mine, Count(a_actor, mine), a_bag);
				}
				return theirs;
			}
			return a_mine;
		}

		void GetArmorOrClothesFromContainer(RE::Actor* a_actor, RE::TESObjectREFR* a_bag, bool a_clothesOnly)  // E 526 / 627
		{
			if (!a_bag) {
				return;
			}
			const auto value = [a_actor](RE::TESForm* f) { return ArmorValue(a_actor, Armo(f)); };
			const auto slot = [a_clothesOnly](std::uint32_t a_slot) {
				return [a_clothesOnly, a_slot](RE::TESForm* f) { return (!a_clothesOnly || IsClothes(f)) && IsArmor(f) && (Slots(Armo(f)) & a_slot) != 0; };
			};
			for (const auto mask : { kBody, kHands, kFeet }) {
				Swap(a_actor, a_bag, a_bag, Best(a_actor, slot(mask), value, nullptr), slot(mask), value);
			}
			RE::TESForm* helmet = Best(a_actor, slot(kHead), value, nullptr);
			// DoM bug, fixed: DoM looked for the bundle's circlet / hood in the slave's OWN inventory (E 590-625, 693-725),
			// so a better piece she already carried pushed her helmet into the bundle and nothing came out of it; here
			// every step looks in the bundle
			helmet = Swap(a_actor, a_bag, a_bag, helmet, slot(kCirclet), value);
			helmet = Swap(a_actor, a_bag, a_bag, helmet, slot(kHead), value);
			Swap(a_actor, a_bag, a_bag, helmet, slot(kCirclet), value);
		}

		void GetShieldFromContainer(RE::Actor* a_actor, RE::TESObjectREFR* a_bag)  // E 727
		{
			if (!a_bag) {
				return;
			}
			const auto value = [a_actor](RE::TESForm* f) { return ArmorValue(a_actor, Armo(f)); };
			const auto shield = [](RE::TESForm* f) { return IsArmor(f) && (Slots(Armo(f)) & kShieldSlot) != 0; };
			Swap(a_actor, a_bag, a_bag, Best(a_actor, shield, value, nullptr), shield, value);
		}

		void GetWeaponsFromContainer(RE::Actor* a_actor, RE::TESObjectREFR* a_bag)  // E 261
		{
			if (!a_bag) {
				return;
			}
			const auto weaponValue = [a_actor](RE::TESForm* f) { return WeaponValue(a_actor, f->As<RE::TESObjectWEAP>()); };
			auto*      melee = Best(a_actor, IsWeaponMelee, weaponValue, nullptr);
			Swap(a_actor, a_bag, a_bag, melee, IsWeaponMelee, weaponValue);
			auto* missile = Swap(a_actor, a_bag, a_bag, Best(a_actor, IsWeaponMissile, weaponValue, nullptr), IsWeaponMissile, weaponValue);
			if (!missile) {
				return;
			}
			const int  type = WeaponType(missile->As<RE::TESObjectWEAP>());
			const auto ammoOf = [type](RE::TESForm* f) { return IsAmmo(f) && IsCompatibleAmmo(f, type); };
			const auto ammoValue = [a_actor](RE::TESForm* f) { return AmmoValue(a_actor, f->As<RE::TESAmmo>()); };
			auto*      ammo = Best(a_actor, ammoOf, ammoValue, nullptr);
			auto*      ammoBag = Best(a_bag, ammoOf, ammoValue, ammo);
			if (!ammoBag) {  // no arrows anywhere: the bow goes into the bundle
				if (auto* bow = missile->As<RE::TESBoundObject>(); !KeepInInventory(a_actor, bow)) {
					MoveItem(a_actor, bow, Count(a_actor, bow), a_bag);
				}
				return;
			}
			if (ammoBag != ammo) {
				auto* bagAmmo = ammoBag->As<RE::TESBoundObject>();
				MoveItem(a_bag, bagAmmo, Count(a_bag, bagAmmo), a_actor);
				if (auto* mine = ammo ? ammo->As<RE::TESBoundObject>() : nullptr) {
					MoveItem(a_actor, mine, Count(a_actor, mine), a_bag);  // DoM bug, fixed: DoM moved the BAG's count of the actor's ammo
				}
			} else if (auto* mine = ammo ? ammo->As<RE::TESBoundObject>() : nullptr) {
				MoveItem(a_bag, mine, Count(a_bag, mine), a_actor);
			}
		}

		void GiveAll(RE::TESObjectREFR* a_bag, RE::TESObjectREFR* a_to)  // E 209 GetAllFromContainer
		{
			for (const auto& item : Items(a_bag)) {
				if (IsWeapon(item.object) || IsAmmo(item.object) || IsArmor(item.object)) {
					MoveItem(a_bag, item.object, item.count, a_to);
				}
			}
		}

		void CheckInventoryBag(RE::Actor* a_actor)  // A 5166
		{
			if (!Opt("UseActorBundle")) {
				if (auto* bag = Bag(a_actor, false)) {
					GiveAll(bag, a_actor);
					bag->Disable();
					bag->SetDelete(true);
					Registry::Find(a_actor)->bag = 0;
				}
				return;
			}
			auto* bag = Bag(a_actor, true);
			if (!bag) {
				return;
			}
			const bool naked = ShouldBeNaked(a_actor), armor = ShouldWearArmor(a_actor), weapons = ShouldHoldWeapons(a_actor);
			MoveWeaponsToContainer(a_actor, bag, !weapons);  // SendItemsToInventoryBag
			MoveClothesToContainer(a_actor, bag, naked);
			MoveArmorToContainer(a_actor, bag, !armor);
			if (weapons) {  // GetItemsFromInventoryBag
				GetWeaponsFromContainer(a_actor, bag);
			}
			if (armor) {
				if (!naked) {
					GetArmorOrClothesFromContainer(a_actor, bag, false);
				}
				if (weapons) {
					GetShieldFromContainer(a_actor, bag);
				}
			} else if (!naked) {
				GetArmorOrClothesFromContainer(a_actor, bag, true);
			}
		}

		// the bundle on the ground (A 5143 / 5153): dropped at the slave's feet when it starts to wait and keep busy
		// (state wait_sandbox, DropActorBundle), carried off again to the hidden marker when that ends
		std::unordered_set<RE::FormID> g_dropped;

		void MoveBag(RE::TESObjectREFR* a_bag, RE::TESObjectREFR* a_to, float a_z)
		{
			// ObjectReference.MoveTo(akTarget, 0, 0, afZOffset): the engine's own move, cell changes included
			Vm::CallNative(a_bag, "MoveTo", Vm::Callback{}, a_to, 0.0f, 0.0f, a_z, true);
		}

		bool BagAtMarker(RE::TESObjectREFR* a_bag)
		{
			auto* marker = Forms::Get<RE::TESObjectREFR>("DOMTonyMarker");
			return !marker || a_bag->GetParentCell() == marker->GetParentCell();
		}

		void PickupInventoryBag(RE::Actor* a_actor)
		{
			auto* bag = Bag(a_actor, false);
			auto* marker = Forms::Get<RE::TESObjectREFR>("DOMTonyMarker");
			if (bag && marker && !BagAtMarker(bag)) {
				MoveBag(bag, marker, 0.0f);
				logger::info("clothes: bundle of {} {:08X} picked up", Name(a_actor), a_actor->GetFormID());
			}
		}

		void DropInventoryBag(RE::Actor* a_actor)
		{
			auto* bag = Bag(a_actor, false);
			if (!bag || !Opt("DropActorBundle") || Items(bag).empty()) {
				return;
			}
			MoveBag(bag, a_actor, -90.0f);  // as written: MoveTo(akRef, 0.0, 0.0, -90.0)
			logger::info("clothes: bundle of {} {:08X} dropped where it waits", Name(a_actor), a_actor->GetFormID());
		}

		// A 4906 OpenInventoryBag: the bundle opens as a container, wherever it is
		void OpenInventoryBag(RE::Actor* a_actor)
		{
			auto* bag = Bag(a_actor, true);
			if (!bag) {
				logger::warn("clothes: {} {:08X} has no bundle to open (Use actor bundle is off?)", Name(a_actor), a_actor->GetFormID());
				return;
			}
			bag->SetDisplayName(Name(a_actor) + "'s bundle", true);  // SetInventoryBagName
			Vm::CallNative(bag, "Activate", Vm::Callback{}, static_cast<RE::TESObjectREFR*>(RE::PlayerCharacter::GetSingleton()), false);
			logger::info("clothes: bundle of {} {:08X} opened ({} item stack(s))", Name(a_actor), a_actor->GetFormID(), Items(bag).size());
		}

		// ------------------------------------------------------------------------------------- the outfit (6)
		RE::BGSOutfit* Nothing() { return Forms::Get<RE::BGSOutfit>("DOMNothingOutfit"); }

		bool OutfitIsToBeCleared(RE::Actor* a_actor)  // E 2821, as written
		{
			const auto* base = a_actor->GetActorBase();
			const bool  unique = base && base->IsUnique();
			if (Opt("CleanUniqueOutfit")) {
				return unique || Opt("CleanSpawnOutfit");
			}
			return Opt("CleanSpawnOutfit") && !unique;
		}

		// Actor.SetOutfit writes the actor BASE: only for a base that is the captive's own (contract 6)
		bool SetBaseOutfit(RE::Actor* a_actor, RE::BGSOutfit* a_outfit, const char* a_why)
		{
			if (SharedBase(a_actor)) {
				logger::info("clothes: {} {:08X} - outfit left alone ({}): its base is shared with other NPCs", Name(a_actor), a_actor->GetFormID(), a_why);
				return false;
			}
			const bool changed = a_outfit && a_actor->SetDefaultOutfit(a_outfit, false);
			logger::info("clothes: {} {:08X} - outfit of its own base set to {:08X} ({}){}", Name(a_actor), a_actor->GetFormID(), a_outfit ? a_outfit->GetFormID() : 0,
				a_why, changed ? "" : " - no change");
			return changed;
		}

		RE::BGSOutfit* CheckAndTransferOutfit(RE::Actor* a_actor)  // E 2765
		{
			if (!a_actor || In(a_actor, "DOMNoOutfitFaction")) {
				return nullptr;
			}
			auto* base = a_actor->GetActorBase();
			auto* outfit = base ? base->defaultOutfit : nullptr;
			if (!outfit) {
				Registry::SetRank(a_actor, "DOMNoOutfitFaction", 3);
				return nullptr;
			}
			if (outfit == Nothing()) {
				Registry::SetRank(a_actor, "DOMNoOutfitFaction", 2);
				return outfit;
			}
			if (SharedBase(a_actor)) {
				Registry::SetRank(a_actor, "DOMNoOutfitFaction", 0);  // kept: the port never writes a shared base
				SetBaseOutfit(a_actor, Nothing(), "transfer refused");
				return outfit;
			}
			// SaveCurrentEquipment: the inventory and the outfit parts whose slot is free
			std::vector<RE::TESBoundObject*> saved;
			for (const auto& item : Items(a_actor)) {
				saved.push_back(item.object);
			}
			for (auto* part : outfit->outfitItems) {
				auto* object = part ? part->As<RE::TESBoundObject>() : nullptr;
				if (!object || part->Is(RE::FormType::LeveledItem)) {
					continue;
				}
				auto* armor = Armo(part);
				if (!armor || !WornForm(a_actor, Slots(armor) & kMask)) {
					saved.push_back(object);
				}
			}
			SetBaseOutfit(a_actor, Nothing(), "outfit transferred to the inventory");
			Registry::SetRank(a_actor, "DOMNoOutfitFaction", 1);
			for (auto* object : saved) {  // RestoreCurrentEquipment
				if (Count(a_actor, object) <= 0) {
					a_actor->AddObjectToContainer(object, nullptr, 1, nullptr);
					if (auto* armor = Armo(object); armor && !IsItemDevice(armor) && !WornForm(a_actor, Slots(armor) & kMask)) {
						EquipLoose(a_actor, armor);
					}
				}
			}
			return outfit;
		}

		RE::BGSOutfit* TransferOutfitIfSettings(RE::Actor* a_actor)  // E 2797
		{
			if (!a_actor || In(a_actor, "DOMNoOutfitFaction")) {
				return nullptr;
			}
			if (OutfitIsToBeCleared(a_actor)) {
				return CheckAndTransferOutfit(a_actor);
			}
			auto* base = a_actor->GetActorBase();
			auto* outfit = base ? base->defaultOutfit : nullptr;
			Registry::SetRank(a_actor, "DOMNoOutfitFaction", outfit == Nothing() ? 2 : !outfit ? 3 : 0);
			return outfit;
		}

		void SetOldOutfit(RE::Actor* a_actor, RE::BGSOutfit* a_outfit)  // A 14596
		{
			if (!a_actor || !a_outfit || a_outfit == Nothing()) {
				return;
			}
			if (auto* person = Registry::Find(a_actor)) {
				person->oldOutfit = a_outfit->GetFormID();
			}
			if (OutfitIsToBeCleared(a_actor)) {
				auto* base = a_actor->GetActorBase();
				auto* current = base ? base->defaultOutfit : nullptr;
				if (current && current != Nothing() && SetBaseOutfit(a_actor, Nothing(), "old outfit kept for the release")) {
					Registry::SetRank(a_actor, "DOMNoOutfitFaction", 2);
				}
			}
		}

		void CheckAndSetOutfit(RE::Actor* a_actor)  // A 14624
		{
			if (In(a_actor, "DOMNoOutfitFaction")) {
				return;
			}
			SetOldOutfit(a_actor, TransferOutfitIfSettings(a_actor));
		}

		RE::BGSOutfit* OutfitProp(const char* a_property) { return Forms::PropAs<RE::BGSOutfit>("DOM_Equip", a_property); }

		void RestoreOutfit(RE::Actor* a_actor)  // E 2853 (restore_outfit_on_release is always true here)
		{
			if (!IsHumanoid(a_actor) || SharedBase(a_actor)) {
				return;
			}
			auto*          base = a_actor->GetActorBase();
			const auto*    person = Registry::Find(a_actor);
			RE::BGSOutfit* old = person && person->oldOutfit ? RE::TESForm::LookupByID<RE::BGSOutfit>(person->oldOutfit) : nullptr;
			if (!old || old == Nothing()) {
				old = base ? base->defaultOutfit : nullptr;
			}
			if (base && base->IsUnique() ? !Opt("RestoreOutfitUnique") : !Opt("RestoreOutfitSpawn")) {
				return;
			}
			if (!old || old == Nothing()) {
				const int love = Registry::Rank(a_actor, "DOMLoveDesire");
				if (love > 0) {
					if (love < 30) {
						old = OutfitProp("FineClothesOutfit01");
					} else if (love < 60) {
						old = OutfitProp("FineClothesOutfit02VariantWithHat");
					} else {
						static constexpr const char* jarl[] = { "JarlClothesOutfit01", "JarlClothesOutfit02", "JarlClothesOutfit03" };
						old = OutfitProp(jarl[std::uniform_int_distribution<int>(0, 2)(Rng())]);
					}
				} else {
					const int resignation = Registry::Rank(a_actor, "DOMTrainResignation");
					old = OutfitProp(resignation < 30 ? "PrisonerOutfit" : resignation < 60 ? "FarmClothesRandom" : resignation < 90 ? "BanditArmorMeleeNoShieldOutfit" : "HunterClothesRND");
				}
			}
			if (!old) {
				return;  // a player slave keeps no outfit (E 2919)
			}
			SetBaseOutfit(a_actor, old, "release: outfit restored");
			Registry::Remove(a_actor, "DOMNoOutfitFaction");
		}

		// ------------------------------------------------------------------------- the mind's flag setters (M 16630-16712)
		void SetAllowGearFaction(RE::Actor* a_actor)  // M 1184 -> E 2582 (slave)
		{
			const bool gear = IsHumanoid(a_actor) && !ShouldBeNaked(a_actor) && Opt("AllowSlavesGear");
			if (gear) {
				Registry::Remove(a_actor, "DOMShouldNotWearGear");
			} else if (!In(a_actor, "DOMShouldNotWearGear")) {
				Registry::SetRank(a_actor, "DOMShouldNotWearGear", 0);
			}
		}

		// The setters move the matching items in or out of the bundle at once; DoM's own re-equip event of each setter is
		// folded into the one equip pass the order makes at its end.
		void SetNakedFlag(RE::Actor* a_actor, bool a_value)
		{
			SetBool(a_actor, "DOMShouldBeNaked", a_value);
			SetAllowGearFaction(a_actor);
			auto* bag = Bag(a_actor, true);
			MoveClothesToContainer(a_actor, bag, a_value);
			if (!a_value) {
				GetArmorOrClothesFromContainer(a_actor, bag, !ShouldWearArmor(a_actor));
			}
		}

		void SetArmorFlag(RE::Actor* a_actor, bool a_value)
		{
			SetBool(a_actor, "DOMShouldWearArmor", a_value);
			auto* bag = Bag(a_actor, true);
			MoveArmorToContainer(a_actor, bag, !a_value);
			if (a_value) {
				GetArmorOrClothesFromContainer(a_actor, bag, false);
				if (HoldOverride(a_actor)) {
					GetShieldFromContainer(a_actor, bag);
				}
			}
		}

		void SetWeaponsFlag(RE::Actor* a_actor, bool a_value)
		{
			SetBool(a_actor, "DOMShouldHoldWeapons", a_value);
			auto* bag = Bag(a_actor, true);
			MoveWeaponsToContainer(a_actor, bag, !a_value);
			if (a_value) {
				if (!ShouldBeNaked(a_actor)) {
					GetWeaponsFromContainer(a_actor, bag);
				}
				if (ShouldWearArmor(a_actor)) {
					GetShieldFromContainer(a_actor, bag);
				}
			}
		}

		// ---------------------------------------------------------------------------- equip passes (A 5233-5530)
		enum class Pass
		{
			Order,    // EquipInventoryNow: animation, "puts her clothes back on" messages
			Refresh,  // EquipInventoryNowRefresh: the forced item rules, no message
			Silent    // EquipInventoryNowNoApply and the re-checks: no animation, no message
		};

		void EquipInventoryNow(RE::Actor* a_actor, bool a_anim, Pass a_pass, bool a_bypass, const char* a_why)
		{
			if (!a_actor || a_actor->IsPlayerRef()) {
				return;
			}
			BusyGuard  busy(a_actor);
			const auto flags = Current(a_actor);
			const bool wasNaked = IsNaked(a_actor);
			// A 5253 / 5262 / 5465: a runaway dresses whatever the orders say - the order pass (OnEquipInventory) equips
			// with EquipInventory()'s defaults while is_running_away (port gap, fixed 19.12: the orders were used)
			const bool runaway = a_pass == Pass::Order && IsRunningAway(a_actor);
			if (a_anim && a_pass != Pass::Silent) {
				const int  bits = InventoryBits(a_actor);
				const bool clothesInInventory = (bits & 1) != 0, bodyArmorInInventory = (bits & 32) != 0;
				const bool bodyArmorOn = Registry::Rank(a_actor, "DOMHasBodyArmor") > 1;
				if (!wasNaked) {
					if (runaway) {  // A 5253
						if (bodyArmorInInventory && !bodyArmorOn) {
							AnimDressUp(a_actor);
						}
					} else if (flags.naked) {
						AnimStrip(a_actor);
					} else if (flags.armor && bodyArmorInInventory && !bodyArmorOn) {
						AnimDressUp(a_actor);
					}
				} else if (runaway) {  // A 5262
					if (clothesInInventory || bodyArmorInInventory) {
						AnimDressUp(a_actor);
					}
				} else if (!flags.naked && (clothesInInventory || (flags.armor && bodyArmorInInventory))) {
					AnimDressUp(a_actor);
				}
			}
			const int bits = EquipInventory(a_actor, runaway ? Flags{} : flags, a_pass == Pass::Refresh, a_bypass);
			CheckInventoryBag(a_actor);
			ApplyEquipmentEffects(a_actor);
			const bool naked = IsNaked(a_actor);
			logger::info("clothes: {} {:08X} equip pass ({}): naked order {}, armor {}, weapons {} -> naked {}, items 0x{:02X}", Name(a_actor), a_actor->GetFormID(),
				a_why, flags.naked, flags.armor, flags.weapons, naked, bits);
			DropStaleTngCover(a_actor, a_why);
			if (a_pass == Pass::Order && a_anim && IsHumanoid(a_actor) && !IsRunningAway(a_actor) && !flags.naked && wasNaked) {  // A 5517
				Order(naked ? Name(a_actor) + " could use some clothes" : Name(a_actor) + " hastily puts " + Possessive(a_actor) + " clothes back on");
			}
		}

		// EquipInventoryNowForced (A 5286) -> OnEquipInventory(reason 2, msg) (A 5443): every piece is put on whatever the
		// orders say (EquipInventory() defaults), then a slave that should be naked and dressed - or a runaway that put
		// on clothes or armor - is noted "covering self"
		void EquipInventoryForced(RE::Actor* a_actor, const std::string& a_msg, bool a_anim, const char* a_why)
		{
			if (!a_actor || a_actor->IsPlayerRef()) {
				return;
			}
			BusyGuard  busy(a_actor);
			const bool wasNaked = IsNaked(a_actor);
			const bool hadArmor = Registry::Rank(a_actor, "DOMHasArmor") > 1;  // A 5462 had_armor
			if (a_anim) {  // A 5300-5307
				const int bits = InventoryBits(a_actor);
				if (!wasNaked) {
					// port gap, fixed 19.12: the dressed slave's body armor animation (A 5301-5303) was left out
					if ((bits & 32) != 0 && !(Registry::Rank(a_actor, "DOMHasBodyArmor") > 1)) {
						AnimDressUp(a_actor);
					}
				} else if ((bits & (1 | 32)) != 0) {
					AnimDressUp(a_actor);
				}
			}
			const int bits = EquipInventory(a_actor, Flags{}, false, true);
			CheckInventoryBag(a_actor);
			ApplyEquipmentEffects(a_actor);
			const bool naked = IsNaked(a_actor);
			logger::info("clothes: {} {:08X} forced equip pass ({}) -> naked {}, items 0x{:02X}", Name(a_actor), a_actor->GetFormID(), a_why, naked, bits);
			DropStaleTngCover(a_actor, a_why);
			if (!IsHumanoid(a_actor) || a_msg.empty()) {
				return;
			}
			if (ShouldBeNaked(a_actor)) {  // A 5505
				if (!naked && wasNaked) {
					Mind::SetNextPunishmentReasonForceMessage(a_actor, 2, a_msg);  // "covering self"
				}
			} else if (IsRunningAway(a_actor)) {  // A 5509-5514 (port gap, fixed 19.12): clothes or armor put on
				if ((!naked && wasNaked) || (!hadArmor && Registry::Rank(a_actor, "DOMHasArmor") > 1)) {
					Mind::SetNextPunishmentReasonForceMessage(a_actor, 2, a_msg);
				}
			}
		}

		// TryEquipInventory (A 18100)
		void TryEquipInventory(RE::Actor* a_actor, const char* a_why, bool a_anim = false)
		{
			if (In(a_actor, "DOMActionTied") || !ShouldBeNaked(a_actor)) {
				EquipInventoryNow(a_actor, a_anim, Pass::Order, false, a_why);
				return;
			}
			if (!CanMove(a_actor)) {
				return;
			}
			if (IsBounded(a_actor)) {
				EquipInventoryNow(a_actor, false, Pass::Order, false, a_why);
				return;
			}
			if (!Mind::TryWearClothes(a_actor)) {  // M 5753: doesn't dare to wear clothes
				EquipInventoryNow(a_actor, a_anim, Pass::Order, false, a_why);
				return;
			}
			EquipInventoryForced(a_actor, "feels ashamed and proceeds to put " + Possessive(a_actor) + " clothes on", a_anim, a_why);
		}

		// TryWearClothes (A 18128): the same without the canMove test, nothing while tied
		void TryWearClothesImpl(RE::Actor* a_actor, bool a_anim, const char* a_why)
		{
			if (In(a_actor, "DOMActionTied")) {
				return;
			}
			if (!ShouldBeNaked(a_actor)) {
				EquipInventoryNow(a_actor, a_anim, Pass::Order, false, a_why);
				return;
			}
			if (IsBounded(a_actor)) {
				EquipInventoryNow(a_actor, false, Pass::Order, false, a_why);
				return;
			}
			if (!Mind::TryWearClothes(a_actor)) {
				EquipInventoryNow(a_actor, a_anim, Pass::Order, false, a_why);
				return;
			}
			EquipInventoryForced(a_actor, "feels ashamed and proceeds to put " + Possessive(a_actor) + " clothes on", a_anim, a_why);
		}

		// ------------------------------------------------------------------------------------- strip (3, 4)
		// ForceEquip (A 14843): put a piece that must stay back on; false when a device/special holds its slot
		bool ForceEquip(RE::Actor* a_actor, RE::TESForm* a_form)
		{
			auto* armor = Armo(a_form);
			if (!IsWearable(a_form) || !armor || Equipped(a_actor, armor)) {
				return true;  // a weapon / torch / ammo is never "forced" back on (only worn armor pieces are)
			}
			if (IsItemDevice(armor)) {
				return true;  // a device in the inventory stays there, it is not put on (owner's rule, see EquipItemDevice)
			}
			auto* inSlot = WornForm(a_actor, Slots(armor) & kMask);
			if (!inSlot) {
				EquipLoose(a_actor, armor);
				return true;
			}
			if (IsItemDevice(inSlot) || IsItemSpecial(inSlot)) {
				return false;
			}
			if (IsItemSpecial(armor)) {
				EquipTight(a_actor, armor);
			} else {
				EquipLoose(a_actor, armor);
			}
			return true;
		}

		// DropItem (A 15072): deleted, given to the abuser (default), or dropped at the slave's feet. Every way goes
		// through Gear::TakeAway (R6): RemoveItem alone for a worn item, a held-but-not-worn one unequipped now and taken
		// on a later frame. a_tight: how a kept piece is unequipped (A 15177 / 15179: tight for a device / special piece)
		void DropItem(RE::Actor* a_actor, RE::Actor* a_abuser, RE::TESBoundObject* a_object, bool a_tight = false)
		{
			const auto n = Count(a_actor, a_object);
			if (n <= 0) {
				return;
			}
			if (KeepInInventory(a_actor, a_object)) {
				UnequipItem(a_actor, a_object, a_tight);  // contract 6: the shared base's outfit piece stays, unequipped
				return;
			}
			if (Opt("StripDeleteToggle")) {
				TakeAway(a_actor, a_object, n, Away::kDelete, nullptr, false, a_tight);
			} else if (Opt("StripLootToggle")) {
				TakeAway(a_actor, a_object, n, Away::kStore, a_abuser, false, a_tight);  // no abuser = removed, as Papyrus
			} else {
				TakeAway(a_actor, a_object, n, Away::kDrop, nullptr, false, a_tight);  // DropObject
			}
		}

		void StripAndDropItemArmor(RE::Actor* a_actor, RE::Actor* a_abuser, RE::TESObjectARMO* a_armor)  // A 15154
		{
			if (IsItemIgnore(a_armor)) {
				return;
			}
			if (IsItemSpecial(a_armor)) {
				ForceEquip(a_actor, a_armor);
				return;
			}
			if (IsItemDevice(a_armor) && ForceEquip(a_actor, a_armor)) {
				return;
			}
			if (!IsToBeStripped(a_armor) && ForceEquip(a_actor, a_armor)) {
				return;
			}
			const bool worn = Equipped(a_actor, a_armor);
			if (!worn && !Opt("StripUnequippedToggle")) {
				return;
			}
			// A 15177 / 15179 unequipped it (tight for a device / special piece) before DropItem. Deviation (R6): no unequip
			// in the same frame as the RemoveItem - RemoveItem takes a worn piece off itself; only a piece that stays in the
			// inventory (contract 6) is unequipped, tight or loose as DoM chose
			DropItem(a_actor, a_abuser, a_armor, worn && (IsItemDevice(a_armor) || IsItemSpecial(a_armor)));
		}

		void StripAndDropItemWeaponOrAmmo(RE::Actor* a_actor, RE::Actor* a_abuser, RE::TESBoundObject* a_item)  // A 15126 / 15140
		{
			if (!Opt("StripWeaponsToggle")) {
				return;
			}
			if (!Equipped(a_actor, a_item) && !Opt("StripUnequippedToggle")) {
				return;
			}
			// Deviation: no UnequipItem first (A 15135 / 15149). Taking a weapon off makes the engine queue its best weapon
			// straight back on, with the inventory entry it holds; RemoveItem in the same frame freed that entry and the
			// queued equip crashed the game on it (Hunting Shortbow, ActorEquipManager::EquipObject, 18.12). DropItem
			// unequips what stays in the inventory; RemoveItem takes an equipped item off itself (Gear::TakeAway, R6).
			DropItem(a_actor, a_abuser, a_item);
		}

		void StripAndDropItem(RE::Actor* a_actor, RE::Actor* a_abuser, RE::TESBoundObject* a_item, bool a_forced)  // A 15083 / 15107
		{
			if (!IsWearable(a_item) && !Opt("stripItemsToggle")) {
				return;
			}
			if (IsItemIgnore(a_item)) {
				return;
			}
			if (IsItemSpecial(a_item)) {
				ForceEquip(a_actor, a_item);
				return;
			}
			if (IsItemDevice(a_item) && ForceEquip(a_actor, a_item)) {
				return;
			}
			if (!a_forced && !IsToBeStripped(a_item) && ForceEquip(a_actor, a_item)) {
				return;
			}
			DropItem(a_actor, a_abuser, a_item);
		}

		enum Which : std::uint8_t
		{
			kArmorPart = 1,
			kWeaponPart = 2,
			kEverything = 4 | kArmorPart | kWeaponPart  // armor, weapons, ammo and the other items
		};

		// StripAndDrop / StripAndDropWeapons / StripAndDropArmor / StripAndDropWeaponsAndArmor (A 15184-15287); a_all =
		// StripAndDropAll (A 15289): every item, including what is not "to be stripped"
		void StripAndDrop(RE::Actor* a_actor, RE::Actor* a_abuser, std::uint8_t a_which, bool a_all)
		{
			{
				BusyGuard busy(a_actor);
				CheckAndSetOutfit(a_actor);
				for (const auto& item : Items(a_actor)) {
					auto* object = item.object;
					if (a_all) {
						StripAndDropItem(a_actor, a_abuser, object, true);
					} else if (auto* armor = Armo(object)) {
						if (a_which & kArmorPart) {
							StripAndDropItemArmor(a_actor, a_abuser, armor);
						}
					} else if (IsWeapon(object) || IsAmmo(object)) {
						if (a_which & kWeaponPart) {
							StripAndDropItemWeaponOrAmmo(a_actor, a_abuser, object);
						}
					} else if (a_which == kEverything) {
						StripAndDropItem(a_actor, a_abuser, object, false);
					}
				}
			}
			ApplyEquipmentEffects(a_actor);
		}

		// StripMore* (A 14951-15070): unequipped "loose", the items stay in the slave's inventory
		void StripAndKeepItem(RE::Actor* a_actor, RE::TESBoundObject* a_item, bool a_forced)  // A 14869 / 14891 / 14932
		{
			if (!IsWearable(a_item)) {
				return;
			}
			if (!Equipped(a_actor, a_item)) {
				if (a_forced ? (IsItemSpecial(a_item) || IsItemDevice(a_item)) : !IsToBeStripped(a_item)) {
					ForceEquip(a_actor, a_item);
				}
				return;
			}
			if (IsItemIgnore(a_item) || IsItemDevice(a_item) || IsItemSpecial(a_item)) {
				return;
			}
			if (!a_forced && !IsToBeStripped(a_item)) {
				return;
			}
			UnequipLoose(a_actor, a_item);
		}

		void StripMore(RE::Actor* a_actor, std::uint8_t a_which, bool a_all)
		{
			{
				BusyGuard busy(a_actor);
				CheckAndSetOutfit(a_actor);
				for (const auto& item : Items(a_actor)) {
					auto* object = item.object;
					if (a_all) {
						StripAndKeepItem(a_actor, object, true);
					} else if (IsArmor(object)) {
						if (a_which & kArmorPart) {
							StripAndKeepItem(a_actor, object, false);
						}
					} else if (IsWeapon(object) || IsAmmo(object)) {
						if ((a_which & kWeaponPart) && Opt("StripWeaponsToggle") && Equipped(a_actor, object)) {  // A 14910 / 14921
							UnequipLoose(a_actor, object);
						}
					} else if (a_which == kEverything) {
						StripAndKeepItem(a_actor, object, false);
					}
				}
			}
			ApplyEquipmentEffects(a_actor);
		}

		// StripMaybeDrop* (A 14787-14841)
		void StripMaybeDrop(RE::Actor* a_actor, RE::Actor* a_abuser, std::uint8_t a_which, bool a_all)
		{
			if (a_all || a_which == kEverything) {
				SetNakedFlag(a_actor, true);
			}
			if (a_all || ((a_which & kWeaponPart) != 0 && a_which != kEverything)) {
				SetWeaponsFlag(a_actor, false);
			}
			if (a_all || ((a_which & kArmorPart) != 0 && a_which != kEverything)) {
				SetArmorFlag(a_actor, false);
			}
			if (Opt("StripAndDropToggle")) {
				StripAndDrop(a_actor, a_abuser, a_which, a_all);
				return;
			}
			if (a_which == kEverything && !a_all) {
				if (Opt("StripWeaponsToggle")) {
					SetWeaponsFlag(a_actor, false);
				}
				if (Opt("StripShieldsToggle")) {
					SetArmorFlag(a_actor, false);
				}
			}
			StripMore(a_actor, a_which, a_all);
		}

		// ---------------------------------------------------------------------------------------- notifications
		std::string Be(RE::Actor*) { return " is"; }  // actorBeVerb: "is" for every NPC

		void StartUndressingForced(RE::Actor* a_actor, RE::Actor* a_abuser)  // M 19968: the mind trains fear / shame and says it
		{
			if (Mind::Has(a_actor)) {
				Mind::StartUndressingForced(a_actor, a_abuser);
				return;
			}
			Order("Ripping " + Name(a_actor) + " off of " + Possessive(a_actor) + " clothes ");
		}

		RE::Actor* Captive(RE::Actor* a_actor) { return Registry::IsCaptive(a_actor) ? a_actor : nullptr; }

		// ------------------------------------------------------------------------------------- first touch (1)
		// DOM_Mind's defaults for a new slave (M 957-959, M 1101-1114): armor allowed, weapons put away
		void Init(RE::Actor* a_actor, Registry::Person& a_person)
		{
			a_person.flags |= Registry::kClothesInit;
			if (!In(a_actor, "DOMShouldWearArmor")) {
				Registry::SetRank(a_actor, "DOMShouldWearArmor", 1);
			}
			if (!ShouldHoldWeapons(a_actor)) {
				UnequipHandheld(a_actor);
			}
			SetAllowGearFaction(a_actor);
			// M 1169 CheckAndSetOutfit at the capture (port gap, fixed 18.12: it ran only on a strip, so a slave told to stay
			// naked kept her base outfit, which the engine puts back on). EquipOutfit (M 1172) equips the new outfit:
			// DOMNothingOutfit with the default settings, so nothing to do here.
			CheckAndSetOutfit(a_actor);
			ApplyEquipmentEffects(a_actor);
			logger::info("clothes: {} {:08X} - clothing orders set up (naked {}, armor {}, weapons {})", Name(a_actor), a_actor->GetFormID(), ShouldBeNaked(a_actor),
				ShouldWearArmor(a_actor), ShouldHoldWeapons(a_actor));
		}

		void EnsureInit(RE::Actor* a_actor)
		{
			if (auto* person = Registry::Find(a_actor); person && person->Is(Registry::kCaptive) && !person->Is(Registry::kClothesInit)) {
				Init(a_actor, *person);
			}
		}

		// ------------------------------------------------------------------------------------------ orders
		void RipOffImpl(RE::Actor* a_actor, RE::Actor* a_abuser, bool a_all)  // Interact_UndressNoAnim / Interact_Undress / Interact_UndressAll
		{
			if (!a_actor) {
				return;
			}
			EnsureInit(a_actor);
			if (IsNaked(a_actor)) {
				Order(Name(a_actor) + Be(a_actor) + " already naked");
				return;
			}
			StartUndressingForced(a_actor, a_abuser);
			StripAndDrop(a_actor, a_abuser, kEverything, a_all);
			DropStaleTngCover(a_actor, "ripped off");
			logger::info("clothes: {} {:08X} ripped off{} by {:08X} -> naked {}", Name(a_actor), a_actor->GetFormID(), a_all ? " (everything)" : "",
				a_abuser ? a_abuser->GetFormID() : 0, IsNaked(a_actor));
		}

		void SetShouldBeNaked(RE::Actor* a_actor)  // A 17967
		{
			EnsureInit(a_actor);
			bool obeys;
			if (IsRunningAway(a_actor)) {
				obeys = false;
			} else if (IsBounded(a_actor)) {
				obeys = true;
			} else {
				obeys = Mind::AcceptsNakedOrder(a_actor);  // A 17972-17976
			}
			const bool wasNaked = IsNaked(a_actor);
			if (!obeys) {
				if (wasNaked && !IsHumanoid(a_actor)) {
					SetBool(a_actor, "DOMShouldBeNaked", true);  // DOM_Mind.SetShouldBeNakedSoft: creatures don't care
					SetAllowGearFaction(a_actor);
					return;
				}
				if (Mind::Has(a_actor)) {
					Mind::RefusesNakedOrder(a_actor, wasNaked);  // punishment reason 2 / 17 with its line, MakeAngryFor(10)
				} else {
					Order(Name(a_actor) + (wasNaked ? Be(a_actor) + " already naked and doesn't like it" : " does not want to go around naked"));
				}
				SetNakedFlag(a_actor, false);
				logger::info("clothes: {} {:08X} refused to stay naked", Name(a_actor), a_actor->GetFormID());
				return;
			}
			if (!wasNaked) {
				Order(IsBounded(a_actor) ? Name(a_actor) + Be(a_actor) + " being ripped-off of " + Possessive(a_actor) + " clothes" : Name(a_actor) + " starts undressing");
			} else if (IsHumanoid(a_actor)) {
				Order(Name(a_actor) + Be(a_actor) + " already naked");
			}
			if (!ShouldBeNaked(a_actor)) {
				SetNakedFlag(a_actor, true);
			}
			if (ShouldWearArmor(a_actor)) {
				SetArmorFlag(a_actor, false);
			}
			if (ShouldHoldWeapons(a_actor)) {
				SetWeaponsFlag(a_actor, false);
			}
			EquipInventoryNow(a_actor, true, Pass::Order, true, "should be naked");
			if (!wasNaked) {
				Order(Name(a_actor) + " will go around naked");
			}
		}

		void UnsetShouldBeNaked(RE::Actor* a_actor)  // A 18032
		{
			EnsureInit(a_actor);
			if (ShouldBeNaked(a_actor)) {
				SetNakedFlag(a_actor, false);
			}
			EquipInventoryNow(a_actor, true, Pass::Order, true, "may dress");
		}

		void SetWearAllImpl(RE::Actor* a_actor)  // A 18048
		{
			EnsureInit(a_actor);
			SetNakedFlag(a_actor, false);
			SetArmorFlag(a_actor, true);
			SetWeaponsFlag(a_actor, true);
			EquipInventoryNow(a_actor, true, Pass::Order, true, "wear all");
		}

		// the panel's Dress button (owner's request, not a DoM order): the undo of "go around naked". DoM's
		// UnsetShouldBeNaked lifts only the naked order, and the armor order that SetShouldBeNaked turned off stays
		// off, so a warrior who owns no clothes "could use some clothes" and stays naked. Here the armor order comes
		// back too (DoM's default for a new slave); weapons stay as they are.
		void DressAgainImpl(RE::Actor* a_actor)
		{
			EnsureInit(a_actor);
			if (ShouldBeNaked(a_actor)) {
				SetNakedFlag(a_actor, false);
			}
			if (!ShouldWearArmor(a_actor)) {
				SetArmorFlag(a_actor, true);
			}
			EquipInventoryNow(a_actor, true, Pass::Order, true, "dress again");
		}

		void HoldWeapons(RE::Actor* a_actor)  // A 14647
		{
			EnsureInit(a_actor);
			const bool had = Registry::Rank(a_actor, "DOMHasWeapon") > 0;
			if (!HoldOverride(a_actor)) {
				SetWeaponsFlag(a_actor, true);
			}
			EquipInventoryNow(a_actor, false, Pass::Order, false, "hold weapons");
			const bool has = Registry::Rank(a_actor, "DOMHasWeapon") > 0;
			if (!had && has) {
				Order(Name(a_actor) + " hastily equips " + Possessive(a_actor) + " weapons");
			} else if (!has) {
				Order(Name(a_actor) + " agrees but doesn't have any suitable weapon");
			} else {
				Order(Name(a_actor) + " agrees and will now hold weapons");
			}
		}

		void HoldNoWeapons(RE::Actor* a_actor)  // A 14669
		{
			EnsureInit(a_actor);
			if (HoldOverride(a_actor)) {
				SetWeaponsFlag(a_actor, false);
			}
			EquipInventoryNow(a_actor, false, Pass::Order, true, "no weapons");
		}

		void ArmorMessages(RE::Actor* a_actor, bool a_hadBody, bool a_hadArmor, bool a_hadShield)  // A 14706-14721
		{
			const bool body = Registry::Rank(a_actor, "DOMHasBodyArmor") > 1, armor = Registry::Rank(a_actor, "DOMHasArmor") > 1,
					   shield = Registry::Rank(a_actor, "DOMHasShield") > 0;
			const auto name = Name(a_actor);
			if (!a_hadBody && body) {
				Order(name + " hastily puts on " + Possessive(a_actor) + " armor");
			} else if (!a_hadArmor && armor) {
				Order(name + " hastily puts on some pieces of armor");
			} else if (ShouldBeNaked(a_actor)) {
				Order(!a_hadShield && shield ? name + " fastens " + Possessive(a_actor) + " shield" : name + " agrees and will now use shields");
			} else if (IsNaked(a_actor)) {
				Order(shield ? name + " agrees but only has a shield" : name + " agrees but doesn't have any protective armor");
			} else {
				Order(name + " agrees and will now wear armor");
			}
		}

		void WearArmor(RE::Actor* a_actor)  // A 14686
		{
			EnsureInit(a_actor);
			const bool hadBody = Registry::Rank(a_actor, "DOMHasBodyArmor") > 1, hadArmor = Registry::Rank(a_actor, "DOMHasArmor") > 1,
					   hadShield = Registry::Rank(a_actor, "DOMHasShield") > 0;
			if (!ShouldWearArmor(a_actor)) {
				SetArmorFlag(a_actor, true);
			}
			EquipInventoryNow(a_actor, true, Pass::Order, false, "wear armor");
			ArmorMessages(a_actor, hadBody, hadArmor, hadShield);
		}

		void WearNoArmor(RE::Actor* a_actor)  // A 14723
		{
			EnsureInit(a_actor);
			if (ShouldWearArmor(a_actor)) {
				SetArmorFlag(a_actor, false);
			}
			EquipInventoryNow(a_actor, !IsNaked(a_actor), Pass::Order, true, "no armor");
		}

		void HoldWeaponsAndWearArmor(RE::Actor* a_actor)  // A 14736
		{
			EnsureInit(a_actor);
			const bool hadWeapon = Registry::Rank(a_actor, "DOMHasWeapon") > 0, hadBody = Registry::Rank(a_actor, "DOMHasBodyArmor") > 1,
					   hadArmor = Registry::Rank(a_actor, "DOMHasArmor") > 1, hadShield = Registry::Rank(a_actor, "DOMHasShield") > 0;
			SetWeaponsFlag(a_actor, true);
			SetArmorFlag(a_actor, true);
			EquipInventoryNow(a_actor, true, Pass::Order, false, "weapons and armor");
			ArmorMessages(a_actor, hadBody, hadArmor, hadShield);
			const bool has = Registry::Rank(a_actor, "DOMHasWeapon") > 0;
			Order(!hadWeapon && has ? Name(a_actor) + " hastily equips " + Possessive(a_actor) + " weapons" :
			      !has              ? Name(a_actor) + " agrees but doesn't have any suitable weapon" :
			                          Name(a_actor) + " agrees and will now hold weapons");
		}

		void HoldNoWeaponsAndWearNoArmor(RE::Actor* a_actor)  // A 14776
		{
			EnsureInit(a_actor);
			SetWeaponsFlag(a_actor, false);
			SetArmorFlag(a_actor, false);
			EquipInventoryNow(a_actor, !IsNaked(a_actor), Pass::Order, true, "no weapons, no armor");
		}

		void OrderStripImpl(RE::Actor* a_actor, RE::Actor* a_abuser, bool a_all)  // A 16979 Interact_Strip / A 17011 Interact_StripAll
		{
			EnsureInit(a_actor);
			if (!a_all && IsNaked(a_actor)) {
				Order(Name(a_actor) + Be(a_actor) + " already naked");
				return;
			}
			if (In(a_actor, "DOMActionTied")) {
				Order(Name(a_actor) + Be(a_actor) + " restrained and can't move enough to undress!");
				return;
			}
			if (!Mind::StartUndressing(a_actor, a_abuser)) {  // M 19995 refused: should_be_naked = false; the "No" line is dialogue-side
				if (ShouldBeNaked(a_actor)) {
					SetNakedFlag(a_actor, false);
				}
				return;
			}
			if (!Mind::Has(a_actor)) {
				Order(Name(a_actor) + " starts undressing like a good slave");  // the mind says its own line
			}
			AnimStrip(a_actor);
			StripMaybeDrop(a_actor, a_abuser, kEverything, a_all);
		}

		// Interact_StripNoChoice (A 16998) / Interact_UndressNoChoice (A 16943): no refusal, no "already naked" line
		void StripNoChoice(RE::Actor* a_actor, RE::Actor* a_abuser, bool a_anim, bool a_forced)
		{
			EnsureInit(a_actor);
			if (IsNaked(a_actor)) {
				return;
			}
			if (a_forced && a_abuser != a_actor) {
				StartUndressingForced(a_actor, a_abuser);
			} else if (a_abuser != a_actor && a_anim && !In(a_actor, "DOMActionTied")) {
				AnimStrip(a_actor);
			}
			StripMore(a_actor, kEverything, false);
		}

		// ---------------------------------------------------------------------- NPCs that are not captives (K 4273 / 4300)
		RE::BGSOutfit* TransferOutfitIfUnique(RE::Actor* a_actor)  // E 2836
		{
			auto* base = a_actor->GetActorBase();
			if (!base || !base->IsUnique()) {
				return base ? base->defaultOutfit : nullptr;
			}
			return CheckAndTransferOutfit(a_actor);  // a unique base is the NPC's own
		}

		void EquipOutfit(RE::Actor* a_actor, const Flags& a_flags, bool a_bypass)  // E 1496
		{
			auto* base = a_actor->GetActorBase();
			auto* outfit = base ? base->defaultOutfit : nullptr;
			if (!outfit || outfit == Nothing()) {
				return;
			}
			for (auto* part : outfit->outfitItems) {
				if (part && !part->Is(RE::FormType::LeveledItem)) {
					EquipItemWearable(a_actor, part, a_flags, false, a_bypass);
				}
			}
		}

		void NpcDress(RE::Actor* a_actor, bool a_naked)
		{
			if (!a_actor) {
				return;
			}
			const bool wasNaked = !HasEquippedClothes(a_actor);
			TransferOutfitIfUnique(a_actor);
			const Flags flags{ false, a_naked, !a_naked, false };  // dress: armor allowed, no weapons; undress: nothing allowed
			EquipOutfit(a_actor, flags, true);
			EquipInventory(a_actor, flags, false, true);
			const bool naked = !HasEquippedClothes(a_actor);
			if (!naked) {
				if (wasNaked) {
					Forms::StopCombatAlarm(a_actor);
					AnimDressUp(a_actor);
				}
				Registry::Remove(a_actor, "DOMIsNaked");
			} else {
				if (!wasNaked) {
					Forms::StopCombatAlarm(a_actor);
					const auto* base = a_actor->GetActorBase();
					Anim(a_actor, base && base->GetSex() == RE::SEX::kFemale ? "DOMArrok_Undress_G1" : "DOMArrok_Undress_G0");
				}
				Registry::SetRank(a_actor, "DOMIsNaked", 1);
			}
			logger::info("clothes: {} {:08X} (not a captive) {} -> naked {}", Name(a_actor), a_actor->GetFormID(), a_naked ? "undressed" : "dressed", naked);
		}

		// ------------------------------------------------------------------------------------- re-checks (7)
		bool MenuOpen()
		{
			auto* ui = RE::UI::GetSingleton();
			return ui && ui->IsMenuOpen(RE::ContainerMenu::MENU_NAME);
		}

		bool Restricted(RE::Actor* a_actor) { return ShouldBeNaked(a_actor) || !ShouldWearArmor(a_actor) || !ShouldHoldWeapons(a_actor); }

		// shim events: queued once more, then checked again on the main thread
		template <class F>
		void Later(RE::Actor* a_actor, RE::TESForm* a_form, F a_fn)
		{
			if (!a_actor || !a_form) {
				return;
			}
			const auto handle = a_actor->GetHandle();
			const auto formID = a_form->GetFormID();
			SKSE::GetTaskInterface()->AddTask([handle, formID, a_fn] {
				auto actor = handle.get();
				auto* form = RE::TESForm::LookupByID(formID);
				if (actor && form && Registry::IsCaptive(actor.get()) && !Forms::IsDeadState(actor.get()) && !g_busy.contains(actor->GetFormID())) {
					a_fn(actor.get(), form);
				}
			});
		}

		void OnEquipped(RE::Actor* a_actor, RE::TESForm* a_form)  // A 5028
		{
			if (MenuOpen() || !IsWearable(a_form) || IsItemIgnore(a_form) || IsItemDevice(a_form) || IsItemSpecial(a_form) || IsLight(a_form)) {
				return;
			}
			// A 5040 is_on_duty, A 5049 a pick or the broom while is_working, A 5053 the punishment weapon while
			// is_training (port gap, fixed 19.12: the whip of a slave told to punish her trainees was taken off again)
			if (ActorAlias::IsOnDuty(a_actor)) {
				return;
			}
			if (ActorAlias::IsWorkingWithTools(a_actor) && (IsWeaponMineTool(a_form) || a_form == Forms::Prop("DOM_Equip", "Broom01"))) {
				return;
			}
			if (ActorAlias::IsTraining(a_actor) && Devices::IsWeaponPunishment(a_form)) {
				return;
			}
			if (!Restricted(a_actor) || !Equipped(a_actor, a_form)) {
				return;
			}
			EquipItemWearable(a_actor, a_form, Current(a_actor));
			if (!Equipped(a_actor, a_form)) {
				logger::info("clothes: {} {:08X} put on {} by itself - taken off again (orders)", Name(a_actor), a_actor->GetFormID(), FormName(a_form));
				ApplyEquipmentEffects(a_actor);
			}
		}

		void OnAdded(RE::Actor* a_actor, RE::TESForm* a_form)  // A 4939
		{
			if (Drinks::OnGift(a_actor, a_form)) {  // A 4948: a drink given through OrderDrink's gift menu is drunk
				return;
			}
			if (!IsWearable(a_form) || IsItemIgnore(a_form) || Devices::IsDDLockable(a_form)) {
				return;
			}
			const bool open = MenuOpen();
			if (open) {
				g_changedOpen.insert(a_actor->GetFormID());
				if (!Opt("InstantEquipToggle")) {
					return;
				}
			}
			EquipItemWearable(a_actor, a_form, Current(a_actor));
			ApplyEquipmentEffects(a_actor);
		}

		void OnRemoved(RE::Actor* a_actor, RE::TESForm* a_form)  // A 4990
		{
			if (!IsWearable(a_form) || IsItemIgnore(a_form)) {
				return;
			}
			if (!MenuOpen()) {
				ApplyEquipmentEffects(a_actor);
				return;
			}
			g_changedOpen.insert(a_actor->GetFormID());
			if (Opt("InstantUnEquipToggle")) {
				EquipInventoryNow(a_actor, false, Pass::Order, false, "item taken while the inventory is open");
			}
		}

		RE::Actor* Crosshair()
		{
			auto* pick = RE::CrosshairPickData::GetSingleton();
			auto  ref = pick ? pick->GetActiveTarget().get() : nullptr;
			return ref ? ref->As<RE::Actor>() : nullptr;
		}

		bool Fleeing(RE::Actor* a_actor) { return In(a_actor, "DOMActionFleeing"); }  // DOM_Core.IsFleeing
	}

	// =================================================================================================== public
	void SetNaked(RE::Actor* a_actor, bool a_naked)
	{
		if (Captive(a_actor)) {
			a_naked ? SetShouldBeNaked(a_actor) : UnsetShouldBeNaked(a_actor);
		}
	}

	void TryWearClothes(RE::Actor* a_actor, bool a_anim)  // A 18128, from the mind's mood setter (M 300)
	{
		if (Captive(a_actor) && !Busy(a_actor)) {
			EnsureInit(a_actor);
			TryWearClothesImpl(a_actor, a_anim, "mood change");
		}
	}

	// A 13487 CorrectBehaviour "covering self": SendOrderEquipInventory, the plain equip pass of the current orders
	void EquipNow(RE::Actor* a_actor, bool a_anim, const char* a_why)
	{
		if (Captive(a_actor) && !Busy(a_actor)) {
			EnsureInit(a_actor);
			EquipInventoryNow(a_actor, a_anim, Pass::Order, false, a_why);
		}
	}

	// A 2284 SendOrderEquipInventoryForced -> OnOrderEquipInventoryForced (A 3196: reason 2 with a message, else 1) ->
	// EquipInventoryNowForced (A 5286)
	void EquipForced(RE::Actor* a_actor, const std::string& a_msg, bool a_anim)
	{
		if (Captive(a_actor) && !Busy(a_actor)) {
			EnsureInit(a_actor);
			EquipInventoryForced(a_actor, a_msg, a_anim, a_msg.empty() ? "forced" : a_msg.c_str());
		}
	}

	void SetOrders(RE::Actor* a_actor, bool a_naked, bool a_armor, bool a_weapons, bool a_anim, const char* a_why)
	{
		if (!Captive(a_actor)) {
			return;
		}
		EnsureInit(a_actor);
		if (ShouldBeNaked(a_actor) != a_naked) {
			SetNakedFlag(a_actor, a_naked);
		}
		if (ShouldWearArmor(a_actor) != a_armor) {
			SetArmorFlag(a_actor, a_armor);
		}
		if (HoldOverride(a_actor) != a_weapons) {
			SetWeaponsFlag(a_actor, a_weapons);
		}
		EquipInventoryNow(a_actor, a_anim, Pass::Order, true, a_why);
	}

	void StripNoRefusal(RE::Actor* a_actor, RE::Actor* a_abuser, bool a_anim, bool a_forced)
	{
		if (Captive(a_actor)) {
			StripNoChoice(a_actor, a_abuser, a_anim, a_forced);
		}
	}

	void ToggleWeapons(RE::Actor* a_actor)  // K 6790 DOMDoHoldWeapons
	{
		if (!Captive(a_actor)) {
			return;
		}
		const bool fighter = In(a_actor, "DOMShouldFightForPlayer");
		if (HoldOverride(a_actor)) {
			if (fighter) {
				Order(Name(a_actor) + " will only carry weapons when set to assist the player.");
			}
			HoldNoWeapons(a_actor);
		} else {
			if (fighter) {
				Order(Name(a_actor) + " will always carry weapons.");
			}
			HoldWeapons(a_actor);
		}
	}

	void ToggleArmor(RE::Actor* a_actor)  // K 6815 DOMDoWearArmor
	{
		if (Captive(a_actor)) {
			EnsureInit(a_actor);
			ShouldWearArmor(a_actor) ? WearNoArmor(a_actor) : WearArmor(a_actor);
		}
	}

	void WearAll(RE::Actor* a_actor)
	{
		if (Captive(a_actor)) {
			SetWearAllImpl(a_actor);
		}
	}

	void DressAgain(RE::Actor* a_actor)
	{
		if (Captive(a_actor)) {
			DressAgainImpl(a_actor);
		}
	}

	void OpenBundle(RE::Actor* a_actor)
	{
		if (Captive(a_actor)) {
			OpenInventoryBag(a_actor);
		}
	}

	void RipOff(RE::Actor* a_actor, bool a_all)
	{
		if (Captive(a_actor)) {
			RipOffImpl(a_actor, RE::PlayerCharacter::GetSingleton(), a_all);
		}
	}

	void OrderStrip(RE::Actor* a_actor, bool a_all)
	{
		if (Captive(a_actor)) {
			OrderStripImpl(a_actor, RE::PlayerCharacter::GetSingleton(), a_all);
		}
	}

	bool Busy(RE::Actor* a_actor) { return a_actor && g_busy.contains(a_actor->GetFormID()); }

	void OnRelease(RE::Actor* a_actor)
	{
		auto* person = Registry::Find(a_actor);
		if (!a_actor || !person) {
			return;
		}
		const bool dead = Forms::IsDeadState(a_actor);
		g_dropped.erase(a_actor->GetFormID());
		if (auto* bag = Bag(a_actor, false)) {  // A 1243 EmptyInventoryBag
			// OwnerGetsBundle: the player gets it; else it goes back to the slave - a corpse is not touched, so the player
			RE::TESObjectREFR* to = Opt("OwnerGetsBundle") || dead ? static_cast<RE::TESObjectREFR*>(RE::PlayerCharacter::GetSingleton()) : a_actor;
			GiveAll(bag, to);
			bag->Disable();
			bag->SetDelete(true);
			logger::info("clothes: bundle of {} {:08X} emptied into {} and deleted", Name(a_actor), a_actor->GetFormID(), to == a_actor ? "the slave" : "the player");
			person->bag = 0;
		}
		// A 1256: RestoreOutfit unconditionally, a dead captive too (port gap, fixed 19.12: a corpse kept DOMNothingOutfit
		// on its own base). RestoreOutfit still never writes a shared base (kSharedBase, contract 6).
		RestoreOutfit(a_actor);
		person->oldOutfit = 0;
		g_loaded.erase(a_actor->GetFormID());
	}

	void OnGame()
	{
		g_busy.clear();
		g_loaded.clear();
		g_wealth.clear();
		g_changedOpen.clear();
		g_menuWasOpen = false;
		g_dropped.clear();
	}

	void OnPostLoad() { g_loaded.clear(); }

	void Tick()
	{
		static auto last = std::chrono::steady_clock::now();
		const auto  now = std::chrono::steady_clock::now();
		if (now - last < 1s) {
			return;
		}
		last = now;
		const bool open = MenuOpen();
		for (const auto id : Registry::Captives()) {
			auto* actor = RE::TESForm::LookupByID<RE::Actor>(id);
			auto* person = Registry::Find(id);
			if (!actor || !person || !actor->Is3DLoaded() || Forms::IsDeadState(actor)) {
				g_loaded.erase(id);
				continue;
			}
			if (!person->Is(Registry::kClothesInit)) {
				Init(actor, *person);
			}
			// wait_sandbox StartBehaviour drops the bundle once, EndBehaviour picks it up; after a load a bundle left
			// on the ground by a slave that no longer waits is picked up
			if (person->behaviour == Behaviour::Sandbox) {
				if (g_dropped.insert(id).second) {
					DropInventoryBag(actor);
				}
			} else if (g_dropped.erase(id) > 0 || (person->bag && !open)) {
				PickupInventoryBag(actor);
			}
			// 3D just came back (cell load, game load): the engine re-equips the outfit and best gear - the orders again
			if (g_loaded.insert(id).second && Restricted(actor) && !open) {
				EquipInventoryNow(actor, false, Pass::Silent, false, "3D loaded");
			}
		}
		if (g_menuWasOpen && !open) {  // A 4930 CloseInventory -> TryEquipInventory
			for (const auto id : g_changedOpen) {
				if (auto* actor = RE::TESForm::LookupByID<RE::Actor>(id); actor && Registry::IsCaptive(actor)) {
					TryEquipInventory(actor, "inventory closed");
				}
			}
			g_changedOpen.clear();
		}
		g_menuWasOpen = open;
	}

	void Install()
	{
		int missing = 0;
		for (const char* name : { "DOMShouldBeNaked", "DOMShouldWearArmor", "DOMShouldHoldWeapons", "DOMIsNaked", "DOMNoOutfitFaction", "DOMNothingOutfit",
				 "DOMInventoryBag", "DOMTonyMarker", "DOMHasWeapon", "DOMHasArmor", "DOMHasBodyArmor", "DOMHasShield", "DOMShouldNotWearGear" }) {
			if (!Forms::Find(name)) {
				++missing;
			}
		}
		logger::info("clothes: installed, {} required form(s) missing; strip: loot {}, delete {}, always drop {}, unequipped too {}, weapons {}; bundle {}", missing,
			Opt("StripLootToggle"), Opt("StripDeleteToggle"), Opt("StripAndDropToggle"), Opt("StripUnequippedToggle"), Opt("StripWeaponsToggle"),
			Opt("UseActorBundle"));
	}

	// ==================================================================================== DOM_Equip, the library
	// The DOM_Equip natives beyond the clothing orders (E <line>). They follow the same rules as the orders: no pass,
	// gift or clone ever puts on a restraint (owner's rule), a shared base keeps its outfit.
	namespace
	{
		using C = Shim::Call;

		RE::TESForm*    EquipProp(const char* a_property) { return Forms::Prop("DOM_Equip", a_property); }
		RE::BGSKeyword* EquipKw(const char* a_property) { return Forms::PropAs<RE::BGSKeyword>("DOM_Equip", a_property); }
		bool            HasEquipKw(RE::TESForm* a_form, const char* a_property)
		{
			auto* kw = EquipKw(a_property);
			auto* keywords = a_form && kw ? a_form->As<RE::BGSKeywordForm>() : nullptr;
			return keywords && keywords->HasKeyword(kw);
		}

		std::vector<RE::TESObjectARMO*> WornArmor(RE::Actor* a_actor)
		{
			std::vector<RE::TESObjectARMO*> out;
			if (!a_actor) {
				return out;
			}
			for (auto& [object, data] : a_actor->GetInventory([](RE::TESBoundObject& a_obj) { return a_obj.IsArmor(); })) {
				if (data.first > 0 && data.second && data.second->IsWorn()) {
					if (auto* armor = object->As<RE::TESObjectARMO>()) {
						out.push_back(armor);
					}
				}
			}
			return out;
		}

		void AddOne(RE::Actor* a_actor, RE::TESForm* a_form)  // DOM_EquipUtil.AddItemNoChange
		{
			auto* object = a_form ? a_form->As<RE::TESBoundObject>() : nullptr;
			if (a_actor && object && Count(a_actor, object) <= 0) {
				a_actor->AddObjectToContainer(object, nullptr, 1, nullptr);
			}
		}

		Flags FlagsOf(C& c, std::size_t a_first)  // (use_light, should_be_naked, should_wear_armor, should_hold_weapons)
		{
			return { c.Arg<bool>(a_first), c.Arg<bool>(a_first + 1), c.Arg<bool>(a_first + 2), c.Arg<bool>(a_first + 3) };
		}

		RE::TESForm* FindLight(RE::Actor* a_actor)  // E 1947: a light of her own, else a torch
		{
			for (const auto& item : Items(a_actor)) {
				if (IsLight(item.object)) {
					return item.object;
				}
			}
			return EquipProp("Torch01");
		}

		int Material(RE::TESForm* a_cuffs)  // E 1872
		{
			if (HasEquipKw(a_cuffs, "ArmorMaterialFiber")) {
				return 1;
			}
			if (HasEquipKw(a_cuffs, "ArmorMaterialSteel")) {
				return 4;
			}
			if (HasEquipKw(a_cuffs, "ArmorMaterialIron")) {
				return 3;
			}
			return HasEquipKw(a_cuffs, "ArmorMaterialLeather") ? 2 : 1;
		}

		float MaterialModifier(RE::TESForm* a_cuffs)  // E 1888
		{
			if (Devices::HasFurnitureKeyword(a_cuffs)) {
				return 5.0f;
			}
			if (HasEquipKw(a_cuffs, "ArmorMaterialSteel")) {
				return 4.0f;
			}
			if (HasEquipKw(a_cuffs, "ArmorMaterialIron")) {
				return 3.0f;
			}
			if (HasEquipKw(a_cuffs, "ArmorMaterialLeather")) {
				return 2.5f;
			}
			return HasEquipKw(a_cuffs, "ArmorMaterialFiber") ? 2.0f : 1.0f;
		}

		bool IsWeaponWhip(RE::TESForm* a_form)  // E 2084
		{
			if (HasEquipKw(a_form, "WeapMaterialLeather") || Pah::IsWeaponWhip(a_form)) {
				return true;
			}
			// WeapTypeWhip (Whips.esp 0xAF76) and WeapTypeWhipAA (NewArmoury.esp 0x20F2A1, else 0x31BD77), E 150-158
			auto* data = RE::TESDataHandler::GetSingleton();
			auto* keywords = a_form ? a_form->As<RE::BGSKeywordForm>() : nullptr;
			if (!data || !keywords) {
				return false;
			}
			const std::pair<RE::FormID, std::string_view> whips[] = { { 0x00AF76, "Whips.esp"sv }, { 0x20F2A1, "NewArmoury.esp"sv }, { 0x31BD77, "NewArmoury.esp"sv } };
			for (const auto& [id, plugin] : whips) {
				auto* kw = data->LookupModByName(plugin) ? data->LookupForm<RE::BGSKeyword>(id, plugin) : nullptr;
				if (kw && keywords->HasKeyword(kw)) {
					return true;
				}
			}
			return false;
		}

		RE::BGSListForm* MineTools() { return Forms::PropAs<RE::BGSListForm>("DOM_Equip", "mineOreToolsList"); }

		void EquipPick(RE::Actor* a_actor)  // E 1994
		{
			auto*        list = MineTools();
			RE::TESForm* tool = nullptr;
			if (list && !list->forms.empty()) {
				for (auto* f : list->forms) {  // a tool of the list she already has, else one of them at random
					if (f && Count(a_actor, f->As<RE::TESBoundObject>()) > 0) {
						tool = f;
					}
				}
				if (!tool) {
					tool = list->forms[std::uniform_int_distribution<std::size_t>(0, list->forms.size() - 1)(Rng())];
					AddOne(a_actor, tool);
				}
			}
			if (!tool) {  // E 2016: just a pickaxe
				tool = EquipProp("weapPickaxe");
				AddOne(a_actor, tool);
			}
			EquipLoose(a_actor, tool);
		}

		void UnequipPick(RE::Actor* a_actor)  // E 2025
		{
			if (auto* list = MineTools()) {
				for (auto* f : list->forms) {
					if (f && Count(a_actor, f->As<RE::TESBoundObject>()) > 0) {
						UnequipLoose(a_actor, f);
					}
				}
			}
		}

		int EquipBestWeapon(RE::Actor* a_actor)  // E 2316
		{
			auto*      weapon = EquippedWeapon(a_actor);
			auto*      ammo = LeftHandAmmo(a_actor);
			float      xWeapon = weapon && ShouldEquipWeapon(a_actor, weapon) ? WeaponValue(a_actor, weapon) : 0.0f;
			float      xAmmo = ammo ? AmmoValue(a_actor, ammo) : 0.0f;
			const bool hadWeapon = weapon != nullptr, hadAmmo = ammo != nullptr;
			auto*      bestWeapon = weapon;
			auto*      bestAmmo = ammo;
			for (const auto& item : Items(a_actor)) {
				if (auto* w = item.object->As<RE::TESObjectWEAP>(); w && w != bestWeapon) {
					const float x = ShouldEquipWeapon(a_actor, w) ? WeaponValue(a_actor, w) : 0.0f;
					if (x > xWeapon) {
						bestWeapon = w;
						xWeapon = x;
					}
				} else if (auto* a = item.object->As<RE::TESAmmo>(); a && a != bestAmmo) {
					const float x = AmmoValue(a_actor, a);
					if (x > xAmmo) {
						bestAmmo = a;
						xAmmo = x;
					}
				}
			}
			if (bestWeapon != weapon) {
				EquipLoose(a_actor, bestWeapon);
			}
			if (bestAmmo != ammo) {
				EquipLoose(a_actor, bestAmmo);
			}
			return ((hadWeapon || bestWeapon != weapon) ? 8 : 0) + ((hadAmmo || bestAmmo != ammo) ? 16 : 0);
		}

		bool HasShameClothes(RE::Actor* a_actor)  // E 2462
		{
			for (auto* armor : WornArmor(a_actor)) {
				if (HasEquipKw(armor, "ClothingPoor") || HasEquipKw(armor, "ClothingSexy") || HasEquipKw(armor, "ClothingShame") || HasKw(armor, "EroticArmor")) {
					return true;
				}
			}
			if (Devices::WornDDHumiliating(a_actor)) {
				return true;
			}
			if (auto* body = WornForm(a_actor, kBody)) {
				// SOS_SKSE.IsRevealing (E 2491) is not ported: Schlongs of Skyrim is not an SE mod
				return Opt("ShameArea52") && (Slots(body) & 0x00400000) != 0;
			}
			return HasEquippedClothes(a_actor);  // E 2497, as written
		}

		int HasJewelry(RE::Actor* a_actor)  // E 2546: the gold value of her jewelry and rich clothes, devices not counted
		{
			int value = 0;
			for (const auto& item : Items(a_actor)) {
				if (IsItemDevice(item.object)) {
					continue;
				}
				if (ProcessItemJewelry(item.object) || HasEquipKw(item.object, "ClothingRich")) {
					value += item.object->GetGoldValue();
				}
			}
			return value;
		}

		// A 4842 SetJewelryStatus: the jewelry (in 50-gold points) and the gold she carries; what was taken makes her
		// angry, what was given flatters her greed. The first reading of a session (DoM: -1, or initializing) only
		// records the values.

		void SetJewelryStatus(RE::Actor* a_actor)
		{
			if (!a_actor || a_actor->IsPlayerRef()) {
				return;
			}
			const float jewelry = static_cast<float>(HasJewelry(a_actor)) / 50.0f;  // has_jewelry setter: value / 50
			const float gold = static_cast<float>(a_actor->GetGoldAmount());       // DOM_Equip.HasGold
			SetInt(a_actor, "DOMHasJewelry", static_cast<int>(jewelry));
			const auto it = g_wealth.find(a_actor->GetFormID());
			const bool first = it == g_wealth.end();
			const auto [oldJewelry, oldGold] = first ? std::pair{ jewelry, gold } : it->second;
			g_wealth[a_actor->GetFormID()] = { jewelry, gold };
			auto* mind = first ? nullptr : Mind::Find(a_actor);
			if (!mind) {
				return;
			}
			float diff = oldJewelry - jewelry;
			if (diff > 1.0f) {  // taken: 1 point every 50 gold, at most 50
				mind->MakeAngryForTaken(std::min(diff, 50.0f));
			} else if (diff < 0.0f) {  // given: 1 point every 100 gold, at most 25
				const float amount = std::min(-diff / 2.0f, 25.0f);
				if (amount >= 1.0f) {
					mind->MakeFlatteredForGreed(amount);
					if (!Opt("StripJewelryToggle") || !ShouldBeNaked(a_actor)) {  // only when she actually wears it
						mind->CheckAndRegisterKink(83, 0.25f);                       // "wearing jewelry"
					}
				}
			}
			diff = oldGold - gold;
			if (diff > 1.0f) {  // gold taken: 1 point every 50 gold, at least 1 from 5 gold on, at most 50
				float amount = std::min(diff / 50.0f, 50.0f);
				if (amount < 1.0f && diff >= 5.0f) {
					amount = 1.0f;
				}
				if (amount >= 1.0f) {
					mind->MakeAngryForTaken(amount);
				}
			} else if (diff < 0.0f) {  // gold given: 1 point every 100 gold, from 50 gold on
				const float amount = std::min(-diff / 100.0f, 25.0f);
				if (amount >= 0.5f) {
					mind->MakeFlatteredForGreed(amount);
				}
			}
		}

		void SetAllowGear(RE::Actor* a_actor, bool a_allowed, bool a_slave)  // E 2582
		{
			if (!a_actor || a_actor->IsPlayerRef()) {
				return;
			}
			const bool allowed = a_allowed && (a_slave ? Opt("AllowSlavesGear") : Opt("AllowSlaversGear"));
			if (allowed) {
				Registry::Remove(a_actor, "DOMShouldNotWearGear");
			} else if (!In(a_actor, "DOMShouldNotWearGear")) {
				Registry::SetRank(a_actor, "DOMShouldNotWearGear", 0);
			}
		}

		// E 2615 CheckCloneEquipment: the clone gets the original's outfit and what she carries, nothing doubled. This
		// plugin makes no clones (the same NPC is kept); the library function stays usable.
		void CheckCloneEquipment(RE::TESNPC* a_originalBase, RE::Actor* a_original, RE::Actor* a_clone)
		{
			if (!a_original || !a_clone) {
				return;
			}
			Vm::CallNative(a_clone, "RemoveAllItems", Vm::Callback{}, static_cast<RE::TESObjectREFR*>(nullptr), false, false);  // clone.RemoveAllItems()
			auto* cloneBase = a_clone->GetActorBase();
			auto* outfit = a_originalBase ? a_originalBase->defaultOutfit : nullptr;
			// never written to an actor base shared with other NPCs (Registry kSharedBase)
			if (outfit && cloneBase && outfit != cloneBase->defaultOutfit && !SharedBase(a_clone)) {
				Vm::CallNative(a_clone, "SetOutfit", Vm::Callback{}, outfit, false);
			}
			for (const auto& item : Items(a_original)) {
				if (IsItemDevice(item.object) || Count(a_clone, item.object) > 0) {
					continue;  // E 2631 skipped Defeat's devices; here no restraint at all is copied (owner's rule)
				}
				if (auto* armor = Armo(item.object)) {
					if (!WornForm(a_clone, Slots(armor) & kMask)) {
						a_clone->AddObjectToContainer(armor, nullptr, 1, nullptr);
						EquipLoose(a_clone, armor);
					}
				} else if (item.object->Is(RE::FormType::Weapon)) {
					if (!EquippedWeapon(a_clone)) {
						a_clone->AddObjectToContainer(item.object, nullptr, 1, nullptr);
					}
				} else {
					a_clone->AddObjectToContainer(item.object, nullptr, 1, nullptr);
				}
			}
		}

		// E 2657-2763: DoM kept one form list (DOMSavedEquipment) as a scratch pad between a save and a restore; the
		// same single list lives in memory here
		std::vector<RE::FormID> g_savedEquipment;

		void SaveCurrentEquipment(RE::Actor* a_actor)  // E 2659
		{
			g_savedEquipment.clear();
			if (!a_actor) {
				return;
			}
			for (const auto& item : Items(a_actor)) {
				g_savedEquipment.push_back(item.object->GetFormID());
			}
			auto* base = a_actor->GetActorBase();
			if (auto* outfit = base ? base->defaultOutfit : nullptr) {
				for (auto* part : outfit->outfitItems) {
					auto* armor = Armo(part);
					if (part && !IsItemDevice(part) && (!armor || !WornForm(a_actor, Slots(armor) & kMask))) {
						g_savedEquipment.push_back(part->GetFormID());
					}
				}
			}
		}

		void RestoreCurrentEquipment(RE::Actor* a_actor)  // E 2731
		{
			for (auto it = g_savedEquipment.rbegin(); a_actor && it != g_savedEquipment.rend(); ++it) {
				auto* object = RE::TESForm::LookupByID<RE::TESBoundObject>(*it);
				if (!object || Count(a_actor, object) > 0) {
					continue;
				}
				a_actor->AddObjectToContainer(object, nullptr, 1, nullptr);
				// owner's rule: a restraint given back is not put on
				if (auto* armor = Armo(object); armor && !IsItemDevice(armor) && !WornForm(a_actor, Slots(armor) & kMask)) {
					EquipLoose(a_actor, armor);
				}
			}
			g_savedEquipment.clear();
		}

		RE::TESForm* BestOf(C& c, const std::function<bool(RE::TESForm*)>& a_matches, const Value& a_value, std::size_t a_bestArg)
		{
			return Best(c.Arg<RE::TESObjectREFR*>(1), a_matches, a_value, c.Arg<RE::TESForm*>(a_bestArg));
		}

		void DefineLibrary()
		{
			const auto E = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Equip", a_fn, std::move(a_handler)); };
			const auto A = [](C& c, std::size_t i) { return c.Arg<RE::Actor*>(i); };
			const auto F = [](C& c, std::size_t i) { return c.Arg<RE::TESForm*>(i); };
			const auto R = [](C& c, std::size_t i) { return c.Arg<RE::TESObjectREFR*>(i); };
			E("Initialize", [](C&) { logger::info("clothes: DOM_Equip.Initialize - native"); });
			E("LogInfo", [](C& c) { logger::info("DOM_Equip: {}", c.Arg<std::string>(0)); });
			E("LogTrace", [](C& c) {
				if (Opt("VerboseEquip")) {
					logger::info("DOM_Equip: {}", c.Arg<std::string>(0));
				}
			});
			// the bundle and containers (E 185-815)
			E("CreateInventoryBag", [A](C& c) { c.Return(A(c, 0) ? Bag(A(c, 0), true) : nullptr); });
			E("GetAllFromContainer", [A, R](C& c) { GiveAll(R(c, 1), A(c, 0)); });
			E("MoveWeaponsToContainer", [A, R](C& c) { if (A(c, 0)) { MoveWeaponsToContainer(A(c, 0), R(c, 1), c.Arg<bool>(2)); } });
			E("MoveArmorToContainer", [A, R](C& c) { if (A(c, 0)) { MoveArmorToContainer(A(c, 0), R(c, 1), c.Arg<bool>(2)); } });
			E("MoveClothesToContainer", [A, R](C& c) { if (A(c, 0)) { MoveClothesToContainer(A(c, 0), R(c, 1), c.Arg<bool>(2)); } });
			E("MoveShieldToContainer", [A, R](C& c) {  // E 502
				auto* actor = A(c, 0);
				auto* bag = R(c, 1);
				if (!actor || !bag) {
					return;
				}
				for (const auto& item : Items(actor)) {
					if (IsShield(item.object) && !KeepInInventory(actor, item.object)) {
						// E 518-520 UnEquipItemTight + RemoveItem. Deviation (R6): the whole stack leaves - RemoveItem
						// alone (Gear::TakeAway), never an unequip in the same frame
						MoveItem(actor, item.object, item.count, bag, true);
					}
				}
			});
			E("GetWeaponsFromContainer", [A, R](C& c) { if (A(c, 0)) { GetWeaponsFromContainer(A(c, 0), R(c, 1)); } });
			E("GetArmorFromContainer", [A, R](C& c) { if (A(c, 0)) { GetArmorOrClothesFromContainer(A(c, 0), R(c, 1), false); } });
			E("GetClothesFromContainer", [A, R](C& c) { if (A(c, 0)) { GetArmorOrClothesFromContainer(A(c, 0), R(c, 1), true); } });
			E("GetShieldFromContainer", [A, R](C& c) { if (A(c, 0)) { GetShieldFromContainer(A(c, 0), R(c, 1)); } });
			E("GetBestWeaponFromContainer", [A](C& c) {  // E 344
				auto* a = A(c, 0);
				c.Return(BestOf(c, IsWeaponMelee, [a](RE::TESForm* f) { return WeaponValue(a, f->As<RE::TESObjectWEAP>()); }, 2));
			});
			E("GetBestMissileFromContainer", [A](C& c) {  // E 374
				auto* a = A(c, 0);
				c.Return(BestOf(c, IsWeaponMissile, [a](RE::TESForm* f) { return WeaponValue(a, f->As<RE::TESObjectWEAP>()); }, 2));
			});
			E("GetBestAmmoFromContainer", [A](C& c) {  // E 405
				auto*     a = A(c, 0);
				const int type = WeaponType(c.Arg<RE::TESObjectWEAP*>(2));
				c.Return(BestOf(c, [type](RE::TESForm* f) { return IsAmmo(f) && IsCompatibleAmmo(f, type); },
					[a](RE::TESForm* f) { return AmmoValue(a, f->As<RE::TESAmmo>()); }, 3));
			});
			E("GetBestArmorFromContainer", [A](C& c) {  // E 754
				auto*      a = A(c, 0);
				const auto slot = static_cast<std::uint32_t>(c.Arg<std::int32_t>(2));
				c.Return(BestOf(c, [slot](RE::TESForm* f) { return IsArmor(f) && (Slots(Armo(f)) & slot) != 0; }, [a](RE::TESForm* f) { return ArmorValue(a, Armo(f)); }, 3));
			});
			E("GetBestClothesFromContainer", [A](C& c) {  // E 785
				auto*      a = A(c, 0);
				const auto slot = static_cast<std::uint32_t>(c.Arg<std::int32_t>(2));
				c.Return(BestOf(c, [slot](RE::TESForm* f) { return IsClothes(f) && (Slots(Armo(f)) & slot) != 0; }, [a](RE::TESForm* f) { return ArmorValue(a, Armo(f)); }, 3));
			});
			E("GetFormInInventoryByKeyword", [A](C& c) {  // E 817
				auto*        actor = A(c, 0);
				auto*        kw = c.Arg<RE::BGSKeyword*>(1);
				RE::TESForm* found = nullptr;
				if (actor && kw) {
					for (const auto& item : Items(actor)) {
						if (auto* keywords = item.object->As<RE::BGSKeywordForm>(); keywords && keywords->HasKeyword(kw)) {
							found = item.object;
							break;
						}
					}
				}
				c.Return(found);
			});
			// equip primitives and passes (E 837-1527)
			E("EquipItemTight", [A, F](C& c) { EquipTight(A(c, 0), F(c, 1)); });
			E("UnEquipItemTight", [A, F](C& c) { UnequipTight(A(c, 0), F(c, 1)); });
			E("EquipItemLoose", [A, F](C& c) { EquipLoose(A(c, 0), F(c, 1)); });
			E("UnEquipItemLoose", [A, F](C& c) { UnequipLoose(A(c, 0), F(c, 1)); });
			E("EquipInventory", [A](C& c) { c.Return(static_cast<std::int32_t>(A(c, 0) ? EquipInventory(A(c, 0), FlagsOf(c, 1), false, false) : 0)); });
			E("EquipItemMisc", [A, F](C& c) {  // E 915: a light in the pose that holds one
				if (c.Arg<bool>(3) && c.Arg<std::int32_t>(2) == 31) {
					EquipLoose(A(c, 0), F(c, 1));
				}
			});
			E("EquipItemSpecial", [A, F](C& c) {  // E 927 (a wig, an overlay slot; never a restraint)
				if (!IsItemDevice(F(c, 1))) {
					EquipTight(A(c, 0), F(c, 1));
				}
			});
			E("EquipItemDevice", [F](C& c) {  // E 938: refused by the owner's rule
				logger::info("clothes: DOM_Equip.EquipItemDevice({:08X}) refused - restraints are put on only by the restraint orders", F(c, 1) ? F(c, 1)->GetFormID() : 0);
			});
			E("EquipItemArmorNaked", [A](C& c) {  // E 960
				auto* actor = A(c, 0);
				auto* armor = c.Arg<RE::TESObjectARMO*>(1);
				if (!actor || !armor || IsItemDevice(armor)) {  // a device is neither put on nor taken off by a pass
					return;
				}
				if (!IsToBeStripped(armor)) {
					EquipLoose(actor, armor);
				} else {
					UnequipLoose(actor, armor);
				}
			});
			E("EquipItemArmorClothes", [A](C& c) { if (A(c, 0)) { EquipItemArmorClothes(A(c, 0), c.Arg<RE::TESObjectARMO*>(1), c.Arg<RE::TESObjectARMO*>(2)); } });
			E("EquipItemShield", [A](C& c) {
				if (A(c, 0)) {
					EquipItemShield(A(c, 0), c.Arg<RE::TESObjectARMO*>(1), c.Arg<RE::TESObjectARMO*>(2), { false, c.Arg<bool>(3), c.Arg<bool>(4), c.Arg<bool>(5) });
				}
			});
			E("EquipItemArmor", [A](C& c) {
				if (A(c, 0)) {
					EquipItemArmor(A(c, 0), c.Arg<RE::TESObjectARMO*>(1), { false, c.Arg<bool>(2), c.Arg<bool>(3), c.Arg<bool>(4) });
				}
			});
			E("EquipItemTool", [A](C& c) { c.Return(A(c, 0) && EquipItemTool(A(c, 0), c.Arg<RE::TESObjectWEAP*>(1), c.Arg<RE::TESObjectWEAP*>(2))); });
			E("EquipItemWeapon", [A](C& c) { if (A(c, 0)) { EquipItemWeapon(A(c, 0), c.Arg<RE::TESObjectWEAP*>(1), c.Arg<bool>(2)); } });
			E("EquipItemAmmo", [A](C& c) { if (A(c, 0)) { EquipItemAmmo(A(c, 0), c.Arg<RE::TESAmmo*>(1), c.Arg<bool>(2)); } });
			E("EquipItemForm", [A, F](C& c) { c.Return(static_cast<std::int32_t>(A(c, 0) ? EquipItemForm(A(c, 0), F(c, 1), FlagsOf(c, 2), false, false) : 0)); });
			E("EquipItemFormForced", [A, F](C& c) { c.Return(static_cast<std::int32_t>(A(c, 0) ? EquipItemForm(A(c, 0), F(c, 1), FlagsOf(c, 2), true, false) : 0)); });
			E("EquipItemWearable", [A, F](C& c) { c.Return(static_cast<std::int32_t>(A(c, 0) ? EquipItemWearable(A(c, 0), F(c, 1), FlagsOf(c, 2)) : 0)); });
			E("EquipItemWearableForced", [A, F](C& c) {
				c.Return(static_cast<std::int32_t>(A(c, 0) ? EquipItemWearable(A(c, 0), F(c, 1), FlagsOf(c, 2), true) : 0));
			});
			E("EquipLeveledItem", [A, F](C& c) {  // E 1487: akRef.AddItem(the_leveleditem, abSilent = true)
				auto* list = F(c, 1) ? F(c, 1)->As<RE::TESLevItem>() : nullptr;
				if (A(c, 0) && list) {
					Vm::CallNative(A(c, 0), "AddItem", Vm::Callback{}, static_cast<RE::TESForm*>(list), static_cast<std::int32_t>(1), true);
				}
			});
			E("EquipOutfit", [A](C& c) { if (A(c, 0)) { EquipOutfit(A(c, 0), FlagsOf(c, 1), false); } });
			// item tests (E 1529-2316)
			E("ProcessToBeStripped", [F](C& c) { c.Return(ProcessToBeStripped(F(c, 0))); });
			E("ProcessItemHeels", [F](C& c) { c.Return(ProcessItemHeels(F(c, 0))); });
			E("ProcessItemLingerie", [F](C& c) { c.Return(ProcessItemLingerie(F(c, 0))); });
			E("ProcessItemJewelry", [F](C& c) { c.Return(ProcessItemJewelry(F(c, 0))); });
			E("ProcessItemDevice", [F](C& c) { c.Return(ProcessItemDevice(F(c, 0))); });
			E("ProcessItemIgnore", [F](C& c) { c.Return(ProcessItemIgnore(F(c, 0))); });
			E("ProcessItemSpecial", [F](C& c) { c.Return(ProcessItemSpecial(F(c, 0))); });
			E("IsItemDevice", [F](C& c) { c.Return(IsItemDevice(F(c, 0))); });
			E("IsItemIgnore", [F](C& c) { c.Return(IsItemIgnore(F(c, 0))); });
			E("IsItemSpecial", [F](C& c) { c.Return(IsItemSpecial(F(c, 0))); });
			E("IsToBeStripped", [F](C& c) { c.Return(IsToBeStripped(F(c, 0))); });
			E("isWig", [](C& c) { c.Return(IsWig(c.Arg<RE::TESObjectARMO*>(0))); });
			E("GetMaterial", [F](C& c) { c.Return(static_cast<std::int32_t>(Material(F(c, 0)))); });
			E("GetMaterialModifier", [F](C& c) { c.Return(MaterialModifier(F(c, 0))); });
			E("FindLight", [A](C& c) { c.Return(FindLight(A(c, 0))); });
			E("IsLight", [F](C& c) { c.Return(IsLight(F(c, 0))); });
			E("EquipLight", [A](C& c) {  // E 1973
				auto* light = FindLight(A(c, 0));
				AddOne(A(c, 0), light);
				EquipLoose(A(c, 0), light);
			});
			E("UnequipLight", [A](C& c) { UnequipLoose(A(c, 0), FindLight(A(c, 0))); });
			E("CheckLight", [A](C& c) {  // E 1960: a light in either hand, else one is lit
				auto* actor = A(c, 0);
				if (!actor) {
					return;
				}
				for (const bool left : { true, false }) {
					if (auto* held = actor->GetEquippedObject(left); held && IsLight(held)) {
						return;
					}
				}
				auto* light = FindLight(actor);
				AddOne(actor, light);
				EquipLoose(actor, light);
			});
			E("EquipPick", [A](C& c) { if (A(c, 0)) { EquipPick(A(c, 0)); } });
			E("UnequipPick", [A](C& c) { if (A(c, 0)) { UnequipPick(A(c, 0)); } });
			E("IsWeaponMineTool", [F](C& c) { c.Return(IsWeaponMineTool(F(c, 0))); });
			E("EquipBroom", [A](C& c) {
				AddOne(A(c, 0), EquipProp("Broom01"));
				EquipLoose(A(c, 0), EquipProp("Broom01"));
			});
			E("UnequipBroom", [A](C& c) { UnequipLoose(A(c, 0), EquipProp("Broom01")); });
			E("IsCleaningTool", [F](C& c) { c.Return(F(c, 0) && F(c, 0) == EquipProp("Broom01")); });
			E("EquipWhip", [A](C& c) {
				AddOne(A(c, 0), EquipProp("DOMWhip"));
				EquipLoose(A(c, 0), EquipProp("DOMWhip"));
			});
			E("UnequipWhip", [A](C& c) {  // E 2073: a second whip goes
				auto*      actor = A(c, 0);
				auto*      whip = EquipProp("DOMWhip");
				auto*      object = whip ? whip->As<RE::TESBoundObject>() : nullptr;
				const auto n = actor && object ? Count(actor, object) : 0;
				if (n == 1) {
					UnequipLoose(actor, whip);  // E 2076
				} else if (n > 1) {
					// E 2076 + 2079: unequip, then one whip removed. Deviation (R6): not in the same frame - the worn (or
					// held) whip is unequipped now and the second one goes on a later frame (Gear::TakeAway)
					TakeAway(actor, object, 1, Away::kDelete, nullptr, true, false);
				}
			});
			E("IsWeaponWhip", [F](C& c) { c.Return(IsWeaponWhip(F(c, 0))); });
			E("IsWeaponCane", [F](C& c) { c.Return(HasEquipKw(F(c, 0), "WeapMaterialWood")); });  // E 2104
			E("IsWeaponSlap", [F](C& c) { c.Return(HasEquipKw(F(c, 0), "WeapTypeUnarmed")); });   // E 2114
			E("EquipWeapon", [A](C& c) { c.Return(static_cast<std::int32_t>(A(c, 0) ? EquipBestWeapon(A(c, 0)) : 0)); });
			E("ShouldEquipWeapon", [A](C& c) { c.Return(A(c, 0) && ShouldEquipWeapon(A(c, 0), c.Arg<RE::TESObjectWEAP*>(1))); });
			E("ShouldEquipShield", [A](C& c) { c.Return(A(c, 0) && ShouldEquipShield(A(c, 0))); });
			// state (E 2462-2611)
			E("HasShameClothes", [A](C& c) { c.Return(A(c, 0) && HasShameClothes(A(c, 0))); });
			E("HasEquippedClothes", [A](C& c) { c.Return(A(c, 0) && HasEquippedClothes(A(c, 0))); });
			E("HasClothes", [A](C& c) {  // E 2531
				bool found = false;
				for (const auto& item : Items(A(c, 0))) {
					if (IsArmor(item.object) && IsToBeStripped(item.object)) {
						found = true;
						break;
					}
				}
				c.Return(found);
			});
			E("HasJewelry", [A](C& c) { c.Return(static_cast<std::int32_t>(A(c, 0) ? HasJewelry(A(c, 0)) : 0)); });
			E("HasGold", [A](C& c) {
				auto* gold = EquipProp("Gold001");
				c.Return(static_cast<std::int32_t>(Count(A(c, 0), gold ? gold->As<RE::TESBoundObject>() : nullptr)));
			});
			E("SetAllowGearFaction", [A](C& c) { SetAllowGear(A(c, 0), c.Arg<bool>(1), c.Arg<bool>(2)); });
			E("CheckCloneEquipment", [](C& c) { CheckCloneEquipment(c.Arg<RE::TESNPC*>(0), c.Arg<RE::Actor*>(1), c.Arg<RE::Actor*>(2)); });
			E("SaveCurrentEquipment", [A](C& c) { SaveCurrentEquipment(A(c, 0)); });
			E("RestoreCurrentEquipment", [A](C& c) { RestoreCurrentEquipment(A(c, 0)); });
			E("OutfitIsToBeCleared", [A](C& c) { c.Return(A(c, 0) && OutfitIsToBeCleared(A(c, 0))); });
			// E 2853: the outfit the capture took is kept here (the registry's oldOutfit), not passed by the caller
			E("RestoreOutfit", [A](C& c) {
				if (A(c, 0) && c.Arg<bool>(3)) {
					RestoreOutfit(A(c, 0));
				}
			});
		}
	}

	void Define()
	{
		// --- DOM_Actor (the slot's alias script: the captive is SelfActor) ----------------------------------------
		const auto self = [](Shim::Call& a_call) { return Captive(a_call.SelfActor()); };
		const auto abuser = [](Shim::Call& a_call) { return a_call.Arg<RE::Actor*>(0); };

		Shim::On("DOM_Actor", "Interact_UndressNoAnim", [=](Shim::Call& c) { RipOffImpl(self(c), abuser(c), false); });
		// the paired undress animation (JSON "DOMUndress" with the abuser) and the answer line are not ported
		Shim::On("DOM_Actor", "Interact_Undress", [=](Shim::Call& c) { RipOffImpl(self(c), abuser(c), false); });
		Shim::On("DOM_Actor", "Interact_UndressAll", [=](Shim::Call& c) { RipOffImpl(self(c), abuser(c), true); });
		Shim::On("DOM_Actor", "Interact_UndressNoChoice", [=](Shim::Call& c) {
			if (auto* a = self(c)) {
				StripNoChoice(a, abuser(c), c.Arg<bool>(1), true);
			}
		});
		Shim::On("DOM_Actor", "Interact_Strip", [=](Shim::Call& c) {
			if (auto* a = self(c)) {
				OrderStripImpl(a, abuser(c), false);
			}
		});
		Shim::On("DOM_Actor", "Interact_StripAll", [=](Shim::Call& c) {
			if (auto* a = self(c)) {
				OrderStripImpl(a, abuser(c), true);
			}
		});
		Shim::On("DOM_Actor", "Interact_StripNoChoice", [=](Shim::Call& c) {
			if (auto* a = self(c)) {
				StripNoChoice(a, abuser(c), c.Arg<bool>(1), false);
			}
		});
		Shim::On("DOM_Actor", "SetShouldBeNaked", [=](Shim::Call& c) {
			if (auto* a = self(c)) {
				SetShouldBeNaked(a);
			}
		});
		Shim::On("DOM_Actor", "UnsetShouldBeNaked", [=](Shim::Call& c) {
			if (auto* a = self(c)) {
				UnsetShouldBeNaked(a);
			}
		});
		Shim::On("DOM_Actor", "SetWearAll", [=](Shim::Call& c) {
			if (auto* a = self(c)) {
				SetWearAllImpl(a);
			}
		});
		Shim::On("DOM_Actor", "HoldWeapons", [=](Shim::Call& c) {
			if (auto* a = self(c)) {
				HoldWeapons(a);
			}
		});
		Shim::On("DOM_Actor", "HoldNoWeapons", [=](Shim::Call& c) {
			if (auto* a = self(c)) {
				HoldNoWeapons(a);
			}
		});
		Shim::On("DOM_Actor", "WearArmor", [=](Shim::Call& c) {
			if (auto* a = self(c)) {
				WearArmor(a);
			}
		});
		Shim::On("DOM_Actor", "WearNoArmor", [=](Shim::Call& c) {
			if (auto* a = self(c)) {
				WearNoArmor(a);
			}
		});
		Shim::On("DOM_Actor", "HoldWeaponsAndWearArmor", [=](Shim::Call& c) {
			if (auto* a = self(c)) {
				HoldWeaponsAndWearArmor(a);
			}
		});
		Shim::On("DOM_Actor", "HoldNoWeaponsAndWearNoArmor", [=](Shim::Call& c) {
			if (auto* a = self(c)) {
				HoldNoWeaponsAndWearNoArmor(a);
			}
		});
		struct Strip
		{
			const char*  name;
			std::uint8_t which;
			bool         all;
		};
		static constexpr Strip strips[] = { { "StripMaybeDrop", kEverything, false }, { "StripMaybeDropWeapons", kWeaponPart, false },
			{ "StripMaybeDropArmor", kArmorPart, false }, { "StripMaybeDropWeaponsAndArmor", kArmorPart | kWeaponPart, false },
			{ "StripMaybeDropAll", kEverything, true } };
		for (const auto& strip : strips) {
			Shim::On("DOM_Actor", strip.name, [=](Shim::Call& c) {
				if (auto* a = self(c)) {
					EnsureInit(a);
					StripMaybeDrop(a, abuser(c), strip.which, strip.all);
				}
			});
		}
		Shim::On("DOM_Actor", "SetOldOutfit", [=](Shim::Call& c) {
			if (auto* a = self(c)) {
				SetOldOutfit(a, c.Arg<RE::BGSOutfit*>(0));
			}
		});
		Shim::On("DOM_Actor", "EquipOutfit", [=](Shim::Call& c) {  // A 14636
			if (auto* a = self(c)) {
				EquipOutfit(a, { false, false, true, false }, true);
				EquipInventoryNow(a, false, Pass::Refresh, true, "outfit");
			}
		});
		Shim::On("DOM_Actor", "TryWearClothes", [=](Shim::Call& c) {
			if (auto* a = self(c)) {
				TryWearClothesImpl(a, c.Arg<bool>(0), "try wear clothes");
			}
		});
		Shim::On("DOM_Actor", "UnequipAll", [=](Shim::Call& c) {  // A 5109
			if (auto* a = self(c)) {
				{
					BusyGuard busy(a);
					for (const auto& item : Items(a)) {
						UnequipLoose(a, item.object);
					}
				}
				ApplyEquipmentEffects(a);
			}
		});
		Shim::On("DOM_Actor", "get:is_naked", [=](Shim::Call& c) { c.Return(IsNaked(c.SelfActor())); });
		// both also refresh the arms flag (CoD, 18.12): OnEquipped skips devices, and DD equips its own from its scripts
		Shim::On("DOM_Actor", "OnObjectEquipped", [](Shim::Call& c) {
			Later(c.SelfActor(), c.Arg<RE::TESForm*>(0), [](RE::Actor* a, RE::TESForm* f) {
				Devices::RefreshArms(a);
				OnEquipped(a, f);
			});
		});
		Shim::On("DOM_Actor", "OnObjectUnEquipped", [](Shim::Call& c) {  // A 5072: DoM does nothing
			Later(c.SelfActor(), c.Arg<RE::TESForm*>(0), [](RE::Actor* a, RE::TESForm*) { Devices::RefreshArms(a); });
		});
		Shim::On("DOM_Actor", "OnItemAdded", [](Shim::Call& c) { Later(c.SelfActor(), c.Arg<RE::TESForm*>(0), OnAdded); });
		Shim::On("DOM_Actor", "OnItemRemoved", [](Shim::Call& c) { Later(c.SelfActor(), c.Arg<RE::TESForm*>(0), OnRemoved); });

		// --- DOM_Mind / DOM_Equip ---------------------------------------------------------------------------------
		// DOM_Mind.SetShouldBeNakedSoft (M 16726) belongs to the mind (MindLife.cpp), which does the same two steps
		// the "transfer outfit" dialogue line: DOMSlaveTransferOutfit -> CheckAndTransferOutfit + SetOldOutfit
		Shim::On("DOM_Equip", "CheckAndTransferOutfit", [](Shim::Call& c) {
			auto* a = c.Arg<RE::Actor*>(0);
			c.Return(a ? CheckAndTransferOutfit(a) : static_cast<RE::BGSOutfit*>(nullptr));
		});
		Shim::On("DOM_Equip", "TransferOutfitIfSettings", [](Shim::Call& c) {
			auto* a = c.Arg<RE::Actor*>(0);
			c.Return(a ? TransferOutfitIfSettings(a) : static_cast<RE::BGSOutfit*>(nullptr));
		});
		Shim::On("DOM_Equip", "TransferOutfitIfUnique", [](Shim::Call& c) {
			auto* a = c.Arg<RE::Actor*>(0);
			c.Return(a ? TransferOutfitIfUnique(a) : static_cast<RE::BGSOutfit*>(nullptr));
		});

		// --- DOM_Keys: the [Undress] / [Redress] lines for an NPC that is not a slave ------------------------------
		Shim::On("DOM_Keys", "DOMDoNPCDressUp", [](Shim::Call& c) { NpcDress(c.Arg<RE::Actor*>(0), false); });
		Shim::On("DOM_Keys", "DOMDoNPCUnDress", [](Shim::Call& c) { NpcDress(c.Arg<RE::Actor*>(0), true); });

		// --- the bundle: DOM_Actor's own functions, the key / dialogue entry (DOMThugOpenBundle -> DOMDoOpenInventoryBag)
		Shim::On("DOM_Actor", "OpenInventoryBag", [=](Shim::Call& c) {
			if (auto* a = self(c)) {
				OpenInventoryBag(a);
			}
		});
		Shim::On("DOM_Actor", "DropInventoryBag", [=](Shim::Call& c) {
			if (auto* a = self(c)) {
				DropInventoryBag(a);
			}
		});
		Shim::On("DOM_Actor", "PickupInventoryBag", [=](Shim::Call& c) {
			if (auto* a = self(c)) {
				PickupInventoryBag(a);
			}
		});
		// K 6469 (DOMThugOpenBundle too): a slave opens its bundle; anyone else falls back to K 6443 DOMDoOpenInventory,
		// which opens a recruited slaver's inventory (isADOMActor).
		// Deviation: DoM gave a slaver a bundle of its own (A 4906 on the slaver slot); the port's bundles are the
		// captives' (Registry person bag, emptied on release) - a slaver's inventory opens instead.
		Shim::On("DOM_Keys", "DOMDoOpenInventoryBag", [](Shim::Call& c) {
			auto* a = c.Arg<RE::Actor*>(0);
			if (Captive(a)) {
				OpenBundle(a);
			} else if (a && Registry::IsSlaver(a) && !Forms::IsDeadState(a)) {
				Captivity::OpenInventory(a);
			}
		});
		// K 537: the bundle key opens the bundle, with the modifier the inventory (the inventory key is Captivity's)
		Input::Bind("invbagkey", [](bool a_modifier) {
			if (auto* target = Captive(Crosshair())) {
				a_modifier ? Captivity::OpenInventory(target) : OpenInventoryBag(target);
			} else if (auto* slaver = Crosshair(); slaver && Registry::IsSlaver(slaver) && !Forms::IsDeadState(slaver)) {
				Captivity::OpenInventory(slaver);  // K 6469 -> 6443: a slaver has no bundle here (see DOMDoOpenInventoryBag)
			}
		});

		// --- hot keys (K 658-668): strip / rip off the captive under the crosshair; the modifier swaps them ----------
		const auto ripOff = [](RE::Actor* a_target) {
			if (!a_target) {
				return;
			}
			if (Captive(a_target)) {
				RipOff(a_target, false);
			} else if (!a_target->IsPlayerRef()) {
				NpcDress(a_target, true);
			}
		};
		const auto strip = [](RE::Actor* a_target) {
			if (Captive(a_target) && !Fleeing(a_target)) {
				OrderStrip(a_target, false);
			}
		};
		Input::Bind("stripkey", [=](bool a_modifier) { a_modifier ? ripOff(Crosshair()) : strip(Crosshair()); });
		Input::Bind("ripoffkey", [=](bool a_modifier) { a_modifier ? strip(Crosshair()) : ripOff(Crosshair()); });

		DefineLibrary();
	}

	// for the leftovers port (ActorRoutes.cpp): DOM_Actor's status setters and the has_* clothing flags
	void RefreshStatus(RE::Actor* a_actor)
	{
		if (a_actor) {
			ApplyEquipmentEffects(a_actor);
		}
	}
	bool WearsShameClothes(RE::Actor* a_actor) { return a_actor && HasShameClothes(a_actor); }
	bool WearsLingerie(RE::Actor* a_actor)
	{
		return a_actor && std::ranges::any_of(WornArmor(a_actor), [](RE::TESObjectARMO* a) { return HasKw(a, "ClothingLingerie") || ProcessItemLingerie(a); });
	}
	bool WearsHeels(RE::Actor* a_actor)
	{
		return a_actor && std::ranges::any_of(WornArmor(a_actor), [](RE::TESObjectARMO* a) { return HasKw(a, "ClothingHeels") || ProcessItemHeels(a); });
	}

	// for the final port (RestGrab.cpp, Bathing.cpp): DOM_Interactor.DressUpNPC / UnDressNPC (I 497 / 522)
	void DressNpc(RE::Actor* a_actor, bool a_naked) { NpcDress(a_actor, a_naked); }
}
