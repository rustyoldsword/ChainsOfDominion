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

	bool IsDefeated(RE::Actor* a_actor)
	{
		const auto* state = a_actor ? a_actor->AsActorState() : nullptr;
		if (!g_acheron || !state || state->GetLifeState() != RE::ACTOR_LIFE_STATE::kBleedout) {
			return false;
		}
		return a_actor->HasKeyword(g_defeated) || a_actor->GetActorRuntimeData().boolFlags.all(RE::Actor::BOOL_FLAGS::kNoBleedoutRecovery);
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
		return state && (state->GetLifeState() != RE::ACTOR_LIFE_STATE::kAlive || a_actor->IsInRagdollState() ||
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
			if (Registry::In(a_target, "DOMActionTied")) {
				return Captivity::EnslaveTied(a_target);
			}
			return Capture::Try(a_target);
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
