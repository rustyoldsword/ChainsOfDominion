#include "ActorInternal.h"
#include "RestInternal.h"

#include "Devices.h"
#include "Forms.h"
#include "Items.h"
#include "Vm.h"

// The leashes of DOM_Actor:
//  - the legacy leash point of the magic leash (A 17865 leash_point, 17882 OnLeashPointChanged, 17890 OnLeashEffect;
//    DOMMagicLeashToEffect / DOMMagicLeashToExplosion: pick the leash point, DOMMagicLeashEffect: keep the slave within
//    300 of it, DOMLeashPointScript: the point removes itself when nobody uses it). Paradise Halls slaves have their own
//    leash points in PAH (PAHActorAlias): not served here - DoM's PAH branch needs PAH's alias script (Pah.h).
//  - the Leash Framework leash (A 6431 EnterLeashed, 6467 IsLeashed, 6477 CheckLeashed, 6503 ExitLeashed, 6527
//    ExitLeasher), reached by Papyrus calls by name, only when Leash.esm / Leash.esp is loaded (DOM_Core 1506).
namespace CoD::Rest::Detail
{
	using namespace CoD::ActorAlias;

	namespace
	{
		std::unordered_map<RE::FormID, RE::FormID> g_points;  // slave -> her leash point (a placed DOMLeashPoint)

		struct Watch  // a running DOMMagicLeashEffect
		{
			RE::FormID                            slave{ 0 };
			std::chrono::steady_clock::time_point next{};
		};
		std::vector<Watch> g_watches;

		RE::TESObjectREFR* Ref(RE::FormID a_id) { return a_id ? RE::TESForm::LookupByID<RE::TESObjectREFR>(a_id) : nullptr; }

		bool HasLeashFramework()  // DOM_Core 1506: DOM_HasLeash
		{
			auto* data = RE::TESDataHandler::GetSingleton();
			return data && (data->LookupModByName("Leash.esm") || data->LookupModByName("Leash.esp"));
		}

		bool PointInUse(RE::FormID a_point)  // DOM_Core 10615 LeashPointInUse
		{
			return std::ranges::any_of(g_points, [a_point](const auto& p) { return p.second == a_point; });
		}

		void RemovePoint(RE::FormID a_point)  // DOMLeashPointScript.Remove: Disable, Wait(4.0), Delete
		{
			if (auto* ref = Ref(a_point)) {
				ref->Disable();
				Rest::After(4.0f, [a_point] {
					if (auto* r = Ref(a_point)) {
						r->SetDelete(true);
					}
				});
			}
		}

		// A 17903 WaitAtLeashPoint (wait_at_leash_point, A 18718: the target alias on the point, DOMActionWaiting 6)
		void WaitAtPoint(RE::Actor* a_slave)
		{
			auto* point = Leash::PointOf(a_slave);
			if (!point || !CanMove(a_slave)) {
				return;
			}
			EnterWait(a_slave);
			ForceTarget(a_slave, point);
		}

		RE::Actor* PahOrDomSlave(RE::Actor* a_target)
		{
			auto* player = Player();
			return a_target && a_target != player && IsCaptive(a_target) ? a_target : nullptr;
		}

