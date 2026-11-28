#pragma once

// Diary of Mine 8.5.6f DOM_Core (C <line>), the library half that starts before line 7555 of DOM_Core.psc: the start-up
// work of OnPlayerLoadInit / Initialize that no other module does (the player's spells, the slap tool, the alcohol
// list, the water keyword of the hose), the follower counters and their global, the slave / slaver lookups and
// releases, Home Sweet Home / slave cart forwarding, the location and item checks, the isA* tests, the JSON getters of
// the punishment / praise / kink tables (one reader each: Mind.cpp reasons, Interactions.cpp types, PersonalityData
// kink keys), the chat of an NPC without a mind (DOMInfoNPCTraitsAdjust / DOMInfoNPCTrainingAdjust /
// DOMNPCTrainingRandom), the relationship helpers, and (CoreInfo.cpp) the info and message builders and the
// notifications. Contract: docs-core-contract.md. Main thread only (shim natives, the main tick, task-hopped events).
namespace CoD::CoreLib
{
	void Define();   // plugin load: shim handlers (CoreLib.cpp and CoreInfo.cpp)
	void Install();  // kDataLoaded: Descriptions.json lists, the RaceSex menu sink, one log line
	void OnGame();   // new game / load: RegisterSpells, CheckPlayersEquipment, UpdateAlcoholList, hose keywords, counters
	void Tick();     // main tick (~10 Hz): the follower counters and DOM_FollowersMainGenderType every 2 s

	// --- the chat of an NPC without a mind (Interactions.cpp ChatTraits / ChatFeelings fall back here) ------------
	void ChatNpcTraits(RE::Actor* a_target, RE::TESFaction* a_control, int a_trait, float a_base, int a_rel);    // C 4106 / 4128
	void ChatNpcTraining(RE::Actor* a_target, RE::TESFaction* a_control, int a_stat, float a_base, int a_rel);   // C 4118 / 4390
	int  NpcTrainingRandom(RE::Actor* a_target, float a_amount);                                                // C 4286

	// --- the relationship to the player (a captive's through its mind; never written to a shared actor base) --------
	int  RelationshipToPlayer(RE::Actor* a_actor);
	void SetRelationshipToPlayer(RE::Actor* a_actor, int a_rank);
	int  GetMaxRelationship(RE::Actor* a_actor);  // C 3842
	void SetMinRelationship(RE::Actor* a_actor);  // C 3855
	void IncrementRelationship(RE::Actor* a_actor);  // C 3862

	// --- tests other modules may want ---------------------------------------------------------------------------
	[[nodiscard]] bool IsASlave(RE::Actor* a_actor);        // C 3627
	[[nodiscard]] bool IsASlaver(RE::Actor* a_actor);       // C 3664
	[[nodiscard]] bool IsAPlayerSlave(RE::Actor* a_actor);  // C 3553
	[[nodiscard]] std::string SlaveType(RE::Actor* a_actor);  // C 3690 GetSlaveType
}
