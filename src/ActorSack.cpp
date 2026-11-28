#include "ActorInternal.h"
#include "RestInternal.h"

#include "Captivity.h"
#include "Devices.h"
#include "Forms.h"
#include "Items.h"
#include "Settings.h"
#include "Sex.h"
#include "Animator.h"
#include "Vm.h"
#include "legacy/Prey.h"

// The burlap sack: DOM_BurlapSack (the script on the placed sack, B <line>), DOM_Keys K 11067-11290 (put in, put in
// in place, pick up, take out), DOM_Actor's InBag / OutBag / GatherBag orders (A 3053-3075) and the wait_in_bag state
// (ActorBehaviours.cpp). The sack is a reference placed from DOM_Core.DOMBurlapSack; the victim waits in DoM's hidden
// cell (DOMTonyMarker) until she is taken out. What the sack's script kept (victim, the behaviour to go back to, the
// container) is kept here and saved in 'REST'.
namespace CoD::Rest::Detail
{
	using namespace CoD::ActorAlias;

	namespace
	{
		struct SackData
		{
			RE::FormID  victim{ 0 };
			RE::FormID  container{ 0 };
			std::string behaviour;
		};
		std::unordered_map<RE::FormID, SackData> g_sacks;  // placed sack reference -> what DOM_BurlapSack kept

		RE::TESObjectREFR* Ref(RE::FormID a_id) { return a_id ? RE::TESForm::LookupByID<RE::TESObjectREFR>(a_id) : nullptr; }

		RE::TESObjectREFR* SackFor(RE::Actor* a_victim)
		{
			if (!a_victim) {
				return nullptr;
			}
			for (const auto& [id, d] : g_sacks) {
				if (d.victim == a_victim->GetFormID()) {
					return Ref(id);
				}
			}
			return nullptr;
		}

		// K 10268 isRescuedByWitness: a lover who was submitted before is never rescued; else a witness of her crime
		// faction who sees the player (the predator's eye search) raises the alarm
		bool RescuedByWitness(RE::Actor* a_victim)
		{
			auto* player = Player();
			if (!a_victim || !player) {
				return false;
			}
			if (RelationshipRank(a_victim, player) >= 4 && FacetRank(a_victim, "DOMTrainSubmission") >= 84) {
				return false;
			}
			if (!Settings::Bool("AlarmToggleWitness3")) {
				return false;
			}
			if (auto* witness = DOMFW::Prey::Witness(a_victim)) {
				CoD::Notify(std::string(witness->GetDisplayFullName()) + " saw everything!");
				Pap(witness, "SendAssaultAlarm");
				logger::info("sack: {} {:08X} - witness {} {:08X} raised the alarm", a_victim->GetDisplayFullName(), a_victim->GetFormID(), witness->GetDisplayFullName(),
					witness->GetFormID());
				return true;
			}
			return false;
		}

		bool CanSack(RE::Actor* a_target)
		{
			if (!a_target || a_target->IsChild() || a_target->IsOnMount() || a_target->IsPlayerRef()) {
				return false;
			}
			RE::TESForm* race = a_target->GetRace();
			RE::TESForm* base = a_target->GetActorBase();
			return Gear::HasKw(race, "ActorTypeNPC") || Gear::HasKw(race, "ActorTypeCreature") || Gear::HasKw(base, "ActorTypeNPC") ||
			       Gear::HasKw(base, "ActorTypeCreature");
		}

		void SetName(RE::TESObjectREFR* a_sack, const std::string& a_name) { Pap(a_sack, "SetDisplayName", RE::BSFixedString(a_name), true); }

