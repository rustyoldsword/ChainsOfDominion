#include "Forms.h"
#include "Registry.h"
#include "Util.h"

// C API for other SKSE plugins (Home Sweet Home NG, RUS-300). Chains of Dominion keeps the ranks of the
// DiaryOfMine.esm factions in its registry (co-save) and mirrors only the factions the engine reads into the game,
// so a plugin that reads or writes those ranks on the actor directly sees stale values. These functions answer and
// write exactly as CoD's own ported code does (Papyrus GetFactionRank / IsInFaction / SetFactionRank /
// RemoveFromFaction semantics). Main thread only. Found with GetProcAddress(GetModuleHandle("ChainsOfDominion.dll")).
extern "C"
{
	// 1: the faction functions below; 2: CoD_IsDomActor
	__declspec(dllexport) std::int32_t CoD_ApiVersion() { return 2; }

	// a living DOM_Actor of the player: a captive or a recruited slaver (the test of ActorAlias::IsDomActor, which
	// every behaviour order of CoD takes). Home Sweet Home NG asks it for a camp guard: CoD sends its slavers and
	// captive trainers to guard an HSH camp (DOM_Actor.EnterGuardCamp, A 6222-6232 -> PAHOPortable.StandGuard), and
	// HSH's PHHSHPortableCellScript.CheckGuard keeps such a guard only while this answers true.
	__declspec(dllexport) bool CoD_IsDomActor(RE::Actor* a_actor)
	{
		return a_actor && (CoD::Registry::IsCaptive(a_actor) || CoD::Registry::IsSlaver(a_actor)) && !CoD::Forms::IsDeadState(a_actor);
	}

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
