#include "ActorInternal.h"
#include "RestInternal.h"

#include "Animator.h"
#include "Devices.h"
#include "Forms.h"
#include "Items.h"
#include "Personality.h"
#include "Settings.h"
#include "Util.h"
#include "Vm.h"

// Drinks and potions: DOM_Actor A 9011 Anim_Drink, 9093-9420 OrderDrink* / DrinkAlcohol / GetAPotion / GetANarcotic /
// GetAlcoholModifier / DropAndDeleteObject, 17683-17860 GetObjectFrom / GetFromOwnerIfNeededAndEquipObject / Drink*Potion,
// the gift branch of OnItemAdded (A 4948), DOM_Interactor I 806 GetFromOwnerIfNeededAndDrink and I 3057 Interact_Drink
// (DOM_Keys.DOMDoDrink, the panel's "Drink this"). The drink itself is the engine's: equipping a potion on an actor
// consumes it (as DoM's EquipItem did).
namespace CoD::Rest::Detail
{
	using namespace CoD::ActorAlias;

	namespace
	{
		RE::TESBoundObject* Obj(RE::TESForm* a_form) { return a_form ? a_form->As<RE::TESBoundObject>() : nullptr; }
		std::int32_t        Count(RE::TESObjectREFR* a_ref, RE::TESForm* a_form) { return Gear::Count(a_ref, Obj(a_form)); }
		std::string         FormName(RE::TESForm* a_form)
		{
			const auto* named = a_form ? a_form->As<RE::TESFullName>() : nullptr;
			return named && named->GetFullName() ? named->GetFullName() : "";
		}
		float Rand() { return Util::RandG1(); }

		// the narcotics DoM knows (DOM_Core properties, searched in this order: A 9157)
		constexpr const char* kNarcotics[] = { "Skooma", "WindhelmDoubleDistilledSkooma", "FreeformAngasMillKordirsSkooma", "TGTQ02BalmoraBlue",
			"DLC1RedwaterDenSkooma", "dunSleepingTreeCampSap" };

		bool IsDeviceOrSpecial(RE::TESForm* a_form) { return Devices::IsItemDevice(a_form) || Gear::IsItemSpecialNeverStrip(a_form); }

		// A 17683 GetObjectFrom: one of the abuser's into her inventory
		bool GetObjectFrom(RE::Actor* a_slave, RE::Actor* a_abuser, RE::TESForm* a_form)
		{
			if (!a_abuser || !a_slave || Count(a_abuser, a_form) <= 0) {
				return false;
			}
			Gear::MoveItem(a_abuser, Obj(a_form), 1, a_slave);
			return Count(a_slave, a_form) > 0;
		}

		// A 17698 GetFromOwnerIfNeededAndEquipObject: for a potion, the equip is the drink
		bool TakeAndEquip(RE::Actor* a_slave, RE::Actor* a_abuser, RE::TESForm* a_form)
		{
			if (!a_form || (Count(a_slave, a_form) <= 0 && !GetObjectFrom(a_slave, a_abuser, a_form))) {
				return false;
			}
			if (Gear::Equipped(a_slave, a_form)) {
				Gear::UnequipItem(a_slave, a_form, IsDeviceOrSpecial(a_form));
			}
			// DoM equipped devices loose and everything else tight (A 17717): kept
			Gear::EquipItem(a_slave, a_form, !IsDeviceOrSpecial(a_form));
			return true;
		}

		// A 9362 DropAndDeleteObject / 9380 OwnerDropAndDeleteObject: the bottle is gone after the drink
		void DropAndDelete(RE::Actor* a_slave, RE::TESForm* a_form)
		{
			RE::Actor* holder = a_slave;
			if (Count(a_slave, a_form) <= 0) {
				// DoM bug, fixed: OwnerDropAndDeleteObject unequipped the bottle from the slave while the trainer held it,
				// and read a trainer that may be None (A 9381-9386); the holder is the one who has it
				holder = CurrentTrainer(a_slave);
				if (!holder || Count(holder, a_form) <= 0) {
					return;
				}
			}
			// A 9369-9376 / 9383-9389: unequipped (tight for a device / special piece) if worn, then one removed.
			// Deviation (R6): never both in one frame - the last copy is RemoveItem alone (it takes a worn one off itself);
			// one of several is unequipped now and removed on a later frame (Gear::TakeAway)
			if (auto* obj = Obj(a_form)) {
				Gear::TakeAway(holder, obj, 1, Gear::Away::kDelete, nullptr, true, IsDeviceOrSpecial(a_form));
			}
		}

		std::string Pose(RE::Actor* a_actor, std::string_view a_list, std::string_view a_default) { return PoseFor(a_actor, a_list, a_list, a_default, a_default); }
		std::string Cough(RE::Actor* a_actor) { return Pose(a_actor, "DOMIdleCough", "IdleUncontrollableCough"); }