		// the behaviour the sack stored, when she comes out (K 11251: sl_alias.behaviour = beh)
		void Restore(RE::Actor* a_actor, const std::string& a_behaviour)
		{
			if (a_behaviour == "follow_player" || a_behaviour == "follow_trainer") {
				EnterFollowPlayerOrTrainer(a_actor);
			} else if (a_behaviour == "wait_sandbox") {
				EnterWaitSandbox(a_actor);
			} else if (a_behaviour == "tied" || a_behaviour == "chained" || a_behaviour == "restrained") {
				Captivity::TieUp(a_actor, "out of the sack: tied as before");
			} else {
				EnterWait(a_actor);  // wait, do_nothing and the states that need their place (pose, work, jail) wait
			}
		}
	}

	RE::TESObjectREFR* PutInSack(RE::Actor* a_target, RE::Actor* a_carrier, bool a_inPlace, bool a_alert)
	{
		auto* base = CoreForm("DOMBurlapSack");
		auto* object = base ? base->As<RE::TESBoundObject>() : nullptr;
		if (!CanSack(a_target) || !a_carrier || !object) {
			return nullptr;
		}
		const bool captive = IsCaptive(a_target);
		if (captive) {
			// K 11084: !canAnimate (in a scene, a paired animation, no 3D) or in training refuses
			if (!a_target->Is3DLoaded() || Animator::Busy(a_target) || Sex::IsAnimating(a_target) || Registry::In(a_target, "DOMAnimatingFaction") ||
				(CurrentTrainer(a_target) != Owner(a_target))) {
				logger::info("sack: {} {:08X} cannot be put in a sack now (busy or in training)", ActorName(a_target), a_target->GetFormID());
				return nullptr;
			}
		} else if (a_alert && !Registry::IsCaptive(a_target) && RescuedByWitness(a_target)) {
			return nullptr;
		}
		if (a_inPlace) {
			Anim(a_carrier, "DOMTyingUpAnim");  // K 11141 SendTieupAnimationEvent
		}
		auto  placed = (a_inPlace ? static_cast<RE::TESObjectREFR*>(a_target) : a_carrier)->PlaceObjectAtMe(object, false);
		auto* sack = placed ? placed.get() : nullptr;
		if (!sack) {
			return nullptr;
		}
		SackData d;
		d.victim = a_target->GetFormID();
		SetName(sack, "Sack with " + std::string(a_target->GetDisplayFullName()));
		if (captive) {
			const auto beh = StateName(a_target);
			const auto* person = Registry::Find(a_target);
			d.behaviour = beh == "restrained_in_furniture" ? "tied" : !beh.empty() ? beh : person ? Registry::Name(person->behaviour) : "wait";
			Ensure(a_target).bag = sack->GetFormID();
			Enter(a_target, State::WaitInBag, a_inPlace ? "put in a sack in place" : "put in a sack");
		} else {
			Registry::SetRank(a_target, "DOMActionInContainer", 1);
			Registry::SetRank(a_target, "DOMNbBondage", std::max(0, Registry::Rank(a_target, "DOMNbBondage")) + 1);  // TrainNb
		}
		g_sacks[sack->GetFormID()] = d;
		if (auto* hidden = CoreForm("DOMTonyMarker"); hidden && hidden->As<RE::TESObjectREFR>()) {
			a_target->MoveTo(hidden->As<RE::TESObjectREFR>());  // K 11120: somewhere that is nowhere
		}
		if (!a_inPlace) {
			// ObjectReference.AddItem of a reference: the sack itself goes into the carrier's inventory (OnContainerChanged)
			Vm::CallNative(a_carrier, "AddItem", Vm::Callback{}, static_cast<RE::TESForm*>(sack), std::int32_t{ 1 }, true);
		}
		logger::info("sack: {} {:08X} put in sack {:08X} {} (behaviour kept: '{}')", a_target->GetDisplayFullName(), a_target->GetFormID(), sack->GetFormID(),
			a_inPlace ? "in place" : "carried", d.behaviour);
		return sack;
	}

