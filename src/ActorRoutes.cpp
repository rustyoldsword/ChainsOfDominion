#include "ActorInternal.h"
#include "RestInternal.h"

#include "Animator.h"
#include "Bathing.h"
#include "Captivity.h"
#include "Clothes.h"
#include "CoreFamily.h"
#include "Devices.h"
#include "Diary.h"
#include "Forms.h"
#include "Interactions.h"
#include "Items.h"
#include "Settings.h"
#include "Sex.h"
#include "Util.h"
#include "Vm.h"

// DOM_Actor's remaining natives (A <line>): the entry points whose work Clothes / Devices / Captivity / Animator /
// Interactions / Bathing / the behaviour states already do natively under their own names (routed here), the orders
// of the bus the earlier blocks did not serve (A 2560-3710), the magic effects' Alter_* calls (A 17599-17680, from the
// DOMMagic*Effect fragments), trainees, the masturbation order, hugs and abduction animations, and the getters.
//
// Shim::Quiet marks the natives whose only callers were DoM's own core scripts - now native - so nothing can reach
// them any more (each group says where its work is done). The grab, the bathers, the hose, the sex / orgy training and
// hsh_home_cell are the final port's (RestGrab.cpp, Bathing.cpp, ActorTraining.cpp, RestPersona.cpp).
namespace CoD::Rest::Detail
{
	using namespace CoD::ActorAlias;

	namespace
	{
		RE::Actor* SelfCaptive(C& c)
		{
			auto* a = c.SelfActor();
			return IsCaptive(a) ? a : nullptr;
		}
		// a captive or a recruited slaver: the trainer's functions, the hug and the magic effects run on DOM01's slaver
		// slots as on a slave slot (DOM_Actor has no is_slave gate there)
		RE::Actor* SelfDom(C& c)
		{
			auto* a = c.SelfActor();
			return IsDomActor(a) ? a : nullptr;
		}

		RE::Actor* Sender(C& c) { return c.Arg<RE::Actor*>(0) ? c.Arg<RE::Actor*>(0) : Player(); }

		// A 2645-2905: the furniture orders (DOM_Anim.Get<Kind>Pose, Enter<Restrained|Chained>, then gag / blindfold)
		struct Furniture
		{
			const char* order;
			const char* list;
			bool        chained;
		};
		constexpr Furniture kFurniture[] = { { "Chain", "DOMTiedUpChained", true }, { "Cage", "DOMTiedUpCaged", false }, { "Post", "DOMTiedUpPost", false },
			{ "Cross", "DOMTiedUpCross", false }, { "Pillory", "DOMTiedUpPillory", false }, { "Wheel", "DOMTiedUpWheel", false } };

		void FurnitureOrder(RE::Actor* a_actor, RE::Actor* a_sender, const Furniture& a_kind, bool a_gag, bool a_blindfold)
		{
			Captivity::Restrain(a_actor, a_kind.list, 0, a_kind.chained);
			if (a_gag) {
				Devices::PutGag(a_actor, nullptr, a_sender);
			}
			if (a_blindfold) {
				Devices::PutBlindfold(a_actor, nullptr, a_sender);
			}
		}

		// A 2967-3020 AddCuffs*: the type on (EnterCuffed), unless that type is already worn
		bool CuffsOn(RE::Actor* a_actor, Devices::Cuffs a_type)
		{
			if (Devices::CuffsOf(a_actor) == a_type) {
				return true;
			}
			return Devices::ToggleCuffs(a_actor, a_type);
		}

		// A 7745 / 7767 / 7789 Anim_Abduction*: the paired capture scene, the abductor and the victim swapped
		void Abduction(RE::Actor* a_abductor, RE::Actor* a_victim, int a_kind)  // 0 back, 1 front, 2 floor
		{
			if (!a_abductor || !a_victim) {
				return;
			}
			const auto* vs = a_victim->AsActorState();
			const bool  asleep = vs && vs->GetSitSleepState() == RE::SIT_SLEEP_STATE::kIsSleeping;
			const char* key = a_kind == 2 ? "DOMCaptureFloor" : asleep ? "DOMCaptureSleeping" : a_kind == 0 ? "DOMCaptureStandingBack" : "DOMCaptureStandingFront";
			// PlayJSONAnimations(1) is "from scene 1 to the last" (istart = 1), not "one scene" - the port played scene 0
			// only (fixed 01.12)
			std::vector<int> scenes;
			for (int i = 1; i < Animator::SceneCount(key); ++i) {
				scenes.push_back(i);
			}
			if (Settings::Bool("DualAnimToggle") && Animator::PlayScenes(a_victim, a_abductor, key, true, scenes)) {
				return;
			}
			const char* name = a_kind == 0 ? "pa_DOMSleeper" : "pa_DOMOverwhelm";
			if (auto* idle = Forms::PropAs<RE::TESIdleForm>("DOM_Keys", name); idle && Animations::Allowed(a_victim, name) && Animations::Allowed(a_abductor, name)) {
				const auto victim = a_victim->GetHandle();
				const auto abductor = a_abductor->GetHandle();
				Util::AfterSheathe(a_abductor, name, [victim, abductor, idle] {  // the captor's weapon away first (18.12)
					auto v = victim.get();
					auto a = abductor.get();
					if (v && a) {
						Pap(v.get(), "PlayIdleWithTarget", idle, static_cast<RE::TESObjectREFR*>(a.get()));
					}
				});
			}
		}

		void Hug(RE::Actor* a_actor, RE::Actor* a_hugger)  // A 9001 Anim_GetHug
		{
			if (!a_actor || !a_hugger || !CanMove(a_actor)) {
				return;
			}
			Calm(a_actor);
			Calm(a_hugger);
			if (auto* idle = Forms::PropAs<RE::TESIdleForm>("DOM_Core", "pa_HugA"); idle && Animations::Allowed(a_actor, "pa_HugA") && Animations::Allowed(a_hugger, "pa_HugA")) {
				const auto actor = a_actor->GetHandle();
				const auto hugger = a_hugger->GetHandle();
				Util::AfterSheathe(a_hugger, "pa_HugA", [actor, hugger, idle] {  // the hugger's weapon away first (18.12)
					auto a = actor.get();
					auto h = hugger.get();
					if (a && h) {
						Pap(a.get(), "PlayIdleWithTarget", idle, static_cast<RE::TESObjectREFR*>(h.get()));
					}
				});
			}
		}