		// DOMMagicLeashToEffect / DOMMagicLeashToExplosion (OnEffectStart + OnUpdate after 0.2 s)
		void LeashTo(RE::Actor* a_target)
		{
			auto* slave = PahOrDomSlave(a_target);
			if (!slave) {
				return;
			}
			const auto id = slave->GetFormID();
			Rest::After(0.2f, [id] {
				auto* s = ActorOf(id);
				if (!s) {
					return;
				}
				// DoM bug, fixed: OnEffectStart set DOM01.clearing_leash_point = true every time and nothing set it back
				// (DOMMagicLeashToEffect 31, DOM_Core 10600), so the spell only ever cleared the point and
				// SetNewLeashPoint could never run - the leash point was set by nothing. Here the spell toggles: a slave
				// with a point loses it, a slave without one gets the nearest leash point within 300.
				if (Leash::PointOf(s)) {
					const auto old = g_points[id];
					g_points.erase(id);
					if (!PointInUse(old)) {
						RemovePoint(old);
					}
					logger::info("leash: {} {:08X} leash point cleared", ActorName(s), id);
					return;
				}
				auto*              base = Forms::Find("DOMLeashPoint");
				RE::TESObjectREFR* best = nullptr;
				float              bestDist = 300.0f;
				if (auto* tes = RE::TES::GetSingleton(); tes && base) {  // Game.FindClosestReferenceOfTypeFromRef(DOMLeashPoint, slave, 300)
					tes->ForEachReferenceInRange(s, 300.0f, [&](RE::TESObjectREFR* a_ref) {
						if (a_ref && a_ref->GetBaseObject() == base && !a_ref->IsDisabled()) {
							const float d = a_ref->GetPosition().GetDistance(s->GetPosition());
							if (d <= bestDist) {
								bestDist = d;
								best = a_ref;
							}
						}
						return RE::BSContainer::ForEachResult::kContinue;
					});
				}
				Leash::SetPoint(s, best);
				logger::info("leash: {} {:08X} leash point {}", ActorName(s), id, best ? std::format("{:08X}", best->GetFormID()) : std::string("none within 300"));
			});
		}

		void Push(RE::Actor* a_slave, RE::TESObjectREFR* a_point)  // DOMMagicLeashEffect HandleSlaveOutOfRange
		{
			if (auto* sound = Forms::PropAs<RE::SpellItem>("DOMMagicLeashEffect", "LeashSoundSpell")) {  // PlayLinkFX
				Vm::CallNative(sound, "Cast", Vm::Callback{}, static_cast<RE::TESObjectREFR*>(a_point), static_cast<RE::TESObjectREFR*>(a_slave));
			}
			if (auto* fx = Forms::PropAs<RE::TESBoundObject>("DOMMagicLeashEffect", "LeashFieldExplosion")) {  // PlayLeashFieldFX
				a_slave->PlaceObjectAtMe(fx, false);
			}
			const auto  d = a_slave->GetPosition() - a_point->GetPosition();
			const float heading = std::atan2(-d.x, -d.y);  // towards the point
			float       off = heading - a_slave->GetAngleZ();
			while (off > RE::NI_PI) {
				off -= 2.0f * RE::NI_PI;
			}
			while (off < -RE::NI_PI) {
				off += 2.0f * RE::NI_PI;
			}
			if (std::abs(off) >= RE::NI_HALF_PI) {  // RepelByStagger (the point behind her)
				if (auto* stagger = Forms::PropAs<RE::SpellItem>("DOMMagicLeashEffect", "LeashStaggerSpell")) {
					Vm::CallNative(stagger, "Cast", Vm::Callback{}, static_cast<RE::TESObjectREFR*>(a_slave), static_cast<RE::TESObjectREFR*>(nullptr));
				}
			} else {  // RepelByLaunch: pushed back towards the point
				const float div = std::max(std::abs(d.x), std::abs(d.y));
				if (div > 0.0f) {
					Pap(a_slave, "PushActorAway", static_cast<RE::TESObjectREFR*>(a_slave), 0.0f);
					Pap(a_slave, "ApplyHavokImpulse", -d.x / div, -d.y / div, 0.0f, 300.0f);
				}
			}
			WaitAtPoint(a_slave);  // OnLeashEffect
		}
	}

	void TickLeash()
	{
		if (g_watches.empty()) {
			return;
		}
		const auto now = std::chrono::steady_clock::now();
		for (auto& w : g_watches) {
			if (now < w.next) {
				continue;
			}
			w.next = now + std::chrono::milliseconds(500);  // update_timer 0.5
			auto* s = ActorOf(w.slave);
			auto* point = s ? Leash::PointOf(s) : nullptr;
			if (!point || !s->Is3DLoaded()) {
				continue;
			}
			if (s->GetPosition().GetDistance(point->GetPosition()) > 300.0f) {  // leash_distance
				Push(s, point);
				w.next = now + std::chrono::seconds(3);  // refire_timer 3.0
			}
		}
	}