		// A 9011 Anim_Drink (the paired DOMDrinkMead / DOMDrinkWine scenes when dual, else the slave alone)
		void AnimDrink(RE::Actor* a_slave, RE::Actor* a_abuser, RE::TESForm* a_drink, bool a_dual, bool a_wine, bool a_spill, bool a_cough)
		{
			if (!CanMove(a_slave)) {
				return;
			}
			if (a_dual && a_abuser && Animator::Play(a_slave, a_abuser, a_wine ? "DOMDrinkWine" : "DOMDrinkMead", false, a_spill ? 1 : -1)) {
				if (a_cough) {
					Anim(a_slave, Cough(a_slave));
				}
				return;
			}
			(void)a_drink;  // DoM equipped the bottle loose first: equipping a potion drinks it, the inventory step does that
			Anim(a_slave, a_wine ? Pose(a_slave, "DOMIdleDrinkWine", "DOMIdleDrinkWine") : Pose(a_slave, "DOMIdleDrinkMead", "DOMIdleDrinkMead"));
			if (a_cough) {
				const auto id = a_slave->GetFormID();
				Rest::After(4.0f * AnimSpeed(), [id] {
					if (auto* a = ActorOf(id)) {
						Anim(a, Cough(a));
					}
				});
			}
		}

		bool YoungAdult(RE::Actor* a_actor) { return Personality::IsYoungAdultActor(a_actor); }  // DOM_Generator.IsYoungAdult

		// A 9276 GetAlcoholModifier: body mass, sex, age (DOM_Generator.IsYoungAdult / IsElder by the race string)
		float AlcoholModifier(RE::Actor* a_slave, Mind::Mind& a_mind)
		{
			const float mass = Gear::AV(a_slave, RE::ActorValue::kMass);
			float       mod = (1.0f + mass) / 2.0f;
			if ((a_mind.actorSex % 2) == 1) {
				mod *= 1.25f;
			}
			if (YoungAdult(a_slave)) {
				mod *= 1.5f;
			} else if (Personality::IsElderActor(a_slave)) {
				mod *= 1.25f;
			}
			return mod;
		}

		// A 9301 DrinkAlcohol: how much of the bottle goes down (a_level = the drink's alcohol level)
		float DrinkAlcohol(RE::Actor* a_slave, Mind::Mind& m, RE::Actor* a_abuser, RE::TESForm* a_drink, float a_level, bool a_anim)
		{
			float amount = a_drink->As<RE::TESWeightForm>() ? a_drink->As<RE::TESWeightForm>()->weight : 0.0f;
			if (amount == 0.0f) {
				amount = 0.5f;
			}
			const bool wine = a_level >= 2.0f;
			bool       dual = !m.IsDevoted() && Settings::Bool("DualAnimToggle") && m.IsShamable();
			const float norm = YoungAdult(a_slave) ? 150.0f : 100.0f;
			const auto  name = FormName(a_drink);
			const auto  who = ActorName(a_slave);
			if (a_level > 2.0f && ((amount > 0.1f && norm > 100.0f) || Rand() * norm > m.PRISM_Toughness())) {
				amount = std::min(amount, 0.1f);
				if (a_anim) {
					AnimDrink(a_slave, a_abuser, a_drink, dual, wine, true, true);
				}
				m.SendNotificationAbuse(who + " coughs while trying to swallow the " + name + ", spilling most of it.");
			} else if (amount > 0.2f && Rand() * norm > m.PRISM_Wilfulness()) {
				amount = 0.2f;
				if (a_anim) {
					AnimDrink(a_slave, a_abuser, a_drink, dual, wine, true, false);
				}
				m.SendNotificationAbuse(who + " barely manages to swallow some of the " + name + ", spilling most of it.");
			} else if (amount > 0.5f && (Rand() * norm > m.PRISM_Wilfulness() || Rand() * norm > m.PRISM_Toughness())) {
				amount = 0.5f;
				if (a_anim) {
					AnimDrink(a_slave, a_abuser, a_drink, dual, wine, true, false);
				}
				m.SendNotificationAbuse(who + " struggles to drink the bottle of " + name);
			} else {
				if (a_anim) {
					AnimDrink(a_slave, a_abuser, a_drink, dual, wine, false, false);
				}
				m.SendNotificationAbuse(who + " drinks the full bottle of " + name);
			}
			DropAndDelete(a_slave, a_drink);
			if (a_anim) {
				const auto id = a_slave->GetFormID();
				Rest::After(6.0f * AnimSpeed(), [id] {
					if (auto* a = ActorOf(id)) {
						ResetPose(a);
					}
				});
			}
			return amount * a_level / 10.0f;  // 0.5 = two glasses of beer = 0.05 % blood alcohol
		}