		// A 8352 Anim_Strip / 8370 Anim_DressUp (DOM_Animator.GetStripPose / GetDressBottomPose / GetDressTopPose)
		void AnimStrip(RE::Actor* a_actor)
		{
			if (CanMove(a_actor) && !Registry::In(a_actor, "DOMHasRestrains")) {
				Anim(a_actor, PoseFor(a_actor, "DOMIdleMaleStrip", "DOMIdleFemaleStrip", "DOMArrok_Undress_G0", "DOMArrok_Undress_G1"));
			}
		}
		void AnimDressUp(RE::Actor* a_actor, bool a_bottom)
		{
			if (!CanMove(a_actor) || Registry::In(a_actor, "DOMHasRestrains")) {
				return;
			}
			if (a_bottom) {
				Anim(a_actor, PoseFor(a_actor, "DOMIdleDressBottom", "DOMIdleDressBottom", "DOMZapRedress01", "DOMZapRedress01"));
			}
			const auto id = a_actor->GetFormID();
			Rest::After(a_bottom ? 2.0f * AnimSpeed() : 0.0f, [id] {
				if (auto* a = ActorOf(id)) {
					Anim(a, PoseFor(a, "DOMIdleDressTop", "DOMIdleDressTop", "DOMZapRedress02", "DOMZapRedress02"));
				}
			});
		}

		// A 14329 MasturbateHarder: she obeys (or not), and the masturbation goes on harder
		void MasturbateHarder(RE::Actor* a_actor, RE::Actor* a_abuser)
		{
			auto* m = MindOf(a_actor);
			if (!m) {
				return;
			}
			bool broken = m->IsBrainwashed();
			if (!broken && m->WillObey(20, 1, 0, 1.0f, false)) {
				broken = true;
				auto* loc = a_actor->GetCurrentLocation();  // DOM_Actor.is_in_city (the mind's aa_is_in_city: city or town)
				if (Gear::HasKw(loc, "LocTypeCity") || Gear::HasKw(loc, "LocTypeTown")) {
					m->MakeAshamedFor(1.0f);
					if (!m->WillObey(20, -15, 2, 1.0f, false)) {
						m->SendNotificationOrder(ActorName(a_actor) + " refuses to do that in a public place");
						broken = false;
					}
				}
			}
			if (!broken) {
				Answer(a_actor, "No", a_abuser);
				m->MakeAngryFor(20.0f);
				m->SetNextPunishmentReasonForceMessage(20, "does not want to masturbate for " + m->GetOwnerPronoun());
				EnterWait(a_actor);
				return;
			}
			if (StateOf(a_actor) != State::Masturbate) {
				PanelMasturbate(a_actor, 1);  // DoM: behaviour = "masturbate" (the pose band of the order: kneeling)
			}
			Answer(a_actor, "Yes", a_abuser);
			const float mod = Mind::SkillModifier(a_abuser, 14);  // DOM01.GetDepraverModifier
			m->CheckAndRegisterKink(71, 2.0f);                   // "being forced to masturbate"
			m->IncreaseArousal(5.0f, m->MOD_Vaginal());
			m->TrainVaginal(Mind::Mind::core_num("train_speed_sex") * 0.05f * mod);
			m->MakeAshamedFor(Mind::Mind::core_num("train_speed_tell") * 0.025f * mod);
			m->SendNotificationOrder(ActorName(a_actor) + "'s hand starts moving softly");
			if (m->IsArousedAfterSex(m->PRISM_Sensuality() / 100.0f)) {
				Answer(a_actor, "Aroused", a_abuser);
				if (m->IsOrgasmingAfterArousal(m->MOD_SocialBoldness() * 0.25f)) {
					Answer(a_actor, "Orgasm", a_abuser);
					Event(a_actor, "SS", "Orgasm", { "masturbate" });
					Diary::NotifyOrgasm(a_actor, "masturbate harder", m->should_be_noorgasm(), m->was_allowed_toorgasm, false);
				}
			}
			if (a_abuser) {
				Mind::TrainSkill(a_abuser, 14, 0.5f);  // TrainSkillDepraver
			}
		}

		// DOM_Generator.GetTrainingStatusColorByIndex by the training status (A 15516 GetMarksGlowColor)
		std::int32_t GlowColor(RE::Actor* a_actor)
		{
			const auto  status = Mind::TrainingStatusName(a_actor);
			const auto& names = DescList("trainingstatus");
			const auto& colors = DescIntList("trainingcolor");
			for (std::size_t i = 0; i < names.size() && i < colors.size(); ++i) {
				if (!status.empty() && Lower(names[i]) == Lower(status)) {
					return colors[i];
				}
			}
			return colors.empty() ? 0xFFFFFF : colors.front();
		}

		std::unordered_map<RE::FormID, RE::FormID> g_partner;  // A 11054 SetActorPartner (runtime, as DoM's script variable)
	}

	bool OrderFor(RE::Actor* a_actor, RE::Actor* a_sender, const std::string& o, const std::string& a_type);

	// DoM's partner is a variable of the alias script, read back from the save it was set in; this map is not saved and
	// held the partners of the game before the load (its FormIDs may be other actors here). The paired scenes it served
	// end with every load (Animator::OnGame), so the new game starts with none (audit 17).
	void OnGameRoutes() { g_partner.clear(); }
}

namespace CoD::Rest
{
	void Hug(RE::Actor* a_slave, RE::Actor* a_hugger) { Detail::Hug(ActorAlias::IsDomActor(a_slave) ? a_slave : nullptr, a_hugger); }
}

namespace CoD::ActorAlias
{
	bool RestOrder(RE::Actor* a_actor, RE::Actor* a_sender, const std::string& a_order, const std::string& a_type, bool)
	{
		return Rest::Detail::OrderFor(a_actor, a_sender, a_order, a_type);
	}

	bool IsGroupOrder(RE::Actor* a_actor)
	{
		auto  object = Rest::Detail::ActorScript(a_actor);
		auto* flag = object ? object->GetProperty("is_group_order") : nullptr;
		return flag && flag->IsBool() && flag->GetBool();
	}