	void DefineLeash()
	{
		const auto A = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Actor", a_fn, std::move(a_handler)); };
		A("get:leash_point", [](C& c) { c.Return(Leash::PointOf(c.SelfActor())); });
		A("set:leash_point", [](C& c) { Leash::SetPoint(c.SelfActor(), c.Arg<RE::TESObjectREFR*>(0)); });
		A("EnterLeashed", [](C& c) { Leash::Attach(c.SelfActor(), c.Arg<RE::Actor*>(0)); });
		A("ExitLeashed", [](C& c) { Leash::Detach(c.SelfActor()); });
		A("ExitLeasher", [](C& c) {  // A 6527: the actor holds leashes of her own (a trainer)
			if (auto* a = c.SelfActor(); a && HasLeashFramework()) {
				Vm::CallStatic("LeashFramework", "UnleashAll", Vm::Callback{}, a);
			}
		});
		A("CheckLeashed", [](C& c) {  // A 6477: a leashed slave without holder who walks again is re-attached to who she follows
			auto* a = c.SelfActor();
			if (!IsCaptive(a) || !HasLeashFramework() || !Registry::In(a, "DOMIsLeashed")) {
				return;
			}
			const auto st = StateOf(a);
			RE::Actor* holder = nullptr;
			if (st == State::FollowTrainer) {
				holder = Trainer(a);
			} else if (st == State::None && Registry::In(a, "DOMActionFollowing")) {
				holder = Player();
			}
			if (st == State::Travel) {
				Vm::CallStatic("LeashFramework", "DisconnectLeash", Vm::Callback{}, static_cast<RE::Actor*>(nullptr), a);
			} else if (holder) {
				const auto id = a->GetFormID(), hid = holder->GetFormID();
				Vm::CallStatic("LeashFramework", "GetLeashHolder", Vm::OnResult([id, hid](RE::BSScript::Variable a_result) {
					if (!a_result.Unpack<RE::Actor*>()) {
						Leash::Attach(ActorOf(id), ActorOf(hid));
					}
				}), a);
			}
		});

		// the magic leash effects (ActiveMagicEffect natives; SelfActor = the effect's target)
		Shim::On("DOMMagicLeashToEffect", "OnEffectStart", [](C& c) { LeashTo(c.Arg<RE::Actor*>(0)); });
		Shim::On("DOMMagicLeashToExplosion", "OnEffectStart", [](C& c) { LeashTo(c.Arg<RE::Actor*>(0)); });
		// the delayed step of OnEffectStart (LeashTo above): the point is set or cleared there
		Shim::Quiet("DOMMagicLeashToEffect", "OnUpdate");
		Shim::Quiet("DOMMagicLeashToExplosion", "OnUpdate");
		Shim::On("DOMMagicLeashToEffect", "ClearCurrentLeashPoint", [](C& c) { Leash::SetPoint(c.SelfActor(), nullptr); });
		Shim::On("DOMMagicLeashToExplosion", "ClearCurrentLeashPoint", [](C& c) { Leash::SetPoint(c.SelfActor(), nullptr); });
		Shim::On("DOMMagicLeashToEffect", "SetNewLeashPoint", [](C& c) { LeashTo(c.SelfActor()); });
		Shim::On("DOMMagicLeashToExplosion", "SetNewLeashPoint", [](C& c) { LeashTo(c.SelfActor()); });
		Shim::On("DOMMagicLeashEffect", "OnEffectStart", [](C& c) {
			auto* slave = PahOrDomSlave(c.Arg<RE::Actor*>(0));
			if (slave && Leash::PointOf(slave)) {
				g_watches.push_back({ slave->GetFormID(), std::chrono::steady_clock::now() + std::chrono::milliseconds(500) });
			}
		});
		Shim::On("DOMMagicLeashEffect", "OnEffectFinish", [](C& c) {
			const auto id = c.Arg<RE::Actor*>(0) ? c.Arg<RE::Actor*>(0)->GetFormID() : 0;
			std::erase_if(g_watches, [id](const Watch& w) { return w.slave == id; });
		});
		Shim::Quiet("DOMMagicLeashEffect", "OnUpdate");  // TickLeash runs the effect's updates
		Shim::On("DOMMagicLeashEffect", "HandleSlaveOutOfRange", [](C& c) {
			auto* s = c.SelfActor();
			if (auto* p = c.Arg<RE::TESObjectREFR*>(0); s && p) {
				Push(s, p);
			}
		});
		Shim::On("DOMMagicLeashEffect", "PlayLeashFieldFX", [](C& c) {
			if (auto* fx = Forms::PropAs<RE::TESBoundObject>("DOMMagicLeashEffect", "LeashFieldExplosion"); fx && c.SelfActor()) {
				c.SelfActor()->PlaceObjectAtMe(fx, false);
			}
		});
		Shim::On("DOMMagicLeashEffect", "PlayLinkFX", [](C& c) {
			auto* sound = Forms::PropAs<RE::SpellItem>("DOMMagicLeashEffect", "LeashSoundSpell");
			if (auto* p = c.Arg<RE::TESObjectREFR*>(1); sound && p && c.SelfActor()) {
				Vm::CallNative(sound, "Cast", Vm::Callback{}, p, static_cast<RE::TESObjectREFR*>(c.SelfActor()));
			}
		});
		Shim::On("DOMMagicLeashEffect", "RepelByStagger", [](C& c) {
			if (auto* stagger = Forms::PropAs<RE::SpellItem>("DOMMagicLeashEffect", "LeashStaggerSpell"); stagger && c.SelfActor()) {
				Vm::CallNative(stagger, "Cast", Vm::Callback{}, static_cast<RE::TESObjectREFR*>(c.SelfActor()), static_cast<RE::TESObjectREFR*>(nullptr));
			}
		});
		Shim::On("DOMMagicLeashEffect", "RepelByLaunch", [](C& c) {
			if (auto* s = c.SelfActor(); s && c.Arg<RE::TESObjectREFR*>(0)) {
				Push(s, c.Arg<RE::TESObjectREFR*>(0));
			}
		});

		// DOMLeashPointScript: OnLoad -> 0.5 s later the point removes itself when no slave uses it
		Shim::On("DOMLeashPointScript", "OnLoad", [](C& c) {
			auto* ref = c.Self<RE::TESObjectREFR*>();
			if (!ref) {
				return;
			}
			const auto id = ref->GetFormID();
			Rest::After(0.5f, [id] {
				if (!PointInUse(id)) {
					RemovePoint(id);
				}
			});
		});
		Shim::Quiet("DOMLeashPointScript", "OnUpdate");  // the delayed step of OnLoad above
		Shim::On("DOMLeashPointScript", "ClearAndRemove", [](C& c) {  // DOM_Core 10627 ClearLeashPoint, then Remove
			if (auto* ref = c.Self<RE::TESObjectREFR*>()) {
				const auto id = ref->GetFormID();
				std::erase_if(g_points, [id](const auto& p) { return p.second == id; });
				RemovePoint(id);
			}
		});
		Shim::On("DOMLeashPointScript", "Remove", [](C& c) {
			if (auto* ref = c.Self<RE::TESObjectREFR*>()) {
				RemovePoint(ref->GetFormID());
			}
		});
	}

