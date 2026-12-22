#include "Struggle.h"

#include "Forms.h"
#include "Settings.h"
#include "Shim.h"
#include "Vm.h"
#include "legacy/Pump.h"
#include "legacy/StruggleSound.h"

namespace CoD::Struggle
{
	namespace
	{
		constexpr const char* kEvent = "COD_StruggleEnd";

		struct Running
		{
			Done                                  done;
			std::chrono::steady_clock::time_point since;
		};

		RE::TESQuest*                            g_quest{ nullptr };  // AEL_Struggle
		RE::BGSKeyword*                          g_npc{ nullptr };    // ActorTypeNPC
		std::mutex                               g_lock;
		std::unordered_map<RE::FormID, Running>  g_running;

		float Difficulty(RE::Actor* a_target, bool a_behind)
		{
			auto*       player = RE::PlayerCharacter::GetSingleton();
			float       d = static_cast<float>(Settings::Num("StruggleBaseDifficulty"));
			const float cap = static_cast<float>(Settings::Num("StruggleLevelCap"));
			const float levels = static_cast<float>(player->GetLevel()) - static_cast<float>(a_target->GetLevel());
			d += std::clamp(levels * static_cast<float>(Settings::Num("StrugglePerLevel")), -cap, cap);
			if (a_behind) {
				d += static_cast<float>(Settings::Num("StruggleFromBehind"));
			}
			if (auto* av = a_target->AsActorValueOwner()) {
				const float max = a_target->GetActorValueMax(RE::ActorValue::kHealth);
				const float now = av->GetActorValue(RE::ActorValue::kHealth);
				if (max > 0.0f) {
					d += static_cast<float>(Settings::Num("StruggleLowHealth")) * (1.0f - std::clamp(now / max, 0.0f, 1.0f));
				}
				d -= (av->GetActorValue(RE::ActorValue::kConfidence) - 2.0f) * static_cast<float>(Settings::Num("StrugglePerConfidence"));
			}
			return std::clamp(d, static_cast<float>(Settings::Num("StruggleMinDifficulty")), static_cast<float>(Settings::Num("StruggleMaxDifficulty")));
		}

		// An NPC that broke free kept running round the player without attacking (proved 19.11): the QTE sheathes its
		// weapon and the weapon comes back "drawn" but unusable. Off, on again 0.2 s later, drawn 0.4 s later.
		void Rearm(RE::Actor* a_victim)
		{
			auto* manager = RE::ActorEquipManager::GetSingleton();
			auto* defaults = RE::BGSDefaultObjectManager::GetSingleton();
			if (!manager || !a_victim) {
				return;
			}
			auto* right = a_victim->GetEquippedObject(false);
			auto* left = a_victim->GetEquippedObject(true);
			auto* rightWeapon = right ? right->As<RE::TESObjectWEAP>() : nullptr;
			auto* leftWeapon = left && left != right ? left->As<RE::TESObjectWEAP>() : nullptr;
			if (!rightWeapon && !leftWeapon) {
				return;
			}
			auto* leftSlot = defaults ? defaults->GetObject<RE::BGSEquipSlot>(RE::DEFAULT_OBJECT::kLeftHandEquip) : nullptr;
			if (rightWeapon) {
				manager->UnequipObject(a_victim, rightWeapon, nullptr, 1, nullptr, false);
			}
			if (leftWeapon) {
				manager->UnequipObject(a_victim, leftWeapon, nullptr, 1, leftSlot, false);
			}
			const auto handle = a_victim->GetHandle();
			auto       step = std::make_shared<int>(0);
			DOMFW::RunEvery(std::chrono::milliseconds(200), [handle, rightWeapon, leftWeapon, leftSlot, step]() {
				auto actor = handle.get();
				if (!actor || Forms::IsDeadState(actor.get())) {
					return false;
				}
				auto* equip = RE::ActorEquipManager::GetSingleton();
				if (++*step == 1) {
					if (rightWeapon) {
						equip->EquipObject(actor.get(), rightWeapon, nullptr, 1, nullptr, false);
					}
					if (leftWeapon) {
						equip->EquipObject(actor.get(), leftWeapon, nullptr, 1, leftSlot, false);
					}
					return true;
				}
				actor->DrawWeaponMagicHands(true);
				logger::info("struggle: {} {:08X} broke free - weapon taken off, put back on and drawn", actor->GetName(), actor->GetFormID());
				return false;
			});
		}