	bool TakeOutOfSack(RE::Actor* a_carrier, RE::TESObjectREFR* a_sack, bool a_tieUp, bool a_animCarrier)
	{
		if (!a_carrier) {
			return false;
		}
		if (!a_sack) {  // K 11181: a sack the carrier holds (DoM only logged and returned here: the first one is used)
			for (const auto& [id, d] : g_sacks) {
				if (d.container == a_carrier->GetFormID() && d.victim) {
					a_sack = Ref(id);
					break;
				}
			}
		}
		const auto it = a_sack ? g_sacks.find(a_sack->GetFormID()) : g_sacks.end();
		if (it == g_sacks.end() || !it->second.victim) {
			logger::info("sack: take out - no sack with a victim");
			return false;
		}
		auto* victim = ActorOf(it->second.victim);
		if (!victim) {
			logger::warn("sack: {:08X} holds a victim that no longer exists - emptied", a_sack->GetFormID());
			g_sacks.erase(it);
			return false;
		}
		// K 11203: from a container the victim comes out next to the carrier, else next to the sack on the ground
		RE::TESObjectREFR* at = it->second.container ? static_cast<RE::TESObjectREFR*>(a_carrier) : a_sack;
		const std::string  beh = it->second.behaviour;
		if (Registry::In(victim, "DOMActionTied")) {
			a_tieUp = true;
		}
		if (a_animCarrier && (!a_carrier->IsPlayerRef() || Settings::Bool("DoAnimPlayerTieup"))) {
			Anim(a_carrier, "DOMTyingUpAnim");
		}
		const auto  sackId = a_sack->GetFormID();
		const auto* vs = victim->AsActorState();
		const bool  unconscious = vs && (vs->GetSitSleepState() == RE::SIT_SLEEP_STATE::kIsSleeping || vs->GetLifeState() == RE::ACTOR_LIFE_STATE::kUnconcious);
		g_sacks.erase(it);
		SetName(a_sack, "Empty sack");
		Pap(victim, "SetAlpha", 0.0f, false);
		const bool captive = IsCaptive(victim);
		if (captive) {
			auto* s = Find(victim);
			if (s) {
				s->bag = 0;
			}
			if (a_tieUp) {
				Captivity::TieUp(victim, "taken out of the sack, tied");
				Devices::PutGag(victim, nullptr, a_carrier);
			} else {
				Restore(victim, beh);
			}
		} else {
			Registry::Remove(victim, "DOMActionInContainer");
		}
		const auto vid = victim->GetFormID(), aid = at->GetFormID();
		const bool callForHelp = !captive && !a_tieUp && a_carrier->IsPlayerRef() && Settings::Bool("AlarmToggleAbduction2") && !unconscious &&
		                         !Registry::In(victim, "DOMActorExcludedFaction");
		// K 11248: Wait(1.0), then out next to the place, facing it; visible again; Wait(1.0); the sack is deleted
		Rest::After(1.0f, [vid, aid, sackId, captive, a_tieUp, callForHelp] {
			auto* v = ActorOf(vid);
			auto* place = Ref(aid);
			if (!v || !place) {
				return;
			}
			// K 11272: MoveTo(the_ref, 64 sin, 64 cos, height / 2 + 32) - one Papyrus call keeps the engine's own placement
			const float a = place->GetAngleZ();
			Pap(v, "MoveTo", place, 64.0f * std::sin(a), 64.0f * std::cos(a), 32.0f, false);
			if (!captive) {
				if (a_tieUp) {
					Captivity::TieStranger(v, false);
				} else {
					Captivity::UntieStranger(v, callForHelp);
				}
			}
			Pap(v, "SetAlpha", 1.0f, false);
			Rest::After(1.0f, [sackId] {
				if (auto* sack = Ref(sackId)) {
					Pap(sack, "Delete");  // K 11293 objSack.Delete() (also when it sits in an inventory)
				}
			});
		});
		logger::info("sack: {} {:08X} taken out of sack {:08X}{}", victim->GetDisplayFullName(), vid, sackId, a_tieUp ? " and tied" : "");
		return true;
	}

