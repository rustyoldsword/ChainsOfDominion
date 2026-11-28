#include "SlhhBridge.h"

#include "SceneGuard.h"

namespace Slhh
{
	namespace
	{
		constexpr std::string_view kPlugin = "SexLabHorribleHarassment.esp"sv;
		constexpr RE::FormID       kMainQuest = 0x0012C4;     // SLHH: 0 idle, 10.. harassment, 150 done, 160 reset to 0
		constexpr RE::FormID       kMonitorQuest = 0x0089B9;  // SLHHMonitorScript: 10..99 = the struggle is playing

		Settings g_settings;
		bool     g_holding{ false };  // main thread only
		bool     g_spent{ false };    // this episode ran past maxHold
		float    g_held{ 0.0f };

		RE::TESQuest* Quest(RE::FormID a_id)
		{
			auto* handler = RE::TESDataHandler::GetSingleton();
			return handler ? handler->LookupForm<RE::TESQuest>(a_id, kPlugin) : nullptr;
		}

		std::uint16_t Stage(RE::FormID a_id)
		{
			auto* quest = Quest(a_id);
			return quest ? quest->GetCurrentStageID() : 0;
		}

		const char* LiveReason()
		{
			if (const auto stage = Stage(kMonitorQuest); stage >= 10 && stage < 100) {
				return "SLHH: a struggle is playing";
			}
			if (const auto stage = Stage(kMainQuest); stage >= 10 && stage < 150) {
				return "SLHH: a harassment is running";
			}
			return nullptr;
		}
	}

	void Configure(const Settings& a_settings)
	{
		g_settings = a_settings;
		logger::info("slhh bridge: {}, hold bit 8 {}, respect it {}, at most {:.0f} s per episode", Installed() ? "SLHH installed" : "no SLHH",
			g_settings.enabled, g_settings.respect, g_settings.maxHold);
	}

	bool Installed() { return Quest(kMainQuest) != nullptr; }

	const char* BusyReason() { return g_settings.respect ? LiveReason() : nullptr; }

	void Tick(float a_seconds)
	{
		if (!g_settings.enabled) {
			return;
		}
		const auto* why = LiveReason();
		if (!why) {
			g_spent = false;
			g_held = 0.0f;
		} else if (g_holding) {
			g_held += a_seconds;
			if (g_settings.maxHold > 0.0f && g_held >= g_settings.maxHold) {
				logger::warn("slhh bridge: {} for {:.0f} s - letting bit 8 go until SLHH is idle again", why, g_held);
				g_spent = true;
			}
		}
		const bool hold = why && !g_spent;
		if (hold != g_holding) {
			g_holding = hold;
			SceneGuard::SetBit(SceneGuard::kHarassment, hold, why ? why : "SLHH idle");
		}
	}

	void Reset()
	{
		g_holding = false;
		g_spent = false;
		g_held = 0.0f;
	}
}