		void Finish(RE::FormID a_id, Result a_result, const char* a_why)
		{
			Done done;
			{
				std::scoped_lock lock(g_lock);
				const auto       it = g_running.find(a_id);
				if (it == g_running.end()) {
					return;
				}
				done = std::move(it->second.done);
				g_running.erase(it);
			}
			const bool escaped = a_result == Result::Escaped;
			auto*      victim = RE::TESForm::LookupByID<RE::Actor>(a_id);
			DOMFW::StruggleSound::Finish(victim, escaped);
			if (victim && escaped && Settings::Bool("StruggleRearmOnEscape")) {
				Rearm(victim);
			}
			// After the struggle's paired animation the player's legs stay bent (toes up, heel in the ground); no
			// animation reset helps, a 3D rebuild does. Rebuilt at once (the end event comes from the Papyrus VM) the
			// bend came back: the QTE mod still plays the player out of the pair after it sends the event. The same
			// rebuild two seconds later fixed it in the owner's game (26.11, CoD 0.1.0). So: on the main thread, 2 s on.
			// Not when the QTE gave no answer: the capture scene follows at once, and a rebuild inside it would break it.
			if (a_result != Result::NotPlayed) {
				auto ticks = std::make_shared<int>(0);
				DOMFW::RunEvery(std::chrono::milliseconds(250), [ticks] {
					if (++*ticks < 8) {
						return true;
					}
					if (auto* player = RE::PlayerCharacter::GetSingleton(); player && player->Get3D()) {
						player->Update3DModel();
						logger::info("struggle: player's 3D rebuilt 2 s after the struggle (bent legs)");
					}
					return false;
				});
			}
			logger::info("struggle: {} {:08X} {} ({})", victim ? victim->GetName() : "?", a_id,
				escaped ? "broke free" : a_result == Result::Overpowered ? "overpowered" : "no struggle", a_why);
			if (done) {
				done(victim, a_result);
			}
		}
	}

	namespace
	{
		// The QTE answers with ModEvent.Send, which only reaches Papyrus registrations: the DOM_Keys shim listens.
		// Registering twice is harmless, so it is done on every game start AND right before each struggle (on a new
		// game the quest's script object may not exist yet when the first call is made).
		void Listen()
		{
			auto*      home = Forms::Home("DOM_Keys");
			const bool ok = home && Vm::CallMethod(home, "DOM_Keys", "RegisterForModEvent", Vm::Callback{}, RE::BSFixedString(kEvent),
									 RE::BSFixedString("OnCODStruggleEnd"));
			if (!ok) {
				logger::warn("struggle: could not register for the QTE's end event - a struggle would only end by its 90 s limit");
			}
		}
	}

	void Define()
	{
		const char* page = "Chains of Dominion";
		const char* sec = "Struggle (QTE)";
		Settings::Define("StruggleEnabled", page, sec, "Conscious victims resist (QTE)", "Needs the mod Flash Games - Struggling QTE", "bool", 1);
		Settings::Define("StruggleBaseDifficulty", page, sec, "Base ease", "QTE scale: higher is easier for you", "float", 85, 0, 100, 1);
		Settings::Define("StrugglePerLevel", page, sec, "Per level of difference", "", "float", 1.5, 0, 20, 0.5);
		Settings::Define("StruggleLevelCap", page, sec, "Level difference cap", "", "float", 10, 0, 100, 1);
		Settings::Define("StruggleFromBehind", page, sec, "Bonus from behind", "", "float", 10, 0, 100, 1);
		Settings::Define("StruggleLowHealth", page, sec, "Bonus as the victim's health runs out", "", "float", 15, 0, 100, 1);
		Settings::Define("StrugglePerConfidence", page, sec, "Per step of the victim's confidence", "", "float", 4, 0, 25, 1);
		Settings::Define("StruggleMinDifficulty", page, sec, "Hardest allowed", "", "float", 25, 0, 100, 1);
		Settings::Define("StruggleMaxDifficulty", page, sec, "Easiest allowed", "", "float", 95, 0, 100, 1);
		Settings::Define("StruggleRearmOnEscape", page, sec, "A victim that breaks free re-draws its weapon", "", "bool", 1);

		Shim::On("DOM_Keys", "OnCODStruggleEnd", [](Shim::Call& a_call) {
			auto* victim = a_call.Arg<RE::TESForm*>(0);
			Ended(victim ? victim->As<RE::Actor>() : nullptr, a_call.Arg<bool>(2));
		});
	}