		// A 9239 OrderDrinkForm / 9259 OrderDrinkFormNoAnim
		void DrinkForm(RE::Actor* a_slave, RE::Actor* a_abuser, RE::TESForm* a_drink, bool a_anim)
		{
			auto* m = MindOf(a_slave);
			if (!m || !a_drink) {
				return;
			}
			const float level = Drinks::AlcoholLevel(a_drink);
			// DoM bug, fixed: OrderDrinkFormNoAnim drank first and told "alcohol free" afterwards (A 9262-9270); the
			// level is read first, as OrderDrinkForm does
			if (level <= 0.0f) {
				m->SendNotificationAbuse(ActorName(a_slave) + " will drink an alcohol free beverage");
				return;
			}
			const float amount = DrinkAlcohol(a_slave, *m, a_abuser, a_drink, level, a_anim);
			if (amount <= 0.0f) {
				m->SendNotificationAbuse(ActorName(a_slave) + " will drink from an empty container");
				return;
			}
			m->IngestAlcohol(amount * AlcoholModifier(a_slave, *m));
			logger::info("drinks: {} {:08X} drank {} (level {:.1f}, amount {:.3f})", ActorName(a_slave), a_slave->GetFormID(), FormName(a_drink), level, amount);
		}

		RE::TESForm* FindAlcohol(RE::Actor* a_actor)  // DOM_Core.FindAlcoholInInventory (the last item first, as GetNthForm)
		{
			auto items = Gear::Items(a_actor);
			for (auto it = items.rbegin(); it != items.rend(); ++it) {
				auto* f = it->object;
				if (f && (f->Is(RE::FormType::AlchemyItem) || f->Is(RE::FormType::Ingredient)) && Drinks::AlcoholLevel(f) > 0.0f) {
					return f;
				}
			}
			return nullptr;
		}

		// A 9103 OrderDrinkAlcohol
		void DrinkAlcoholOrder(RE::Actor* a_slave, RE::Actor* a_abuser)
		{
			// A 9105: a restrained slave does not drink when nobody holds the cup - an order without an abuser or a group
			// order (audit 18.12 row 8: the group order was missed and a tied slave drank)
			if ((IsGroupOrder(a_slave) || !a_abuser) && IsRestrained(a_slave)) {
				return;
			}
			auto* drink = FindAlcohol(a_slave);
			if (!drink && a_abuser) {
				drink = FindAlcohol(a_abuser);
			}
			if (!drink) {
				logger::info("drinks: {} {:08X} - no alcoholic drink in her or the abuser's inventory", ActorName(a_slave), a_slave->GetFormID());
				return;
			}
			DrinkForm(a_slave, a_abuser, drink, true);
		}

		// A 9125 GetAPotion
		RE::TESForm* APotion(RE::Actor* a_slave, RE::Actor* a_abuser, Mind::Mind& m)
		{
			auto* love = CoreForm("DOMLovePotion");
			auto* broken = CoreForm("DOMBrokenPotion");
			auto* lust = CoreForm("DOMLustPotion");
			auto* pain = CoreForm("DOMPainPotion");
			const bool lover = m.is_love_interest();
			const bool brokenToObey = m.IsBrokenToObey();
			const auto has = [&](RE::TESForm* f) { return f && Count(a_slave, f) > 0; };
			if (has(love) && lover) {
				return love;
			}
			if (!brokenToObey && has(broken)) {
				return broken;
			}
			if (has(lust) && lover) {
				return lust;
			}
			if (has(pain)) {
				return pain;
			}
			if (has(lust)) {
				return lust;
			}
			// DoM bug, fixed: the owner branch moved a potion from the owner before the love test failed (A 9145:
			// GetObjectFrom(...) && is_love_interest), leaving an unused potion in her inventory; the test comes first
			if (lover && GetObjectFrom(a_slave, a_abuser, love)) {
				return love;
			}
			if (!brokenToObey && GetObjectFrom(a_slave, a_abuser, broken)) {
				return broken;
			}
			if (lover && GetObjectFrom(a_slave, a_abuser, lust)) {
				return lust;
			}
			if (GetObjectFrom(a_slave, a_abuser, pain)) {
				return pain;
			}
			return nullptr;
		}

		// A 9157 GetANarcotic
		RE::TESForm* ANarcotic(RE::Actor* a_slave, RE::Actor* a_abuser)
		{
			for (const char* p : kNarcotics) {
				if (auto* f = CoreForm(p); f && Count(a_slave, f) > 0) {
					return f;
				}
			}
			for (const char* p : kNarcotics) {
				if (auto* f = CoreForm(p); f && GetObjectFrom(a_slave, a_abuser, f)) {
					return f;
				}
			}
			return nullptr;
		}

