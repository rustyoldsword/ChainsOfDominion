#include "Knockout.h"

#include "Capture.h"
#include "Captivity.h"
#include "Forms.h"
#include "Registry.h"
#include "legacy/Pump.h"
#include "Vm.h"
#include "legacy/AcheronBridge.h"
#include "legacy/BaboBridge.h"
#include "legacy/SlhhBridge.h"

namespace CoD::Knockout
{
	namespace
	{
		using WakeFn = bool (*)(RE::Actor*);

		HMODULE         g_kox{ nullptr };
		WakeFn          g_wake{ nullptr };
		RE::BGSKeyword* g_defeated{ nullptr };  // Acheron.esm
		bool            g_acheron{ false };
	}

	void Probe()
	{
		g_kox = GetModuleHandleW(L"KnockoutExtensions.dll");
		g_wake = g_kox ? reinterpret_cast<WakeFn>(GetProcAddress(g_kox, "KOX_WakeUp")) : nullptr;
		auto* data = RE::TESDataHandler::GetSingleton();
		g_defeated = data ? data->LookupForm<RE::BGSKeyword>(0x000801, "Acheron.esm"sv) : nullptr;
		g_acheron = g_defeated != nullptr;
		logger::info("knockout: Knockout Extensions {}, Acheron {}", g_kox ? (g_wake ? "found" : "found WITHOUT its wake-up export") : "not installed",
			g_acheron ? "found" : "not installed");
	}

	// Acheron's own test (its AcheronInteraction perk shows the Hunter's Pride panel on it): the AcheronDefeated keyword on
	// a living actor. Acheron never sets the bleedout life state (it plays BleedoutStart and sets kNoBleedoutRecovery), so
	// the old "life state == bleedout" test missed a defeat: the key took the actor and the panel stayed (18.12, proven
	// on a spawn: Acheron.IsDefeated true, keyword true, IsBleedingOut false)
	bool IsDefeated(RE::Actor* a_actor)
	{
		return g_acheron && a_actor && !Forms::IsDeadState(a_actor) && a_actor->HasKeyword(g_defeated);
	}

	bool IsKnockedOut(RE::Actor* a_actor)
	{
		const auto* state = a_actor ? a_actor->AsActorState() : nullptr;
		return g_kox && state && state->GetLifeState() == RE::ACTOR_LIFE_STATE::kUnconcious;
	}

	std::int32_t Wake(RE::Actor* a_actor)
	{
		if (!a_actor) {
			return 0;
		}
		if (IsDefeated(a_actor)) {
			const bool ok = DOMFW::Acheron::Rescue(a_actor);  // stays pacified; released a minute later
			logger::info("knockout: {} {:08X} defeated by Acheron - rescued{}", a_actor->GetDisplayFullName(), a_actor->GetFormID(), ok ? "" : " FAILED");
			return ok ? 1 : -1;
		}
		if (!IsKnockedOut(a_actor)) {
			return 0;  // awake, or unconscious the vanilla way: handled as before
		}
		if (!g_wake || !g_wake(a_actor)) {
			logger::warn("knockout: {:08X} is knocked out and could not be woken ({}) - left alone", a_actor->GetFormID(),
				g_wake ? "Knockout Extensions refused" : "KnockoutExtensions.dll has no KOX_WakeUp");
			return -1;
		}
		logger::info("knockout: {} {:08X} woken by Knockout Extensions", a_actor->GetDisplayFullName(), a_actor->GetFormID());
		return 1;
	}

	bool IsGettingUp(RE::Actor* a_actor)
	{
		const auto* state = a_actor ? a_actor->AsActorState() : nullptr;
		// Acheron's rescue is a queued Papyrus call: until it has run the actor is still Acheron's (keyword, panel)
		return state && (IsDefeated(a_actor) || state->GetLifeState() != RE::ACTOR_LIFE_STATE::kAlive || a_actor->IsInRagdollState() ||
							state->actorState1.knockState != RE::KNOCK_STATE_ENUM::kNormal);
	}

