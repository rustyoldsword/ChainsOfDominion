#include "Util.h"

// C API for other SKSE plugins (Home Sweet Home NG, RUS-300). Chains of Dominion keeps the ranks of the
// DiaryOfMine.esm factions in its registry (co-save) and mirrors only the factions the engine reads into the game,
// so a plugin that reads or writes those ranks on the actor directly sees stale values. These functions answer and
// write exactly as CoD's own ported code does (Papyrus GetFactionRank / IsInFaction / SetFactionRank /
// RemoveFromFaction semantics). Main thread only. Found with GetProcAddress(GetModuleHandle("ChainsOfDominion.dll")).
extern "C"
{
	__declspec(dllexport) std::int32_t CoD_ApiVersion() { return 1; }

	__declspec(dllexport) std::int32_t CoD_GetFactionRank(RE::Actor* a_actor, RE::TESFaction* a_faction)
	{
		return CoD::Util::RawRank(a_actor, a_faction);
	}

	__declspec(dllexport) bool CoD_IsInFaction(RE::Actor* a_actor, RE::TESFaction* a_faction)
	{
		return CoD::Util::InFaction(a_actor, a_faction);
	}

	__declspec(dllexport) void CoD_SetFactionRank(RE::Actor* a_actor, RE::TESFaction* a_faction, std::int32_t a_rank)
	{
		CoD::Util::SetRawRank(a_actor, a_faction, a_rank);
	}

	__declspec(dllexport) void CoD_RemoveFromFaction(RE::Actor* a_actor, RE::TESFaction* a_faction)
	{
		CoD::Util::RemoveFromFaction(a_actor, a_faction);
	}
}