		struct PotionKind
		{
			const char* type;
			const char* property;  // DOM_Core property of the potion
			const char* dualKey;   // Animations.json key of the paired scene
			const char* pose;      // the pose list of the drink alone
			int         second;    // the facet compared with wilfulness for the cough: 0 submissivity, 1 sensuality, 2 toughness, 3 boldness
		};
		constexpr PotionKind kPotions[] = { { "love", "DOMLovePotion", "DOMDrinkLovePotion", "DOMIdleDrinkLovePotion", 0 },
			{ "lust", "DOMLustPotion", "DOMDrinkLustPotion", "DOMIdleDrinkLustPotion", 1 }, { "lash", "DOMPainPotion", "DOMDrinkLashPotion", "DOMIdleDrinkLashPotion", 2 },
			{ "mind", "DOMBrokenPotion", "DOMDrinkMindPotion", "DOMIdleDrinkMindPotion", 3 } };

		std::string PotionText(RE::Actor* a_slave, Mind::Mind& m, std::string_view a_type)
		{
			const auto who = ActorName(a_slave);
			if (a_type == "love") {
				return who + " falls under " + m.GetOwnerPossessive() + " charm";
			}
			if (a_type == "lust") {
				return who + "'s skin becomes red as blood flow increases in " + m.actorPossessive + " intimate parts";
			}
			if (a_type == "lash") {
				return who + "'s face becomes white as fear of pain overflows " + m.actorPossessive + " brain";
			}
			return who + " " + m.actorBeVerb + " now under " + m.GetOwnerPossessive() + " control";
		}

		// A 17729-17827 DrinkLovePotion / DrinkLustPotion / DrinkLashPotion / DrinkMindPotion
		void DrinkPotion(RE::Actor* a_slave, RE::Actor* a_abuser, const PotionKind& a_kind)
		{
			auto* m = MindOf(a_slave);
			if (!m || !TakeAndEquip(a_slave, a_abuser, CoreForm(a_kind.property))) {
				return;
			}
			const bool devoted = m->IsDevoted();
			const bool dual = !devoted && Settings::Bool("DualAnimToggle") && a_abuser;
			float      wait = 0.0f;
			if (!(dual && Animator::Play(a_slave, a_abuser, a_kind.dualKey, false, 1)) && CanMove(a_slave)) {
				Anim(a_slave, Pose(a_slave, a_kind.pose, a_kind.pose));
				wait = 10.0f * AnimSpeed();
			}
			const auto text = PotionText(a_slave, *m, a_kind.type);
			const float second = a_kind.second == 0 ? m->PRISM_Submissivity() : a_kind.second == 1 ? m->PRISM_Sensuality() : a_kind.second == 2 ? m->PRISM_Toughness() : m->PRISM_Boldness();
			const bool  cough = Rand() * 100.0f > m->PRISM_Wilfulness() || Rand() * 100.0f > second;
			const auto  id = a_slave->GetFormID();
			Rest::After(wait, [id, text, cough] {
				auto* a = ActorOf(id);
				auto* mm = MindOf(a);
				if (!mm) {
					return;
				}
				mm->SendNotificationAbuse(text);
				if (cough && CanMove(a)) {
					Anim(a, Cough(a));
				}
			});
			logger::info("drinks: {} {:08X} drank the {} potion", ActorName(a_slave), a_slave->GetFormID(), a_kind.type);
		}

		// A 17829 DrinkNarcoticPotion
		void DrinkNarcotic(RE::Actor* a_slave, RE::Actor* a_abuser, RE::TESForm* a_drug)
		{
			auto* m = MindOf(a_slave);
			if (!m || !TakeAndEquip(a_slave, a_abuser, a_drug)) {
				return;
			}
			// A 17834: Khajiits take Skooma willingly (DOM_Actor.actorRace 40 = Khajiit; the generator's race index 7)
			const bool devoted = m->IsDevoted() || Personality::RaceIndexOf(a_slave) == 7;
			const bool dual = !devoted && Settings::Bool("DualAnimToggle") && a_abuser;
			float      wait = 0.0f;
			if (!(dual && Animator::Play(a_slave, a_abuser, "DOMDrinkNarcotic", false, 1)) && CanMove(a_slave)) {
				Anim(a_slave, Pose(a_slave, "DOMIdleDrinkNarcotic", "DOMIdleDrinkNarcotic"));
				wait = 10.0f * AnimSpeed();
			}
			const bool cough = Rand() * 100.0f > m->PRISM_Wilfulness() || Rand() * 100.0f > m->PRISM_Toughness();
			const auto id = a_slave->GetFormID();
			const auto drugId = a_drug->GetFormID();
			Rest::After(wait, [id, cough, drugId] {
				auto* a = ActorOf(id);
				auto* mm = MindOf(a);
				auto* drug = RE::TESForm::LookupByID(drugId);
				if (!mm || !drug) {
					return;
				}
				if (cough && CanMove(a)) {
					Anim(a, Cough(a));
				}
				if (Drinks::IsNarcotic(drug)) {
					mm->IngestNarcotic(drug);
				} else {
					mm->SendNotificationAbuse(ActorName(a) + " strangely doesn't feel anything from ingesting " + FormName(drug));
				}
			});
		}