	void SaveLeash(Writer& w)
	{
		w(static_cast<std::uint32_t>(g_points.size()));
		for (const auto& [slave, point] : g_points) {
			w(slave);
			w(point);
		}
	}

	bool LoadLeash(Reader& r)
	{
		std::uint32_t n = 0;
		r(n);
		for (std::uint32_t i = 0; r.ok && i < n && i < 1024; ++i) {
			RE::FormID slave = 0, point = 0;
			r(slave);
			r(point);
			slave = r.Id(slave);
			point = r.Id(point);
			if (r.ok && slave && point) {
				g_points[slave] = point;
			}
		}
		return r.ok;
	}

	void RevertLeash()
	{
		g_points.clear();
		g_watches.clear();
	}
}

namespace CoD::Leash
{
	using namespace CoD::ActorAlias;
	using Rest::Detail::g_points;

	RE::TESObjectREFR* PointOf(RE::Actor* a_slave)
	{
		const auto it = a_slave ? g_points.find(a_slave->GetFormID()) : g_points.end();
		return it != g_points.end() ? Rest::Detail::Ref(it->second) : nullptr;
	}

	void SetPoint(RE::Actor* a_slave, RE::TESObjectREFR* a_point)  // A 17869
	{
		if (!a_slave) {
			return;
		}
		const auto       id = a_slave->GetFormID();
		const RE::FormID now = a_point ? a_point->GetFormID() : 0;
		const auto       it = g_points.find(id);
		const RE::FormID old = it != g_points.end() ? it->second : 0;
		if (old == now) {
			return;
		}
		now ? void(g_points[id] = now) : void(g_points.erase(id));
		if (old && !Rest::Detail::PointInUse(old)) {
			Rest::Detail::RemovePoint(old);
		}
		// A 17882 OnLeashPointChanged: is_leashed = has_leash (the sheet flag follows what she wears)
		if (IsCaptive(a_slave)) {
			Devices::WornLeash(a_slave) ? Registry::SetRank(a_slave, "DOMIsLeashed", 1) : Registry::Remove(a_slave, "DOMIsLeashed");
		}
	}