	void EndGroupOrder(RE::Actor* a_actor)
	{
		auto  object = Rest::Detail::ActorScript(a_actor);
		auto* flag = object ? object->GetProperty("is_group_order") : nullptr;
		if (flag && flag->IsBool() && flag->GetBool()) {
			flag->SetBool(false);
		}
	}
}

namespace CoD::Rest::Detail
{
	// the order bus (A 2314 DoOrder): the orders of this port, by name
	bool OrderFor(RE::Actor* a_actor, RE::Actor* a_sender, const std::string& o, const std::string& a_type)
	{
		auto* sender = a_sender ? a_sender : Player();
		for (const auto& f : kFurniture) {
			const std::string_view base(f.order);
			if (o.starts_with(base) && (o.size() == base.size() || o.substr(base.size()) == "AndGag" || o.substr(base.size()) == "AndBlindfold" ||
										   o.substr(base.size()) == "GagAndBlindfold")) {
				const auto rest = o.substr(base.size());
				FurnitureOrder(a_actor, sender, f, rest == "AndGag" || rest == "GagAndBlindfold", rest == "AndBlindfold" || rest == "GagAndBlindfold");
				return true;
			}
		}
		using Cu = Devices::Cuffs;
		static const std::pair<const char*, Cu> cuffs[] = { { "AddCuffsBack", Cu::Back }, { "AddCuffsFront", Cu::Front }, { "AddCuffsCrossed", Cu::Crossed },
			{ "AddCuffsBoxTied", Cu::BoxTied }, { "AddYoke", Cu::Yoke }, { "AddArmbinder", Cu::Armbinder }, { "AddCuffs", Cu::Back } };
		for (const auto& [name, type] : cuffs) {
			if (o == name) {
				CuffsOn(a_actor, type);  // A 2967: EnterFollowPlayer then EnterCuffed (the follow is the cuffed walk of Devices)
				return true;
			}
		}
		if (o == "AddPlugAnal" || o == "AddPlugVaginal") {
			Devices::PutPlug(a_actor, o == "AddPlugVaginal", sender);
		} else if (o == "RemovePlug") {
			if (Devices::WornPlugAnal(a_actor)) {
				Devices::TakePlug(a_actor, false, sender);
			}
			if (Devices::WornPlugVaginal(a_actor)) {
				Devices::TakePlug(a_actor, true, sender);
			}
		} else if (o == "AnimateAbductionBack" || o == "AnimateAbductionFront" || o == "AnimateAbductionFloor") {
			// A 2578: the order's sender is the victim; the slave (a slaver alias in DoM) is the abductor
			Abduction(a_actor, a_sender, o == "AnimateAbductionBack" ? 0 : o == "AnimateAbductionFront" ? 1 : 2);
		} else if (o == "AnimateUndress") {
			Animator::Play(a_actor, sender, "DOMUndress", false);
		} else if (o == "AnimateStrip") {
			AnimStrip(a_actor);
		} else if (o == "AnimateDressUp") {
			AnimDressUp(a_actor, true);
		} else if (o == "ApplyEquipmentEffects") {
			Clothes::RefreshStatus(a_actor);
		} else if (o == "Bathing") {
			Bathing::InteractBathing(a_actor, sender);
		} else if (o == "Masturbate") {
			if (StateOf(a_actor) == State::Masturbate) {
				MasturbateHarder(a_actor, sender);
			} else {
				PanelMasturbate(a_actor, std::clamp(static_cast<int>(Util::RandG1() * 3.0f), 0, 2));  // A 3293 RandomInt(1, 3)
			}
		} else if (o == "BeSilent" || o == "BeRespectful" || o == "WalkOnFour") {
			const char* faction = o == "BeSilent" ? "DOMShouldBeSilent" : o == "BeRespectful" ? "DOMShouldBeRespectful" : "DOMShouldWalkOnFour";
			if (!Registry::In(a_actor, faction)) {  // A 3304-3328: only switched on, never off
				o == "BeSilent" ? Interactions::ToggleSilent(a_actor) : o == "BeRespectful" ? Interactions::ToggleRespectful(a_actor) : Interactions::ToggleWalkOnFour(a_actor);
			}
		} else if (o == "StripArmor" || o == "StripWeapons") {
			CallActorScript(a_actor, o == "StripArmor" ? "StripMaybeDropArmor" : "StripMaybeDropWeapons", sender);
		} else if (o == "SetTrainer") {
			if (a_sender && CanTrain(a_sender)) {
				TrainerOf(a_actor, a_sender);  // A 3592: the sender is the trainer (a slave master or a slaver)
			}
		} else if (o == "InBag") {
			Sack::PutIn(a_actor, sender, true, false);
		} else if (o == "OutBag") {
			Sack::TakeOut(sender, Sack::SackOf(a_actor), Settings::Bool("TieupWhenUnBagToggle"), false);
		} else if (o == "GatherBag") {
			Sack::PickUp(sender, Sack::SackOf(a_actor));
		} else if (o == "DrinkThis") {
			// A 2426 -> A 3078 OnOrderDrinkThis. The port sent the order to the dialogue's Interact_Drink, whose alcohol
			// branch opens the gift menu (once per slave of a group order) and never asked is_group_order (A 9105)
			OnOrderDrinkThis(a_actor, sender, a_type);
		} else {
			return false;
		}
		return true;
	}