	void DefineSack()
	{
		const auto B = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_BurlapSack", a_fn, std::move(a_handler)); };
		// B 8 OnContainerChanged: the sack on an actor is worn on the back (the sack armour, unless that slot is taken)
		B("OnContainerChanged", [](C& c) {
			auto* sack = c.Self<RE::TESObjectREFR*>();
			if (!sack) {
				return;
			}
			auto* to = c.Arg<RE::TESObjectREFR*>(0);
			auto  it = g_sacks.find(sack->GetFormID());
			if (it != g_sacks.end()) {
				it->second.container = to ? to->GetFormID() : 0;
			} else if (to) {
				g_sacks[sack->GetFormID()].container = to->GetFormID();
			}
			auto* actor = to ? to->As<RE::Actor>() : nullptr;
			auto* armor = Forms::PropAs<RE::TESObjectARMO>("DOM_BurlapSack", "DOMBurlapSack");
			if (actor && armor && !Gear::WornForm(actor, Gear::Slots(armor))) {
				if (auto* manager = RE::ActorEquipManager::GetSingleton()) {
					if (Gear::Count(actor, armor) <= 0) {
						actor->AddObjectToContainer(armor, nullptr, 1, nullptr);
					}
					manager->EquipObject(actor, armor, nullptr, 1, nullptr, false, true, false);
				}
			}
		});
		B("GetContainer", [](C& c) {
			auto* sack = c.Self<RE::TESObjectREFR*>();
			const auto it = sack ? g_sacks.find(sack->GetFormID()) : g_sacks.end();
			c.Return(it != g_sacks.end() ? Ref(it->second.container) : static_cast<RE::TESObjectREFR*>(nullptr));
		});
		B("GetVictim", [](C& c) { c.Return(Sack::VictimOf(c.Self<RE::TESObjectREFR*>())); });
		B("SetVictim", [](C& c) {
			if (auto* sack = c.Self<RE::TESObjectREFR*>()) {
				auto* v = c.Arg<RE::Actor*>(0);
				g_sacks[sack->GetFormID()].victim = v ? v->GetFormID() : 0;
			}
		});
		B("GetBehaviour", [](C& c) {
			auto* sack = c.Self<RE::TESObjectREFR*>();
			const auto it = sack ? g_sacks.find(sack->GetFormID()) : g_sacks.end();
			c.Return(it != g_sacks.end() ? it->second.behaviour : std::string{});
		});
		B("SetBehaviour", [](C& c) {
			if (auto* sack = c.Self<RE::TESObjectREFR*>()) {
				g_sacks[sack->GetFormID()].behaviour = c.Arg<std::string>(0);
			}
		});

		// DOM_Actor's sack orders (A 3053 InBag: in place / 3060 OutBag / 3069 GatherBag: the player picks it up)
		const auto A = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Actor", a_fn, std::move(a_handler)); };
		A("OnOrderInBag", [](C& c) {
			if (auto* a = c.SelfActor(); IsCaptive(a) && !SackFor(a)) {
				PutInSack(a, c.Arg<RE::Actor*>(0) ? c.Arg<RE::Actor*>(0) : Player(), true, false);
			}
		});
		A("OnOrderOutBag", [](C& c) {
			if (auto* a = c.SelfActor(); a && SackFor(a)) {
				TakeOutOfSack(c.Arg<RE::Actor*>(0) ? c.Arg<RE::Actor*>(0) : Player(), SackFor(a), Settings::Bool("TieupWhenUnBagToggle"), false);
			}
		});
		A("OnOrderGatherBag", [](C& c) {
			if (auto* a = c.SelfActor(); a && SackFor(a)) {
				Sack::PickUp(c.Arg<RE::Actor*>(0) ? c.Arg<RE::Actor*>(0) : Player(), SackFor(a));
			}
		});
	}