		// A 9093 OrderDrink: the gift menu (abGivingGift, the alcohol list, stolen items shown, no favor points)
		std::unordered_set<RE::FormID> g_giftOpen;

		bool DoDrinkThis(RE::Actor* a_slave, RE::Actor* a_abuser, RE::TESForm* a_drink)  // A 9197
		{
			auto* m = MindOf(a_slave);
			if (!m) {
				return false;
			}
			if ((IsGroupOrder(a_slave) || !a_abuser) && IsRestrained(a_slave)) {  // A 9199, as A 9105
				return false;
			}
			if (!a_drink) {
				a_drink = APotion(a_slave, a_abuser, *m);
				if (!a_drink) {
					logger::info("drinks: {} {:08X} - no potion found", ActorName(a_slave), a_slave->GetFormID());
					return false;
				}
			}
			if (Count(a_slave, a_drink) <= 0 && !GetObjectFrom(a_slave, a_abuser, a_drink)) {
				return false;
			}
			for (const auto& kind : kPotions) {
				if (a_drink == CoreForm(kind.property)) {
					DrinkPotion(a_slave, a_abuser, kind);
					return true;
				}
			}
			if (Drinks::IsNarcotic(a_drink)) {
				DrinkNarcotic(a_slave, a_abuser, a_drink);
			} else if (a_drink->Is(RE::FormType::AlchemyItem) && Drinks::AlcoholLevel(a_drink) <= 0.0f) {
				if (TakeAndEquip(a_slave, a_abuser, a_drink)) {
					m->SendNotificationOrder(ActorName(a_slave) + " quaffs a potion of " + FormName(a_drink));
				}
			} else {
				DrinkForm(a_slave, a_abuser, a_drink, true);  // it might be alcohol: just try (A 9233)
			}
			return true;
		}

