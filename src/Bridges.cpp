#include "Bridges.h"

#include "Captivity.h"
#include "Forms.h"
#include "Registry.h"
#include "Settings.h"
#include "Shim.h"
#include "legacy/AcheronBridge.h"
#include "legacy/Ragdoll.h"
#include "legacy/TargetLock.h"
#include "legacy/Tears.h"

#include <random>

namespace CoD::Bridges
{
	namespace
	{
		// ---- Amputee: Amputator Framework's gait faction says the actor crawls ------------------------------------
		RE::TESFaction* g_gait{ nullptr };    // Amputator.esm _AMP_GaitFact
		RE::TESFaction* g_sexlab{ nullptr };  // SexLab.esm SexLabAnimatingFaction
		RE::TESFaction* g_ostim{ nullptr };   // OStim.esp actor faction
		std::mutex                                   g_logLock;
		std::set<std::pair<RE::FormID, std::string>> g_logged;

		bool Crawls(RE::Actor* a_actor)
		{
			return g_gait && Forms::FactionRank(a_actor, g_gait).value_or(0) > 0;
		}

		// events that get a crawling actor OUT of something (never blocked)
		bool AlwaysAllowed(std::string_view a_event)
		{
			static constexpr std::string_view allow[] = { "idleforcedefaultstate", "exitchairfront", "exitbed", "idlestop", "idlestopinstant", "offsetstop" };
			const auto e = Lower(a_event);
			return std::ranges::find(allow, e) != std::end(allow);
		}

		bool AnimationAllowed(RE::Actor* a_actor, std::string_view a_event)
		{
			if (!Settings::Bool("AmputeeNoStanding") || !a_actor || !Crawls(a_actor) || AlwaysAllowed(a_event)) {
				return true;
			}
			if ((g_sexlab && Forms::InFaction(a_actor, g_sexlab)) || (g_ostim && Forms::InFaction(a_actor, g_ostim))) {
				return true;  // a scene owns the actor
			}
			std::scoped_lock lock(g_logLock);
			if (g_logged.emplace(a_actor->GetFormID(), std::string(a_event)).second) {
				logger::info("amputee: {} {:08X} crawls (gait {}) - '{}' not played", a_actor->GetDisplayFullName(), a_actor->GetFormID(),
					Forms::FactionRank(a_actor, g_gait).value_or(0), a_event);
			}
			return false;
		}

		// ---- Tears: DOM_Actor.TryApplyTears (15726) and friends -----------------------------------------------------
		std::mt19937 g_rng{ std::random_device{}() };

		float Roll() { return std::uniform_real_distribution<float>(0.0f, 1.0f)(g_rng); }

		void ApplyTears(RE::Actor* a_actor)
		{
			if (!a_actor || !DOMFW::Tears::Available()) {
				return;
			}
			auto* npc = Forms::Get<RE::BGSKeyword>("ActorTypeNPC");
			if (npc && !a_actor->HasKeyword(npc)) {
				return;  // animals and creatures do not cry
			}
			if (a_actor->IsPlayerRef() && !Settings::Bool("playerApplyTears")) {
				return;
			}
			auto*      base = a_actor->GetActorBase();
			const bool female = base && base->GetSex() == RE::SEX::kFemale;
			const bool tears = Settings::Bool(female ? "TearsFToggle" : "TearsMToggle");
			const bool mascara = Settings::Bool(female ? "MascaraFToggle" : "MascaraMToggle");
			if (!tears && !mascara) {
				return;
			}
			// levels 1 and 2 are plain tears; the third is the mascara level when mascara is allowed
			const auto level = DOMFW::Tears::Level(a_actor);
			if (level < 2 && !tears) {
				return;
			}
			if (DOMFW::Tears::Raise(a_actor, level == 2 && mascara)) {
				Registry::SetRank(a_actor, "DOMTobeComfortedFaction", 0);
			}
		}
	}