	bool Choose(RE::Actor* a_target, Choice a_choice)
	{
		if (!a_target) {
			return false;
		}
		// enslave / tie up / sack take the victim over; while BaboDialogue or SLHH owns the player the two would run on
		// top of each other, so the choice is refused (waking up and hiring stay available)
		if (a_choice == Choice::Enslave || a_choice == Choice::TieUp || a_choice == Choice::Sack) {
			const char* why = Babo::BusyReason();
			if (!why) {
				why = Slhh::BusyReason();
			}
			if (why) {
				logger::info("knockout menu: choice {} refused - {}", static_cast<int>(a_choice), why);
				Notify("Not now - another scene is running");
				return false;
			}
		}
		logger::info("knockout menu: choice {} on {} {:08X}", static_cast<int>(a_choice), a_target->GetDisplayFullName(), a_target->GetFormID());
		switch (a_choice) {
		case Choice::Enslave:
			// one of our own slaves defeated again (by soldiers, by a punishment blow): she is helped up, not refused and
			// left in the defeat (18.12)
			if (Registry::IsCaptive(a_target)) {
				if (IsDefeated(a_target)) {
					Wake(a_target);
					Notify(std::string(a_target->GetDisplayFullName()) + " is already your slave - you help them up");
					return true;
				}
				Notify("Can not abduct a slave or slaver");
				return false;
			}
			if (Registry::In(a_target, "DOMActionTied")) {
				return Captivity::EnslaveTied(a_target);
			}
			if (IsDefeated(a_target)) {
				// one owner (18.12): Acheron hands the victim over first (RescueActor, still pacified, its panel gone),
				// then the capture scene plays on an actor nobody else holds. Until then the floor scene played on
				// Acheron's victim, held by its package and bleedout idle
				if (!Capture::Refusal(a_target, true).empty()) {
					return Capture::TryFromDefeatMenu(a_target);  // says why, takes nothing
				}
				Wake(a_target);
				const auto id = a_target->GetFormID();
				auto       waited = std::make_shared<int>(0);
				// R8: RunEvery drops this wait once a save is loaded - Acheron's victim of the old game is not taken
				DOMFW::RunEvery(100ms, [id, waited] {
					auto* actor = RE::TESForm::LookupByID<RE::Actor>(id);
					if (!actor || Forms::IsDeadState(actor)) {
						return false;
					}
					if (IsDefeated(actor) && ++*waited < 50) {
						return true;
					}
					if (IsDefeated(actor)) {
						Notify(std::string(actor->GetDisplayFullName()) + " is still down - try again");
						logger::info("knockout menu: {:08X} not handed over by Acheron in 5 s - not taken", id);
					} else {
						Capture::TryFromDefeatMenu(actor);
					}
					return false;
				});
				return true;
			}
			return Capture::TryFromDefeatMenu(a_target);
		case Choice::TieUp: {
			// handed back by its own mod first (as the old framework did); the ropes go on once the NPC is up again
			const auto woken = Wake(a_target);
			if (woken < 0) {
				Notify(std::string(a_target->GetDisplayFullName()) + " is still down - wake them up first");
				return false;
			}
			if (woken == 0) {
				Captivity::TieStranger(a_target, true);
				return true;
			}
			const auto id = a_target->GetFormID();
			auto       waited = std::make_shared<int>(0);
			DOMFW::RunEvery(250ms, [id, waited] {
				auto* actor = RE::TESForm::LookupByID<RE::Actor>(id);
				if (!actor || Forms::IsDeadState(actor)) {
					return false;
				}
				if (IsGettingUp(actor) && ++*waited < 40) {
					return true;
				}
				if (IsGettingUp(actor)) {
					Notify(std::string(actor->GetDisplayFullName()) + " is still down - wake them up first");
					logger::info("knockout menu: {:08X} did not get up in 10 s - not tied", id);
				} else {
					Captivity::TieStranger(actor, true);
				}
				return false;
			});
			return true;
		}
		case Choice::WakeUp:
			return Wake(a_target) >= 0;
		case Choice::Sack:
			Notify("The burlap sack is not part of this build yet");
			return false;
		case Choice::Hire:
			Notify("Hiring thugs is not part of this build yet");
			return false;
		}
		return false;
	}
}