	void OnGameSack()
	{
		auto* player = Player();
		auto* perk = Forms::PropAs<RE::BGSPerk>("DOM_Core", "DOMBurlapSackPerk");
		if (player && perk) {  // DOM_Core.RegisterPerks 2700 (the take-out choices of the sack's activation)
			const bool want = Settings::Bool("HasBurlapSackPerk");
			if (want && !player->HasPerk(perk)) {
				player->AddPerk(perk);
				logger::info("player: perk DOMBurlapSackPerk added");
			} else if (!want && player->HasPerk(perk)) {
				player->RemovePerk(perk);
			}
		}
		std::size_t gone = 0;
		for (auto it = g_sacks.begin(); it != g_sacks.end();) {
			if (!Ref(it->first)) {
				if (auto* v = ActorOf(it->second.victim)) {  // the sack was deleted with her inside: she comes back next to the player
					logger::warn("sack: {:08X} is gone with {} {:08X} inside - she is put next to the player", it->first, v->GetDisplayFullName(), v->GetFormID());
					const auto vid = v->GetFormID();
					Rest::After(2.0f, [vid] {
						auto* a = ActorOf(vid);
						if (a && Player()) {
							a->MoveTo(Player());
							Pap(a, "SetAlpha", 1.0f, false);
							if (IsCaptive(a)) {
								EnterWait(a);
							} else {
								Registry::Remove(a, "DOMActionInContainer");
							}
						}
					});
				}
				it = g_sacks.erase(it);
				++gone;
			} else {
				++it;
			}
		}
		if (!g_sacks.empty() || gone) {
			logger::info("sack: {} sack(s) with a victim known, {} gone", g_sacks.size(), gone);
		}
	}

	void SaveSack(Writer& w)
	{
		w(static_cast<std::uint32_t>(g_sacks.size()));
		for (const auto& [id, d] : g_sacks) {
			w(id);
			w(d.victim);
			w(d.container);
			w.Str(d.behaviour);
		}
	}

	bool LoadSack(Reader& r)
	{
		std::uint32_t n = 0;
		r(n);
		for (std::uint32_t i = 0; r.ok && i < n && i < 4096; ++i) {
			RE::FormID id = 0;
			SackData   d;
			r(id);
			r(d.victim);
			r(d.container);
			r.Str(d.behaviour);
			id = r.Id(id);
			d.victim = r.Id(d.victim);
			d.container = r.Id(d.container);
			if (r.ok && id) {
				g_sacks[id] = std::move(d);
			}
		}
		return r.ok;
	}

	void RevertSack() { g_sacks.clear(); }
}

namespace CoD::Sack
{
	RE::TESObjectREFR* PutIn(RE::Actor* a_target, RE::Actor* a_carrier, bool a_inPlace, bool a_alert)
	{
		return Rest::Detail::PutInSack(a_target, a_carrier, a_inPlace, a_alert);
	}

	bool TakeOut(RE::Actor* a_carrier, RE::TESObjectREFR* a_sack, bool a_tieUp, bool a_animCarrier)
	{
		return Rest::Detail::TakeOutOfSack(a_carrier, a_sack, a_tieUp, a_animCarrier);
	}

	void PickUp(RE::Actor* a_carrier, RE::TESObjectREFR* a_sack)  // K 11174
	{
		if (a_carrier && a_sack) {
			ActorAlias::Pap(a_carrier, "AddItem", static_cast<RE::TESForm*>(a_sack), std::int32_t{ 1 }, true);
		}
	}

	RE::Actor* VictimOf(RE::TESObjectREFR* a_sack)
	{
		const auto it = a_sack ? Rest::Detail::g_sacks.find(a_sack->GetFormID()) : Rest::Detail::g_sacks.end();
		return it != Rest::Detail::g_sacks.end() ? ActorAlias::ActorOf(it->second.victim) : nullptr;
	}

	RE::TESObjectREFR* SackOf(RE::Actor* a_victim) { return Rest::Detail::SackFor(a_victim); }

	bool IsSack(RE::TESObjectREFR* a_ref)
	{
		auto* base = Rest::Detail::CoreForm("DOMBurlapSack");
		return a_ref && base && a_ref->GetBaseObject() == base;
	}
}