	void Define()
	{
		const char* page = "Chains of Dominion";
		Settings::Define("RagdollEnabled", page, "Death of a held NPC", "Calm death of tied and posed NPCs", "", "bool", 1);
		Settings::Define("RagdollUnbindTied", page, "Death of a held NPC", "Unbind a tied corpse from its pose marker", "", "bool", 1);
		Settings::Define("RagdollResetTiedIdle", page, "Death of a held NPC", "A tied NPC leaves the tie pose at death", "", "bool", 1);
		Settings::Define("RagdollCorpseLayer", page, "Death of a held NPC", "Move a held corpse to the corpse collision layer",
			"Without it a tied corpse can fall through the ground", "bool", 1);
		Settings::Define("RagdollCalm", page, "Death of a held NPC", "Also limit the speed of the dying body",
			"Off: the body is only watched and its motion written to the log", "bool", 0);
		Settings::Define("AmputeeNoStanding", page, "Amputees", "Crawling amputees are not stood up", "Needs Amputator Framework", "bool", 1);
		Settings::Define("AcheronMenuOptions", page, "Acheron", "Hunter's Pride menu options", "Enslave, tie up, prosthetics, regrow, cut", "bool", 1);
		Settings::Define("AcheronCaptureMode", page, "Acheron", "Hunter's Pride is a capture mode",
			"While Hunter's Pride is on every lethal hit of yours defeats instead of killing", "bool", 1);

		// tears (DOM_Actor / DOM_Mind): the levels live in the Tears module, Lacrima cries them
		Shim::On("DOM_Actor", "TryApplyTears", [](Shim::Call& a_call) { ApplyTears(a_call.SelfActor()); });
		Shim::On("DOM_Mind", "MakeCry", [](Shim::Call& a_call) { ApplyTears(a_call.SelfActor()); });
		Shim::On("DOM_Actor", "TryRemoveTears", [](Shim::Call& a_call) {
			if (auto* actor = a_call.SelfActor()) {
				DOMFW::Tears::Lower(actor, a_call.Arg<std::int32_t>(0));
			}
		});
		Shim::On("DOM_Mind", "TryRemoveTears", [](Shim::Call& a_call) {  // DOM_Mind:5787 - one time in five
			if (auto* actor = a_call.SelfActor(); actor && Roll() < 0.2f) {
				DOMFW::Tears::Lower(actor, a_call.Arg<std::int32_t>(0));
			}
		});
		Shim::On("DOM_Actor", "TryRemoveMascaraTears", [](Shim::Call& a_call) {
			if (auto* actor = a_call.SelfActor(); actor && DOMFW::Tears::Level(actor) >= 3) {
				DOMFW::Tears::Lower(actor, 1);
			}
		});
		Shim::On("DOM_Actor", "hasTears", [](Shim::Call& a_call) { a_call.Return(DOMFW::Tears::Level(a_call.SelfActor()) > 0); });
		Shim::On("DOM_Actor", "ResetTears", [](Shim::Call&) {});  // re-paints tattoos; nothing to redo for cried tears

		// Acheron tells the registered quest script which Hunter's Pride option was picked
		Shim::On("DOM_Keys", "OnHunterPrideSelect", [](Shim::Call& a_call) { DOMFW::Acheron::Select(a_call.Arg<std::int32_t>(0), a_call.Arg<RE::Actor*>(1)); });
	}

	void Install()
	{
		auto* data = RE::TESDataHandler::GetSingleton();
		if (data) {
			g_gait = data->LookupForm<RE::TESFaction>(0x00EAA3, "Amputator.esm"sv);
			g_sexlab = data->LookupForm<RE::TESFaction>(0x00E50F, "SexLab.esm"sv);
			g_ostim = data->LookupForm<RE::TESFaction>(0x000ECA, "OStim.esp"sv);
		}
		logger::info("amputee: Amputator {} - crawling amputees are {} stood up", g_gait ? "found" : "not installed",
			g_gait && Settings::Bool("AmputeeNoStanding") ? "not" : "(without it) never");
		Captivity::SetAnimationVeto(AnimationAllowed);

		DOMFW::Ragdoll::Settings ragdoll;
		ragdoll.enabled = Settings::Bool("RagdollEnabled");
		ragdoll.observe = !Settings::Bool("RagdollCalm");
		ragdoll.unbindTied = Settings::Bool("RagdollUnbindTied");
		ragdoll.resetTiedIdle = Settings::Bool("RagdollResetTiedIdle");
		ragdoll.corpseLayer = Settings::Bool("RagdollCorpseLayer");
		DOMFW::Ragdoll::Configure(ragdoll);
		DOMFW::Ragdoll::Install();

		DOMFW::Tears::Probe();
		DOMFW::TargetLock::Probe();
		DOMFW::Acheron::Configure({ Settings::Bool("AcheronMenuOptions"), Settings::Bool("AcheronCaptureMode") });
		DOMFW::Acheron::Probe();
	}

	void OnGame() { DOMFW::Acheron::OnGameStart(); }

	void Tick()
	{
		DOMFW::Tears::Tick();
		DOMFW::Acheron::Tick();
	}

	void Save(SKSE::SerializationInterface* a_serde)
	{
		DOMFW::Tears::Save(a_serde);
		DOMFW::Acheron::Save(a_serde);
	}

	bool Load(SKSE::SerializationInterface* a_serde, std::uint32_t a_type, std::uint32_t a_version, std::uint32_t a_length)
	{
		if (a_type == 'TEAR') {
			DOMFW::Tears::Load(a_serde, a_version, a_length);
			return true;
		}
		if (a_type == 'ACHR') {
			DOMFW::Acheron::Load(a_serde, a_version, a_length);
			return true;
		}
		return false;
	}

	void Revert()
	{
		DOMFW::Tears::Revert();
		DOMFW::Acheron::Revert();
	}
}