		// I 3057 Interact_Drink, the branch of an NPC that is not a captive (its facets are faction ranks)
		void DrinkStranger(RE::Actor* a_target, RE::Actor* a_abuser, std::string_view a_type)
		{
			const auto  name = std::string(a_target->GetDisplayFullName());
			const bool  male = a_target->GetActorBase() && a_target->GetActorBase()->GetSex() == RE::SEX::kMale;
			const float norm = YoungAdult(a_target) ? 150.0f : 100.0f;
			RE::TESForm* drink = nullptr;
			std::string  anim, text;
			bool         cough = false, drunk = false;
			const auto   facet = [&](const char* f) { return static_cast<float>(FacetRank(a_target, f)); };
			if (a_type == "alcohol") {
				drink = FindAlcohol(a_target);
				if (!drink && a_abuser) {
					drink = FindAlcohol(a_abuser);
				}
				if (!drink) {
					CoD::Notify("No alcoholic drink found in the actor's or the player's inventory");
					return;
				}
				const float amount = drink->As<RE::TESWeightForm>() ? drink->As<RE::TESWeightForm>()->weight : 0.0f;
				const float level = Drinks::AlcoholLevel(drink);
				anim = level >= 2.0f ? Pose(a_target, "DOMIdleDrinkWine", "DOMIdleDrinkWine") : Pose(a_target, "DOMIdleDrinkMead", "DOMIdleDrinkMead");
				const auto bottle = FormName(drink);
				if (level > 2.0f && ((amount > 0.1f && norm > 100.0f) || Rand() * norm > facet("DOMFacetToughness"))) {
					cough = true;
					text = name + " coughs while trying to swallow the " + bottle + ", spilling most of it.";
				} else if (amount > 0.2f && Rand() * norm > facet("DOMFacetWilfulness")) {
					cough = true;
					text = name + " barely manages to swallow some of the " + bottle + ", spilling most of it.";
				} else if (amount > 0.5f && (Rand() * norm > facet("DOMFacetWilfulness") || Rand() * norm > facet("DOMFacetToughness"))) {
					cough = true;
					text = name + " struggles to drink the bottle of " + bottle;
				} else {
					text = name + " drinks the full bottle of " + bottle;
				}
				int level_ = std::max(0, Registry::Rank(a_target, "DOMDrunkLevel")) + static_cast<int>(level);
				if (level_ > 0) {
					Registry::SetRank(a_target, "DOMDrunkLevel", level_);
					drunk = level_ >= 3;
				} else {
					Registry::Remove(a_target, "DOMDrunkLevel");
				}
			} else {
				const PotionKind* kind = nullptr;
				for (const auto& k : kPotions) {
					if (a_type == k.type) {
						kind = &k;
					}
				}
				if (kind) {
					drink = CoreForm(kind->property);
					anim = Pose(a_target, kind->pose, kind->pose);
					const char* second = kind->second == 0 ? "DOMFacetSubmissivity" : kind->second == 1 ? "DOMFacetSensuality" : kind->second == 2 ? "DOMFacetToughness" : "DOMFacetBoldness";
					cough = Rand() * 100.0f > facet("DOMFacetWilfulness") || Rand() * 100.0f > facet(second);
					const std::string pos = male ? "his" : "her";
					text = a_type == "love" ? name + " falls under your charm" :
					       a_type == "lust" ? name + "'s skin becomes red as blood flow increases in " + pos + " intimate parts" :
					       a_type == "lash" ? name + "'s face becomes white as fear of pain overflows " + pos + " brain" :
					                          name + " is now under your control";
				} else if (a_type == "narcotic") {
					drink = CoreForm("Skooma");
					anim = Pose(a_target, "DOMIdleDrinkNarcotic", "DOMIdleDrinkNarcotic");
					text = name + " is now under the influence of " + FormName(drink);
					cough = Rand() * 100.0f > facet("DOMFacetWilfulness") || Rand() * 100.0f > facet("DOMFacetBoldness");
					Registry::SetRank(a_target, "DOMNbDrug", std::max(0, Registry::Rank(a_target, "DOMNbDrug")) + 1);
				}
			}
			if (!drink) {
				return;
			}
			// I 806 GetFromOwnerIfNeededAndDrink
			if (Count(a_target, drink) <= 0 && !GetObjectFrom(a_target, a_abuser, drink)) {
				return;
			}
			Gear::EquipLoose(a_target, drink);
			Anim(a_target, anim);
			CoD::Notify(text);
			const auto id = a_target->GetFormID();
			const float wait = 10.0f * AnimSpeed();
			Rest::After(wait, [id, cough, drunk, wait] {
				auto* a = ActorOf(id);
				if (!a) {
					return;
				}
				if (cough) {
					Anim(a, Cough(a));
				}
				Rest::After(wait, [id, drunk] {
					if (auto* b = ActorOf(id)) {
						Anim(b, "IdleForceDefaultState");
						if (drunk && !Registry::In(b, "DOMActionTied")) {
							Drinks::DrunkIdle(b, true);
						}
					}
				});
			});
			logger::info("drinks: {} {:08X} (not a captive) drank the {} ({})", name, id, FormName(drink), a_type);
		}
	}

	// A 3078 OnOrderDrinkThis: the order "DrinkThis" (A 2426) - alcohol, a narcotic or a potion by the order's type
	void OnOrderDrinkThis(RE::Actor* a_slave, RE::Actor* a_abuser, const std::string& a_type)
	{
		if (!a_slave) {
			return;
		}
		if (a_type == "alcohol") {
			DrinkAlcoholOrder(a_slave, a_abuser);  // A 3083
		} else if (a_type == "narcotic") {
			// A 3086-3089: OrderDrinkThis(sender, the_drug) - its restrained and inventory checks included (the port
			// called DrinkNarcotic directly and skipped them)
			if (auto* drug = ANarcotic(a_slave, a_abuser)) {
				DoDrinkThis(a_slave, a_abuser, drug);
			}
		} else {
			DoDrinkThis(a_slave, a_abuser, nullptr);  // A 3093
		}
	}