	bool Attach(RE::Actor* a_slave, RE::Actor* a_holder)  // A 6431 EnterLeashed
	{
		if (!a_slave || !a_holder || !IsCaptive(a_slave) || !Rest::Detail::HasLeashFramework()) {
			return false;
		}
		auto* leash = Forms::Find("DOMLeashNeckChain");  // DOM_ZAZ.GetLeashedCollar (Z 1659)
		if (auto* collar = Devices::EquippedCollar(a_slave); collar && collar != leash) {
			Gear::UnequipTight(a_slave, collar);
		}
		if (auto* obj = leash ? leash->As<RE::TESBoundObject>() : nullptr) {
			if (Gear::Count(a_slave, obj) <= 0) {
				a_slave->AddObjectToContainer(obj, nullptr, 1, nullptr);
			}
			Gear::EquipTight(a_slave, obj);
		}
		const auto id = a_slave->GetFormID();
		// LeashFramework.ApplyLeash(holder, slave, target bone, leash bone, 50, 300, true); a holder that is not the
		// current one takes over (DisconnectLeash first, A 6435)
		Vm::CallStatic("LeashFramework", "DisconnectLeash", Vm::Callback{}, static_cast<RE::Actor*>(nullptr), a_slave);
		Vm::CallStatic("LeashFramework", "ApplyLeash", Vm::OnResult([id](RE::BSScript::Variable a_ok) {
			auto* s = ActorOf(id);
			if (!s) {
				return;
			}
			if (a_ok.IsBool() && a_ok.GetBool()) {
				Registry::SetRank(s, "DOMIsLeashed", 1);
				EnterFollowPlayer(s);
				Notify(s, std::string(s->GetDisplayFullName()) + " is now leashed");
				logger::info("leash: {} {:08X} leashed (Leash Framework)", s->GetDisplayFullName(), id);
			} else {
				logger::info("leash: {} {:08X} - Leash Framework could not attach the leash", s->GetDisplayFullName(), id);
			}
		}), a_holder, a_slave, RE::BSFixedString("NPC Neck [Neck]"), RE::BSFixedString("Leash1"), 50.0f, 300.0f, true);
		return true;
	}

	void Detach(RE::Actor* a_slave)  // A 6503 ExitLeashed (the slaves she led themselves are not re-leashed: DOM_Keys.DOMDoLeash)
	{
		if (!a_slave || !Rest::Detail::HasLeashFramework()) {
			return;
		}
		Vm::CallStatic("LeashFramework", "UnleashAll", Vm::Callback{}, a_slave);
		Vm::CallStatic("LeashFramework", "DisconnectLeash", Vm::Callback{}, static_cast<RE::Actor*>(nullptr), a_slave);
		Registry::Remove(a_slave, "DOMIsLeashed");
		logger::info("leash: {} {:08X} unleashed", a_slave->GetDisplayFullName(), a_slave->GetFormID());
	}
}