	void DefineRoutes()
	{
		const auto A = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Actor", a_fn, std::move(a_handler)); };
		const auto Q = [](std::initializer_list<const char*> a_names) {
			for (const char* n : a_names) {
				Shim::Quiet("DOM_Actor", n);
			}
		};

		// --- the order bus events this port serves (A 2560-3710): the same code as RegisterForOrder (ActorExtras.cpp) --
		static constexpr const char* orders[] = { "AnimateAbductionBack", "AnimateAbductionFront", "AnimateAbductionFloor", "AnimateUndress", "Chain", "ChainAndGag",
			"ChainAndBlindfold", "ChainGagAndBlindfold", "Cage", "CageAndGag", "CageAndBlindfold", "CageGagAndBlindfold", "Post", "PostAndGag", "PostAndBlindfold",
			"PostGagAndBlindfold", "Cross", "CrossAndGag", "CrossAndBlindfold", "CrossGagAndBlindfold", "Pillory", "PilloryAndGag", "PilloryAndBlindfold",
			"PilloryGagAndBlindfold", "Wheel", "WheelAndGag", "WheelAndBlindfold", "WheelGagAndBlindfold", "AddCuffsFront", "AddCuffsBack", "AddCuffsCrossed",
			"AddCuffsBoxTied", "AddYoke", "AddArmbinder", "AddCuffs", "AddPlugVaginal", "AddPlugAnal", "RemovePlug", "ApplyEquipmentEffects", "Bathing", "Masturbate",
			"BeSilent", "BeRespectful", "WalkOnFour", "StripArmor", "StripWeapons", "SetTrainer" };
		for (const char* order : orders) {
			Shim::On("DOM_Actor", std::string("OnOrder") + order, [order](C& c) {
				if (auto* a = SelfCaptive(c)) {
					OrderFor(a, c.Arg<RE::Actor*>(0), order, c.Arg<std::string>(2));
				}
			});
		}

		// --- equipment (A 5233-5770, 2246-2310, 18100): Clothes' equip pass of the current orders ---------------------
		const auto equip = [](const char* a_why, int a_animArg) -> Shim::Handler {
			return [a_why, a_animArg](C& c) {
				if (auto* a = SelfCaptive(c)) {
					Clothes::EquipNow(a, a_animArg >= 0 && c.Arg<bool>(static_cast<std::size_t>(a_animArg)), a_why);
				}
			};
		};
		A("EquipInventoryNow", equip("EquipInventoryNow", 0));
		A("EquipInventoryNowForced", equip("EquipInventoryNowForced", 2));
		A("EquipInventoryNowNoApply", equip("EquipInventoryNowNoApply", 0));
		A("EquipInventoryNowQuiet", equip("EquipInventoryNowQuiet", 0));
		A("EquipInventoryNowRefresh", equip("EquipInventoryNowRefresh", 0));
		A("SendOrderEquipInventory", equip("SendOrderEquipInventory", 0));
		A("SendOrderEquipInventoryForced", equip("SendOrderEquipInventoryForced", 1));
		A("SendOrderEquipInventoryNoApply", equip("SendOrderEquipInventoryNoApply", 0));
		A("SendOrderEquipInventoryQuiet", equip("SendOrderEquipInventoryQuiet", 0));
		A("SendOrderEquipInventoryRefresh", equip("SendOrderEquipInventoryRefresh", 0));
		A("TryEquipInventory", [](C& c) {  // A 18100: a naked-ordered slave may dare to dress (Clothes.TryWearClothes)
			if (auto* a = SelfCaptive(c)) {
				Clothes::TryWearClothes(a, c.Arg<bool>(0));
			}
		});
		A("CloseInventory", [](C& c) { if (auto* a = SelfCaptive(c)) { Clothes::TryWearClothes(a, false); } });  // A 4930
		for (const char* name : { "OnEquipInventory", "OnEquipInventoryNoApply", "OnEquipInventoryQuiet", "OnEquipInventoryRefresh" }) {
			A(name, equip(name, -1));
		}
		// int: the slots it changed (0 = nothing reported)
		for (const char* name : { "EquipInventory", "EquipInventoryRefresh" }) {
			A(name, [name](C& c) {
				if (auto* a = SelfCaptive(c)) {
					Clothes::EquipNow(a, false, name);
				}
				c.Return(std::int32_t{ 0 });
			});
		}
		const auto refresh = [](C& c) { Clothes::RefreshStatus(SelfCaptive(c)); };
		for (const char* name : { "ApplyEquipmentEffects", "OnApplyEquipmentEffects", "SendOrderApplyEquipmentEffects", "SetArmorStatus", "SetBondageDeviceStatus",
				 "SetBoundStatus", "SetCuffsStatus", "SetJewelryStatus", "SetNakedStatus", "SetShameClothesStatus", "SetWeaponStatus", "CheckBoundedArms" }) {
			A(name, refresh);
		}
		A("ForceEquip", [](C& c) {  // A 14843
			auto* a = SelfCaptive(c);
			auto* f = c.Arg<RE::TESForm*>(0);
			if (a && f && Gear::IsWearable(f)) {
				Gear::EquipItem(a, f, Devices::IsItemDevice(f));
			}
			c.Return(a && f && Gear::Equipped(a, f));
		});
		// the strip helpers of DoM's own strip functions (A 14869-15300): Clothes strips natively (OrderStrip, RipOff,
		// StripNoRefusal, the StripMaybeDrop* natives); nothing else called these
		Q({ "StripAndDrop", "StripAndDropAll", "StripAndDropArmor", "StripAndDropItem", "StripAndDropItemAmmo", "StripAndDropItemArmor", "StripAndDropItemForced",
			"StripAndDropItemWeapon", "StripAndDropWeapons", "StripAndDropWeaponsAndArmor", "StripAndKeepItem", "StripAndKeepItemAmmo", "StripAndKeepItemArmor",
			"StripAndKeepItemForced", "StripAndKeepItemWeapon", "StripMore", "StripMoreAll", "StripMoreArmor", "StripMoreWeapons", "StripMoreWeaponsAndArmor", "DropItem" });
		// the outfit and the bundle (A 5124-5230, 14581-14634): Clothes owns them (OpenBundle, OnRelease, the outfit swap)
		Q({ "CheckAndSetOutfit", "SetRestoreOutfitOnRelease", "SetAutoEquip", "CheckInventoryBag", "EmptyInventoryBag", "GetItemsFromInventoryBag",
			"SendItemsToInventoryBag", "SetInventoryBagName" });
		const auto bundle = [](C& c) {
			const auto* p = Registry::Find(c.SelfActor());
			c.Return(p && p->bag ? RE::TESForm::LookupByID<RE::TESObjectREFR>(p->bag) : static_cast<RE::TESObjectREFR*>(nullptr));
		};
		A("GetInventoryBag", bundle);
		A("CreateInventoryBag", bundle);
		A("get:has_heels", [](C& c) { c.Return(Clothes::WearsHeels(c.SelfActor())); });
		A("get:has_lingerie", [](C& c) { c.Return(Clothes::WearsLingerie(c.SelfActor())); });
		A("get:has_shame_clothes", [](C& c) { c.Return(Clothes::WearsShameClothes(c.SelfActor())); });
		A("get:has_weapon_in_inventory", [](C& c) {
			const auto items = Gear::Items(c.SelfActor());
			c.Return(std::ranges::any_of(items, [](const Gear::Item& i) { return Gear::IsWeapon(i.object); }));
		});
		// computed from what she wears / carries (A 4004-4660): the setters of DoM's cached values have nothing to hold
		Q({ "set:has_heels", "set:has_lingerie", "set:has_shame_clothes", "set:has_weapon_in_inventory", "set:has_gold", "set:is_naked" });

		// --- devices (A 5884-6010, 8447-8670, 6898) ---
		A("EquipPlugAnal", [](C& c) { if (auto* a = SelfCaptive(c)) { Devices::PutPlug(a, false, Player()); } });
		A("EquipPlugVaginal", [](C& c) { if (auto* a = SelfCaptive(c)) { Devices::PutPlug(a, true, Player()); } });
		A("RemovePlugAnal", [](C& c) { if (auto* a = SelfCaptive(c)) { Devices::TakePlug(a, false, c.Arg<RE::Actor*>(0)); } });
		A("RemovePlugVaginal", [](C& c) { if (auto* a = SelfCaptive(c)) { Devices::TakePlug(a, true, c.Arg<RE::Actor*>(0)); } });
		using Cu = Devices::Cuffs;
		for (auto [name, type] : { std::pair{ "Anim_BoundStartArmbinder", Cu::Armbinder }, std::pair{ "Anim_BoundStartBack", Cu::Back },
				 std::pair{ "Anim_BoundStartBoxTied", Cu::BoxTied }, std::pair{ "Anim_BoundStartCrossed", Cu::Crossed }, std::pair{ "Anim_BoundStartFront", Cu::Front },
				 std::pair{ "Anim_BoundStartYoke", Cu::Yoke } }) {
			A(name, [type](C& c) { if (auto* a = SelfCaptive(c)) { CuffsOn(a, type); } });
		}
		A("Anim_BoundStop", [](C& c) { if (auto* a = SelfCaptive(c)) { Devices::Uncuff(a); } });
		A("ExitTieUpSoft", [](C& c) { if (auto* a = SelfCaptive(c)) { Captivity::Untie(a, "exit tie up (soft)"); } });  // A 6898
		A("IsRestrainedCantKneel", [](C& c) {  // A 13625: chained or in furniture (tied up can kneel)
			const auto* p = Registry::Find(c.SelfActor());
			using Bh = Registry::Behaviour;
			c.Return(p && (p->behaviour == Bh::Chained || p->behaviour == Bh::Restrained || p->behaviour == Bh::Furniture));
		});
		// the generic hold behind EnterTieUp / EnterChained / EnterRestrained (A 6719): those natives run Captivity
		Q({ "EnterRestrainedBehaviour" });

		// --- animations (A 7312-8670, 9001, 16705-16840): Animator.cpp's scenes ----------------------------------------
		for (auto [name, kind] : { std::pair{ "Anim_AbductionBack", 0 }, std::pair{ "Anim_AbductionFront", 1 }, std::pair{ "Anim_AbductionFloor", 2 } }) {
			A(name, [kind](C& c) { Abduction(c.SelfActor(), c.Arg<RE::Actor*>(0), kind); });
		}
		for (auto [name, kind] : { std::pair{ "SendOrderAnimateAbductionBack", 0 }, std::pair{ "SendOrderAnimateAbductionFront", 1 },
				 std::pair{ "SendOrderAnimateAbductionFloor", 2 } }) {
			A(name, [kind](C& c) { Abduction(c.SelfActor(), c.Arg<RE::Actor*>(0), kind); });
		}
		A("Anim_GetHug", [](C& c) { Hug(SelfDom(c), c.Arg<RE::Actor*>(0)); });
		A("Anim_GetPlayerHug", [](C& c) { Hug(SelfDom(c), Player()); });
		A("Anim_Strip", [](C& c) { AnimStrip(SelfCaptive(c)); });
		A("SendOrderAnimateStrip", [](C& c) { AnimStrip(SelfCaptive(c)); });
		A("Anim_DressUp", [](C& c) { if (auto* a = SelfCaptive(c)) { AnimDressUp(a, c.Arg<bool>(0)); } });
		A("SendOrderAnimateDressUp", [](C& c) { if (auto* a = SelfCaptive(c)) { AnimDressUp(a, true); } });
		A("Anim_Undress", [](C& c) { if (auto* a = SelfCaptive(c)) { Animator::Play(a, c.Arg<RE::Actor*>(0), "DOMUndress", false); } });
		A("SendOrderAnimateUndress", [](C& c) { if (auto* a = SelfCaptive(c)) { Animator::Play(a, c.Arg<RE::Actor*>(0), "DOMUndress", false); } });
		A("SendOrderAnimate", [](C& c) {  // A 2204: the order "Animate" (Anim_IdleByString needs canIdle)
			if (auto* a = SelfCaptive(c); a && (!c.Arg<bool>(1) || !Registry::In(a, "DOMIdleNotAllowed"))) {
				Anim(a, c.Arg<std::string>(0));
			}
		});
		A("SpecialResetWithAnim", [](C& c) { if (auto* a = SelfCaptive(c)) { Anim(a, c.Arg<std::string>(0)); } });  // A 12065
		// the paired-scene primitives DoM's Start / Play / EndJSONAnimation used (marker placement, positions, angles,
		// camera): Animator::Play runs a whole scene natively, these had no caller outside DoM's core scripts
		Q({ "StartJSONAnimation", "PlayJSONAnimation", "PlayJSONAnimations", "EndJSONAnimation", "CheckJSONActors", "GetNbAnimScenes", "PlayDualAnimation",
			"PlayDualAnimationOnlyOther", "PlayAnotherDualAnim", "PlayAnotherDualAnimOnlyOther", "EndDualAnim", "EndDualAnimOnlyOther", "CenterOnAnimationMarker",
			"CheckAnimationMarker", "CheckAnimationMarkerAtTarget", "ClearPositionMarker", "OffsetCoords", "RestorePositions", "SavePositions", "SetLocation",
			"SetMarkerAngle1", "SetMarkerAngle2", "SetPositionMarker", "SetPositionMarkerAtTarget", "SetPoseMarkerAtFurniture", "CheckThirdPersonCamera",
			"get:anim_pos_center", "get:anim_pos_loc1", "get:anim_pos_loc2", "get:anim_pos_offsets", "get:anim_pos_other", "get:anim_pos_ref" });
		// DoM's developer tools of the debug wheel: MoveBone drives XPMSELib (XPMSE stays script-free in this build),
		// AddBodyMorph / DoTest had no caller but that wheel
		Q({ "MoveBone", "AddBodyMorph", "DoTest" });

		// --- masturbation (A 14177-14376) ---
		A("MasturbateHarder", [](C& c) { if (auto* a = SelfCaptive(c)) { MasturbateHarder(a, c.Arg<RE::Actor*>(0) ? c.Arg<RE::Actor*>(0) : Player()); } });
		// the idle choice inside the masturbate state: ActorBehaviours' masturbate state walks DoM's pose bands natively
		Q({ "ChooseMasturbateIdle", "ChooseMasturbateIdleKneeling", "ChooseMasturbateIdleLaying", "ChooseMasturbateIdleStanding", "ChooseOrgasmIdle",
			"ChooseOrgasmIdleKneeling", "ChooseOrgasmIdleLaying", "ChooseOrgasmIdleStanding", "GetNextMasturbatePoseId" });

		// --- the kiss (A 17296-17414): ActorExtras' Kiss does the check, the answers and the training in one go ---
		Q({ "CheckKissAbuser", "CheckKissAroused", "CheckKissEnd", "CheckKissKink", "CheckKissOK", "CheckKissZero", "ChooseNoToKiss", "ChooseYesToKiss",
			"ReceiveOralKiss", "ReceiveSensualKiss", "ReceiveVaginalKiss" });

		// --- the magic effects (DOMMagicLustEffect, ...Mood, ...Persona*, ...Subjugation, ...VirginRestore: A 17599-17680)
		A("Alter_Mood", [](C& c) { if (auto* m = MindOf(SelfDom(c))) { m->set_mood(c.Arg<std::string>(0)); } });
		A("Alter_Lust", [](C& c) {
			auto* a = SelfDom(c);
			auto* m = MindOf(a);
			if (!m) {
				return;
			}
			const float amount = c.Arg<float>(1);
			Answer(a, "Aroused", c.Arg<RE::Actor*>(0));
			m->IncreaseArousalMagic(amount);
			const auto name = ActorName(a);
			m->SendNotificationAbuse(amount > 0.0f ? name + "'s cheeks got red for a short while" : amount < 0.0f ? name + " doesn't feel so horny anymore" :
			                                                                                                     "Lust spell has no effect on " + name);
		});
		A("Alter_Persona", [](C& c) {
			auto* a = SelfDom(c);
			auto* m = MindOf(a);
			if (!m) {
				return;
			}
			const float amount = c.Arg<float>(0);
			m->IncreasePersonaForced(amount);
			const auto name = ActorName(a);
			m->SendNotificationAbuse(amount > 0.0f ? name + "'s eyes blink for a short while" : amount < 0.0f ? name + "'s eyes got dull for a short while" :
			                                                                                                  "Persona spell has no effect on " + name + "'s personna");
		});
		A("Alter_Training", [](C& c) {
			auto* a = SelfDom(c);
			auto* m = MindOf(a);
			if (!m) {
				return;
			}
			m->TrainAll(c.Arg<float>(0));
			const float sub = m->submission();
			const auto  name = ActorName(a);
			m->SendNotificationAbuse(name + (sub < 34.0f ? " looks down for a short while" : sub < 70.0f ? " looks down for a while" :
			                                 sub < 100.0f ? " looks down in submission" : " looks down in total submission"));
		});
		A("Alter_Virginity", [](C& c) {
			auto* a = SelfDom(c);
			if (auto* m = MindOf(a)) {
				m->RecoverVirginity();
				m->SendNotificationAbuse(ActorName(a) + "'s cheeks went red for a short while");
			}
		});
		A("Restore_Persona", [](C& c) {
			auto* a = SelfDom(c);
			if (auto* m = MindOf(a)) {
				m->RestorePersonality();
				m->SendNotificationAbuse(ActorName(a) + "'s eyes blink for a short while");
			}
		});

		// --- trainees and trainers (A 11011-11950, 20553-22660) ---
		A("AddTrainer", [](C& c) { if (auto* a = SelfCaptive(c)) { TrainerOf(a, ScriptActor(c, 0)); } });
		A("AddTraineeToArray", [](C& c) {
			auto* a = SelfDom(c);
			auto* t = ScriptActor(c, 0);
			if (a && t) {
				TrainerOf(t, a);
			}
			c.Return(a && t && Trainer(t) == a);
		});
		A("GetTrainer", [](C& c) { c.ReturnScript(ActorScript(Trainer(c.SelfActor()))); });
		A("GetCurrentTrainee", [](C& c) {
			const auto* s = Find(c.SelfActor());
			c.ReturnScript(ActorScript(s ? ActorOf(s->trainee) : nullptr));
		});
		A("GetTrainee", [](C& c) {
			const auto* s = Find(c.SelfActor());
			const auto  i = static_cast<std::size_t>(std::max(0, c.Arg<std::int32_t>(0)));
			c.ReturnScript(ActorScript(s && i < s->trainees.size() ? ActorOf(s->trainees[i]) : nullptr));
		});
		A("GetTraineeIndex", [](C& c) {
			const auto* s = Find(c.SelfActor());
			auto*       t = ScriptActor(c, 0);
			std::int32_t index = -1;
			for (std::size_t i = 0; s && t && i < s->trainees.size(); ++i) {
				if (s->trainees[i] == t->GetFormID()) {
					index = static_cast<std::int32_t>(i);
				}
			}
			c.Return(index);
		});
		A("GetWhippedTraineeActor", [](C& c) { const auto* s = Find(c.SelfActor()); c.Return(s ? ActorOf(s->whipped) : static_cast<RE::Actor*>(nullptr)); });
		A("SetWhippedTrainee", [](C& c) {
			if (auto* s = Find(c.SelfActor())) {
				auto* t = ScriptActor(c, 0);
				s->whipped = t ? t->GetFormID() : 0;
			}
		});
		A("ChainTrainee", [](C& c) {  // A 11895
			auto* a = SelfDom(c);
			auto* t = ScriptActor(c, 0);
			if (a && t && IsCaptive(t)) {
				Notify(a, ActorName(a) + " chains " + ActorName(t));
				Captivity::Restrain(t, "DOMTiedUpChained", 0, true);
			}
		});
		// A 11771, for a captive trainer or a slaver (DOM_Keys.DOMDoChainTrainees K 10211). Port bug, fixed: the kink was
		// 106 "objectifying slaves"; DoM registers 103 "tying-up slaves" (A 11783) - SecureTraineesOf does
		A("ChainTrainees", [](C& c) {
			if (auto* a = c.SelfActor(); CanTrain(a)) {
				SecureTraineesOf(a, 2);
			}
		});
		A("RestrainTrainee", [](C& c) { if (auto* t = ScriptActor(c, 0); t && IsCaptive(t)) { Captivity::TieUp(t, "restrained by the trainer"); } });
		A("SecureTrainee", [](C& c) { if (auto* t = ScriptActor(c, 0); t && IsCaptive(t)) { Captivity::TieUp(t, "secured by the trainer"); } });
		A("RestrainTraineeInFurniture", [](C& c) { if (auto* a = SelfDom(c)) { SecureTraineesOf(a, 1); } });
		A("PoseOrRestrainTrainees", [](C& c) { if (auto* a = SelfDom(c)) { SecureTraineesOf(a, 0); } });
		A("DanceTrainee", [](C& c) { auto* a = SelfDom(c); if (auto* t = ScriptActor(c, 0); a && t) { PoseOrder(t, a, "DoDance"); } });
		A("DisplayTrainee", [](C& c) { auto* a = SelfDom(c); if (auto* t = ScriptActor(c, 0); a && t) { PoseOrder(t, a, "DoSubmissive"); } });
		A("PoseTrainee", [](C& c) { auto* a = SelfDom(c); if (auto* t = ScriptActor(c, 0); a && t) { PoseOrder(t, a, "DoPose"); } });
		A("MasturbateTrainee", [](C& c) { if (auto* t = ScriptActor(c, 0); t && IsCaptive(t)) { PanelMasturbate(t, 1); } });
		A("MasturbateTrainees", [](C& c) {  // A 11669, a captive trainer or a slaver (K 10178 on the trainer abuse menu)
			auto*       a = c.SelfActor();
			const auto* s = CanTrain(a) ? Find(a) : nullptr;
			for (const auto id : s ? s->trainees : std::vector<RE::FormID>{}) {
				if (auto* t = ActorOf(id); t && IsCaptive(t) && CanMove(t)) {
					PanelMasturbate(t, 1);
				}
			}
		});
		A("EnterPunishing", [](C& c) {  // A 6280 (DOMThugSlavePunish): a slave master's or a recruited slaver's order
			auto* a = SelfDom(c);
			if (!a) {
				return;
			}
			if (StateOf(a) == State::Punishing) {
				Notify(a, ActorName(a) + " is already punishing slaves");
				return;
			}
			Enter(a, State::Punishing, "order: punish the slaves");
		});
		A("StartPunishmentOn", [](C& c) {  // A 12989: the trainer punishes a trainee, if she obeys
			auto* a = SelfDom(c);
			auto* m = MindOf(a);
			auto* victim = ScriptActor(c, 0);
			if (!m || !victim || victim == a || Registry::In(a, "DOMHasRestrains")) {
				return;
			}
			if (!m->WillObey(18, 1, 0)) {
				Answer(a, "No", CurrentTrainer(a));
				return;
			}
			Interactions::Punish(victim, a, c.Arg<std::string>(1), c.Arg<std::string>(2), c.Arg<std::string>(3));  // the tag (port bug, fixed: dropped)
		});
		// the trainee bookkeeping DoM's own loops ran (array refresh, re-checks after a load): the trainer / trainee links
		// are the Slave fields, saved in 'ACTR' and checked by ActorBehaviours on every update
		Q({ "CheckTrainee", "RecheckTrainees", "RecheckTrainer", "LoadAllTrainees", "UpdateTraineeArray", "PunishingUpdateGameTime" });

		// --- the slot's life cycle (A 714-1500): Captivity / Mind / ActorAlias do capture, load and release natively ---
		Q({ "SetActorBusy", "SetActorReady", "SetMindBusy", "SetMindReady", "ClearFactions", "ClearValues", "DoClear", "DoDeleteActor", "ReCheck", "SetInitialBehaviour",
			"SetBehaviourByFaction", "StartBehaviour", "EndBehaviour", "SetPrevPoseState", "SetSandboxStatus", "UpdateLocation", "HandleDirtOnUpdate" });
		A("CheckUniqueIsClone", [](C& c) { c.Return(false); });  // A 1356: this port never clones an NPC
		A("SetProperties", [](C& c) {  // A 901 (other mods' scripts called it): a captive is a player-owned slave, a slaver
			// slot's actor a player-owned slaver - both set at capture / recruit (Captivity, RestSlavers Adopt)
			if (!c.Arg<bool>(1)) {
				logger::info("actor alias: SetProperties(isSlave {}, playerOwned {}) on {:08X} - only the player's slaves and slavers exist here", c.Arg<bool>(0), c.Arg<bool>(1),
					c.SelfActor() ? c.SelfActor()->GetFormID() : 0);
			}
		});
		A("SetPlayerPotentialFollower", [](C& c) {  // A 1286
			auto* a = SelfCaptive(c);
			if (!a || a->IsPlayerRef()) {
				return;
			}
			for (const char* p : { "DunPlayerAllyFaction", "PotentialFollowerFaction" }) {
				if (auto* f = Forms::PropAs<RE::TESFaction>("DOM_Core", p)) {
					Forms::SetFaction(a, f, 0);
				}
			}
			if (auto* f = Forms::PropAs<RE::TESFaction>("DOM_Core", "CurrentFollowerFaction")) {
				Forms::SetFaction(a, f, -1);
			}
		});
		A("CleanFactions", [](C& c) {  // A 9480 (DOMSlaveReclean)
			auto* a = c.Arg<RE::Actor*>(0) ? c.Arg<RE::Actor*>(0) : SelfCaptive(c);
			if (!a || !IsCaptive(a)) {
				return;
			}
			CoreFamily::RecleanFactions(a);  // A 9483-9488: save the DoM factions, full cleaning, strip, restore
			for (const char* f : { "DOMNoCleanFaction", "DOMNoCleanCrimeFaction", "DOMActorRivalIsVictim", "DOMActorFriendIsVictim", "DOMActorIsVictim" }) {
				Registry::Remove(a, f);  // A 9489-9493
			}
			Pap(a, "IgnoreFriendlyHits", true);  // A 9494
			// Deviation: DoM's strip (A 9487) also took the vanilla factions the capture gives a slave (DunPlayerAllyFaction,
			// dunPrisonerFaction, ... A 9470-9472) until the next mood change put some back; a recleaned slave was no
			// longer the player's ally. The capture's set (Captivity) is given back at once.
			for (const char* name : { "DunPlayerAllyFaction", "BardAudienceExcludedFaction", "WINeverFillAliasesFaction", "dunPrisonerFaction" }) {
				if (auto* f = Forms::Get<RE::TESFaction>(name); f && !Forms::InFaction(a, f)) {
					Forms::SetFaction(a, f, 0);
				}
			}
			// the origCrimeFaction (person.crimeFaction) stays, as in DoM (A 9480 does not reset it)
			// DoM's RemoveFromAllFactions (A 9487) took DOMPlayerEnemyFaction off for real; here it lives in the registry and
			// Registry::Project put it straight back - the reclean must still calm a hostile slave (as the port did before)
			TurnOffCrime(a);
			logger::info("actor alias: {} {:08X} factions recleaned", ActorName(a), a->GetFormID());
		});
		A("GetGenderbyString", [](C& c) {  // A 836
			auto* m = MindOf(c.SelfActor());
			const int sex = m ? m->actorSex : 1;
			c.Return(std::string(sex == 0 ? "male" : sex == 1 ? "female" : sex == 2 ? "futa" : "male"));
		});
		// the sex of an actor is read from her base by the mind (Mind::actorSex); DOM_PlayerAlias set the player's own
		// alias with these, and the player is no DOM_Actor here (no player-as-slave)
		Q({ "SetGender", "SetGenderByString" });

		// --- the dual-animation partner (A 11040 / 11054) and the marks' colour ---
		A("GetActorPartner", [](C& c) {
			const auto it = c.SelfActor() ? g_partner.find(c.SelfActor()->GetFormID()) : g_partner.end();
			c.Return(it != g_partner.end() ? ActorOf(it->second) : static_cast<RE::Actor*>(nullptr));
		});
		A("SetActorPartner", [](C& c) {
			if (auto* a = c.SelfActor()) {
				auto* p = c.Arg<RE::Actor*>(0);
				p ? void(g_partner[a->GetFormID()] = p->GetFormID()) : void(g_partner.erase(a->GetFormID()));
			}
		});
		A("GetMarksGlowColor", [](C& c) { c.Return(GlowColor(c.SelfActor())); });
		A("GetStringGlowColor", [](C& c) { c.Return(Util::ConvertIDToHex(static_cast<std::uint32_t>(GlowColor(c.SelfActor())))); });
		// the brand and the slave marks (A 15528-15680): ActorExtras' Mark applies DoM's DoMMarks / DoMStatus sections
		A("TryApplyBrand", [](C& c) { if (auto* a = SelfCaptive(c)) { Mark(a, Owner(a), true, true); } });
		A("TryApplyMarks", [](C& c) { if (auto* a = SelfCaptive(c)) { Mark(a, Owner(a), false, true); } });
		A("SetBrandFromStatus", [](C& c) { if (auto* a = SelfCaptive(c)) { Mark(a, Owner(a), true, true); } });
		A("SetMarksFromStatus", [](C& c) { if (auto* a = SelfCaptive(c)) { Mark(a, Owner(a), false, true); } });
		for (auto [name, brand] : { std::pair{ "ResetBrand", true }, std::pair{ "ResetMarks", false } }) {
			A(name, [brand](C& c) {
				auto*       a = SelfCaptive(c);
				const auto* s = Find(a);
				if (s && (brand ? s->branded : s->marked)) {
					Mark(a, Owner(a), brand, true);
				}
			});
		}
		A("ResetTats", [](C& c) {
			auto*       a = SelfCaptive(c);
			const auto* s = Find(a);
			if (s && s->branded) {
				Mark(a, Owner(a), true, true);
			}
			if (s && s->marked) {
				Mark(a, Owner(a), false, true);
			}
		});
		// DoM built every tattoo by hand in a JContainers map (AddTattoo*, RetainedMap*) and chose the brand texture by
		// file name (SetBrandTats*, SetTatsFromStatus); the port applies the same tattoos by name from DoM's SlaveTats pack
		Q({ "AddTattoo", "AddTattooAlpha", "AddTattooGlowGloss", "RetainedMap", "RetainedMap1Pair", "RetainedMap2Pair", "RetainedMap3Pair", "RetainedMap4Pair",
			"SetBrandTatsDOM", "SetBrandTatsMaid", "SetBrandTatsMiner", "SetTatsFromStatus" });

		// --- the bath and dirt (A 3899, 4405-4440, 16852-16860) ---
		A("get:wet_level", [](C& c) { c.Return(Bathing::Wetness(c.SelfActor())); });  // A 4437 (DOM_Bathing.GetWetness)
		A("set:wet_level", [](C& c) { Bathing::SetWet(SelfCaptive(c), c.Arg<float>(0)); });
		A("get:dirty_level", [](C& c) { c.Return(static_cast<float>(Bathing::DirtLevel(c.SelfActor()))); });
		A("set:dirty_level", [](C& c) {
			if (auto* a = SelfCaptive(c)) {
				const int v = std::clamp(static_cast<int>(c.Arg<float>(0)), 0, 100);
				v > 0 ? Registry::SetRank(a, "DOMDirtiness", v) : Registry::Remove(a, "DOMDirtiness");
			}
		});
		// the work finders of DoM's work / jail / sweep states (A 22715-23400): ActorBehaviours finds the places natively
		Q({ "GetNearbyContainer", "GetNearbyFlora", "GetNearbyJail", "GetNearbyMine", "GetNearbyTree", "GetNearbyWoodChoppingBlock", "GetNearbyZazPose",
			"GetNewWorkplace", "FindAllReferencesOfFormTypeInRadius5", "CleanMess", "IsAWorldObject" });
	}
}