	void DefineDrinks()
	{
		const auto A = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Actor", a_fn, std::move(a_handler)); };
		const auto self = [](C& c) -> RE::Actor* {
			auto* a = c.SelfActor();
			return IsCaptive(a) ? a : nullptr;
		};
		A("OrderDrink", [self](C& c) { if (auto* a = self(c)) { Drinks::OfferAlcohol(a); } });
		A("OrderDrinkAlcohol", [self](C& c) { if (auto* a = self(c)) { DrinkAlcoholOrder(a, c.Arg<RE::Actor*>(0)); } });
		A("OrderDrinkThis", [self](C& c) { if (auto* a = self(c)) { DoDrinkThis(a, c.Arg<RE::Actor*>(0), c.Arg<RE::TESForm*>(1)); } });
		A("OrderDrinkForm", [self](C& c) { if (auto* a = self(c)) { DrinkForm(a, c.Arg<RE::Actor*>(0), c.Arg<RE::TESForm*>(1), true); } });
		A("OrderDrinkFormNoAnim", [self](C& c) { if (auto* a = self(c)) { DrinkForm(a, nullptr, c.Arg<RE::TESForm*>(0), false); } });
		A("DrinkAlcohol", [self](C& c) {
			auto* a = self(c);
			auto* m = MindOf(a);
			auto* drink = c.Arg<RE::TESForm*>(1);
			c.Return(m && drink ? DrinkAlcohol(a, *m, c.Arg<RE::Actor*>(0), drink, c.Arg<float>(2), c.Arg<bool>(3)) : 0.0f);
		});
		A("GetAlcoholModifier", [self](C& c) {
			auto* a = self(c);
			auto* m = MindOf(a);
			c.Return(m ? AlcoholModifier(a, *m) : 1.0f);
		});
		A("GetAPotion", [self](C& c) {
			auto* a = self(c);
			auto* m = MindOf(a);
			c.Return(m ? APotion(a, c.Arg<RE::Actor*>(0), *m) : static_cast<RE::TESForm*>(nullptr));
		});
		A("GetANarcotic", [self](C& c) { auto* a = self(c); c.Return(a ? ANarcotic(a, c.Arg<RE::Actor*>(0)) : static_cast<RE::TESForm*>(nullptr)); });
		A("GetObjectFrom", [self](C& c) { auto* a = self(c); c.Return(a && GetObjectFrom(a, c.Arg<RE::Actor*>(0), c.Arg<RE::TESForm*>(1))); });
		A("GetFromOwnerIfNeededAndEquipObject", [self](C& c) { auto* a = self(c); c.Return(a && TakeAndEquip(a, c.Arg<RE::Actor*>(0), c.Arg<RE::TESForm*>(1))); });
		A("DropAndDeleteObject", [self](C& c) { if (auto* a = self(c)) { DropAndDelete(a, c.Arg<RE::TESForm*>(0)); } });
		A("OwnerDropAndDeleteObject", [self](C& c) { if (auto* a = self(c)) { DropAndDelete(a, c.Arg<RE::TESForm*>(0)); } });
		A("DrinkLovePotion", [self](C& c) { if (auto* a = self(c)) { DrinkPotion(a, c.Arg<RE::Actor*>(0), kPotions[0]); } });
		A("DrinkLustPotion", [self](C& c) { if (auto* a = self(c)) { DrinkPotion(a, c.Arg<RE::Actor*>(0), kPotions[1]); } });
		A("DrinkLashPotion", [self](C& c) { if (auto* a = self(c)) { DrinkPotion(a, c.Arg<RE::Actor*>(0), kPotions[2]); } });
		A("DrinkMindPotion", [self](C& c) { if (auto* a = self(c)) { DrinkPotion(a, c.Arg<RE::Actor*>(0), kPotions[3]); } });
		A("DrinkNarcoticPotion", [self](C& c) { if (auto* a = self(c)) { DrinkNarcotic(a, c.Arg<RE::Actor*>(0), c.Arg<RE::TESForm*>(1)); } });
		A("Anim_Drink", [self](C& c) {
			if (auto* a = self(c)) {
				AnimDrink(a, c.Arg<RE::Actor*>(0), c.Arg<RE::TESForm*>(1), c.Arg<bool>(2), c.Arg<bool>(3), c.Arg<bool>(4), c.Arg<bool>(5));
			}
		});
		// A 8389-8416 the drunk walk (DOM_Core.IdleDrunkStart / IdleDrunkStop)
		A("Anim_DrunkStart", [self](C& c) { if (auto* a = self(c)) { Drinks::DrunkIdle(a, true); } });
		A("Anim_DrunkStop", [self](C& c) { if (auto* a = self(c)) { Drinks::DrunkIdle(a, false); } });
		A("Anim_DrunkReset", [self](C& c) {
			if (auto* a = self(c)) {
				Drinks::DrunkIdle(a, MindOf(a) && MindOf(a)->GetDrunkLevel() >= 3);
			}
		});
		// A 3078 the order "DrinkThis": alcohol, a narcotic or a potion by the order's type
		A("OnOrderDrinkThis", [self](C& c) {
			if (auto* a = self(c)) {
				OnOrderDrinkThis(a, c.Arg<RE::Actor*>(0), c.Arg<std::string>(2));
				EndGroupOrder(a);  // A 3095
			}
		});

		// DOM_Interactor
		Shim::On("DOM_Interactor", "Interact_Drink", [](C& c) { Drinks::Interact(ScriptActor(c, 0) ? ScriptActor(c, 0) : c.Arg<RE::Actor*>(0), c.Arg<RE::Actor*>(2), c.Arg<std::string>(4)); });
		Shim::On("DOM_Interactor", "GetFromOwnerIfNeededAndDrink", [](C& c) {
			auto* t = c.Arg<RE::Actor*>(0);
			auto* from = c.Arg<RE::Actor*>(1);
			auto* f = c.Arg<RE::TESForm*>(2);
			const bool ok = t && f && (Count(t, f) > 0 || GetObjectFrom(t, from, f));
			if (ok) {
				Gear::EquipLoose(t, f);
			}
			c.Return(ok);
		});
	}
}