	void Probe()
	{
		g_quest = RE::TESForm::LookupByEditorID<RE::TESQuest>("AEL_Struggle");
		if (!g_quest) {
			if (auto* data = RE::TESDataHandler::GetSingleton()) {
				g_quest = data->LookupForm<RE::TESQuest>(0x000800, "AcheronExtensionLibrary.esp"sv);
			}
		}
		g_npc = RE::TESForm::LookupByID<RE::BGSKeyword>(0x00013794);
		logger::info("struggle: Struggling QTE {}", g_quest ? "found" : "not installed - captures have no struggle");
	}

	bool Available() { return g_quest != nullptr && Settings::Bool("StruggleEnabled"); }

	void OnGame()
	{
		{
			std::scoped_lock lock(g_lock);
			g_running.clear();
		}
		DOMFW::StruggleSound::Reset();
		if (!g_quest) {
			return;
		}
		Listen();
	}

	bool Begin(RE::Actor* a_victim, bool a_behind, Done a_done)
	{
		auto* player = RE::PlayerCharacter::GetSingleton();
		if (!Available() || !a_victim || !player || a_victim->IsPlayerRef() || (g_npc && !a_victim->HasKeyword(g_npc))) {
			return false;
		}
		const auto  id = a_victim->GetFormID();
		const float difficulty = Difficulty(a_victim, a_behind);
		{
			std::scoped_lock lock(g_lock);
			g_running[id] = { std::move(a_done), std::chrono::steady_clock::now() };
		}
		Listen();
		RE::Actor* aggressor = player;
		RE::Actor* victim = a_victim;
		const bool ok = Vm::CallMethod(g_quest, "AELStruggle", "MakeStruggle",
			Vm::OnResult([id](RE::BSScript::Variable a_result) {
				if (!(a_result.IsBool() && a_result.GetBool())) {
					// the QTE could not start (no free slot, actor busy): no struggle was played - the capture goes on as one
					// without the QTE (with its scene), not as a won struggle (audit 17)
					SKSE::GetTaskInterface()->AddTask([id] { Finish(id, Result::NotPlayed, "the QTE did not start"); });
				}
			}),
			std::move(aggressor), std::move(victim), RE::BSFixedString(kEvent), static_cast<float>(difficulty), 0.0f);
		logger::info("struggle: {} {:08X} resists - QTE ease {:.0f} (level {} vs {}, from behind {}){}", a_victim->GetName(), id, difficulty,
			a_victim->GetLevel(), player->GetLevel(), a_behind, ok ? "" : " - FAILED to call the QTE");
		if (!ok) {
			std::scoped_lock lock(g_lock);
			g_running.erase(id);
			return false;
		}
		DOMFW::StruggleSound::Start(a_victim);
		// safety: a QTE that never reports back must not hold the capture for ever
		DOMFW::RunEvery(std::chrono::seconds(1), [id] {
			bool expired = false;
			{
				std::scoped_lock lock(g_lock);
				const auto       it = g_running.find(id);
				if (it == g_running.end()) {
					return false;
				}
				expired = std::chrono::steady_clock::now() - it->second.since > std::chrono::seconds(90);
			}
			if (expired) {
				// no answer decides nothing: DoM took the victim once isOverwhelmed said so (K 10664 -> 10728), the QTE is
				// ours on top of that roll - so the capture goes on as DoM's (scene, then capture), as when it did not start
				Finish(id, Result::NotPlayed, "no answer from the QTE in 90 s");
				return false;
			}
			return true;
		});
		return true;
	}

	void Ended(RE::Actor* a_victim, bool a_escaped)
	{
		if (a_victim) {
			Finish(a_victim->GetFormID(), a_escaped ? Result::Escaped : Result::Overpowered, "QTE");
		}
	}

	bool Running()
	{
		std::scoped_lock lock(g_lock);
		return !g_running.empty();
	}
}
