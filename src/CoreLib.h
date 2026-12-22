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

	// C 3105 ReleaseFromCart: PAH Slave Cart (pahscCoreScript, PAHSlaveCart.esp 0xD62) takes the actor off its
	// transport; nothing without the cart mod. DoM calls it "just in case" on every release (SM 421, S 492, P 1397).
	void ReleaseFromCart(RE::Actor* a_actor);

	// --- Home Sweet Home NG (PAH_HomeSweetHome.esp, C 1481-1505) ---------------------------------------------------
	// DoM reached HSH through DOM01.HSHStorage (PHHSHStorageFunctions, 0x8402) and its PortableFunctions (PAHOPortable)
	// / FlexiStorage (PHHSHFlexiStorage, 0x59A2A) scripts; in HSH NG those are native shims of HomeSweetHomeNG.dll,
	// called here by name through the VM. Everything is soft: without the plugin nothing is called and a_then gets the
	// "no camp" answer at once. Every a_then runs on the main thread.
	[[nodiscard]] bool            HasHsh();                                // C 1481 / 1489: DOM01.HSHStorage != None
	[[nodiscard]] bool            IsHshHouseSlave(RE::Actor* a_actor);    // C 3570: HshHouseSlaveFaction (0x8972)
	[[nodiscard]] RE::TESFaction* HshKnockedOutFaction();                  // C 1484: PHHSHKnockedOutFaction (0x12DBF9)
	// A 6206 / 6227 HSHStorage.PortableFunctions.HoldingCellrefForCell(a_cell): the alias of the HSH camp / cell placed
	// in that cell, nullptr when there is none
	void HshCampAt(RE::TESObjectCELL* a_cell, std::function<void(RE::BGSRefAlias*)> a_then);
	void HshStandGuard(RE::Actor* a_guard);  // A 6232 PortableFunctions.StandGuard: the camp of her cell takes her as its guard
	// C 2916 (DOMToHSH: HSHFlexi.RegisterInCell) for a given cell: HSHFlexi.RegisterInSpecifiedCell(a_slave, a_cell),
	// which takes a DoM captive out of DoM (phhshDOM.RemoveSlave -> DOM_Core.ReleaseAlias) into a house slot of the
	// camp. a_then once HSH's latent call returned.
	void HshRegisterInCell(RE::Actor* a_slave, RE::TESObjectCELL* a_cell, std::function<void()> a_then);
	// PHHSHStorageFunctions.TransferInProgress (an auto property, read now): HSH refuses every registration meanwhile
	[[nodiscard]] bool HshTransferBusy();
}