namespace CoD::Drinks
{
	using namespace CoD::ActorAlias;

	float AlcoholLevel(RE::TESForm* a_form)  // DOM_Core.GetFormAlcoholLevel
	{
		const float level = Util::FormAlcoholLevel(a_form);
		if (level > 0.0f) {
			return level;
		}
		auto* list = Forms::PropAs<RE::BGSListForm>("DOM_Core", "AlcoholicDrinksExtendedList");
		return list && a_form && list->HasForm(a_form) ? 1.0f : 0.0f;
	}

	bool IsNarcotic(RE::TESForm* a_form)  // DOM_Core.IsANarcotic
	{
		if (!a_form) {
			return false;
		}
		for (const char* p : Rest::Detail::kNarcotics) {
			if (Rest::Detail::CoreForm(p) == a_form) {
				return true;
			}
		}
		return Rest::Detail::FormName(a_form).find("Skooma") != std::string::npos;
	}

	void Interact(RE::Actor* a_target, RE::Actor* a_abuser, std::string_view a_type)
	{
		if (!a_target) {
			return;
		}
		if (IsCaptive(a_target)) {
			CatchRunaway(a_target);  // I 3069 CheckRunningAway: she is caught first (the port returned here and the drink did nothing, 16.12)
			if (a_type == "alcohol") {
				OfferAlcohol(a_target);
			} else if (a_type == "narcotic") {
				if (auto* drug = Rest::Detail::ANarcotic(a_target, Rest::Detail::Player())) {
					Rest::Detail::DrinkNarcotic(a_target, a_abuser, drug);
				}
			} else if (a_type.empty()) {
				Rest::Detail::DoDrinkThis(a_target, a_abuser, nullptr);
			} else {
				for (const auto& kind : Rest::Detail::kPotions) {
					if (a_type == kind.type) {
						Rest::Detail::DrinkPotion(a_target, a_abuser, kind);
					}
				}
			}
			return;
		}
		Rest::Detail::DrinkStranger(a_target, a_abuser, a_type.empty() ? "alcohol" : a_type);
	}

	bool DrinkThis(RE::Actor* a_slave, RE::Actor* a_abuser, RE::TESForm* a_drink) { return IsCaptive(a_slave) && Rest::Detail::DoDrinkThis(a_slave, a_abuser, a_drink); }

	void DrunkIdle(RE::Actor* a_actor, bool a_start)
	{
		if (!a_actor || (a_start && IsCaptive(a_actor) && !CanMove(a_actor))) {
			return;
		}
		if (!a_start && CanMove(a_actor)) {
			Calm(a_actor);  // A 8414 CalmActorFast
		}
		const char* name = a_start ? "IdleDrunkStart" : "IdleDrunkStop";
		if (auto* idle = Forms::PropAs<RE::TESIdleForm>("DOM_Core", name); idle && Animations::Allowed(a_actor, name)) {
			Pap(a_actor, "PlayIdle", idle);
		}
	}

	void OfferAlcohol(RE::Actor* a_slave)
	{
		auto* list = Forms::PropAs<RE::BGSListForm>("DOM_Core", "AlcoholicDrinksExtendedList");
		if (!a_slave || !list) {
			return;
		}
		Rest::Detail::g_giftOpen.insert(a_slave->GetFormID());
		// Actor.ShowGiftMenu(abGivingGift, apFilterList, abShowStolenItems, abUseFavorPoints); OnItemAdded drinks it
		Vm::CallNative(a_slave, "ShowGiftMenu", Vm::Callback{}, true, list, true, false);
		const auto id = a_slave->GetFormID();
		Rest::After(30.0f, [id] { Rest::Detail::g_giftOpen.erase(id); });  // A 9100: alcohol_gift is reset after the menu
	}

	bool OnGift(RE::Actor* a_slave, RE::TESForm* a_form)
	{
		if (!a_slave || !a_form || !Rest::Detail::g_giftOpen.erase(a_slave->GetFormID())) {
			return false;
		}
		Rest::Detail::DrinkForm(a_slave, Rest::Detail::Player(), a_form, true);  // A 4948
		return true;
	}
}
