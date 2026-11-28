#pragma once

#include "Capture.h"
#include "Registry.h"

// The diaries: Diary of Mine 8.5.6f DOM_Diary (quest DOM04), DOM_DiaryBook, DOM_DiaryReadableBook and the parts of
// DOM_Core / DOM_PlayerAlias that open them, done natively. Contract: docs-diary-contract.md (DoM line numbers in
// every comment of Diary*.cpp).
//  - Every captive keeps memories (DoM kept them in DOM_Mind: memory_* properties, StoreNewMemory): what happened, when,
//    where, in which mood, and the diary text written for it. The player keeps a ledger (DOM_Diary quest_* variables).
//    Both live in the co-save record 'DIAR'. This is the one memory store: DOM_Mind's memory functions and properties
//    (Mind::StoreNewMemory, HasMemory, MergeMemories, memory_abuse_* ...) are a view over it (DiaryState.h).
//  - The book the player reads is composed here and shown with the engine's book menu; the message-box diary (the
//    "Open diary" spell) pages through the same paragraphs.
//  - The notification API other code calls (DOM04.Notify*) is the set of functions below; the shim natives of
//    DOM_Diary route to the same code.
// Everything runs on the main thread.
namespace CoD::Diary
{
	void Define();   // plugin load: shim handlers
	void Install();  // kDataLoaded, after Forms / Settings / Registry / Personality: tables, forms, one log line

	void Save(SKSE::SerializationInterface* a_serde);  // record 'DIAR' v1
	void Load(SKSE::SerializationInterface* a_serde, std::uint32_t a_version, std::uint32_t a_length);
	void Revert();

	void OnGame();      // new game / load: the player's ledger and diary spells
	void OnPostLoad();  // the diaries of the loaded captives (DOM_SlaveManager.UpdateActorArray -> CheckDiaryByIndex)
	void Tick();        // main thread, the 100 ms ticker: a book or a diary page waiting to be shown

	// --- notifications (DOM_Diary 811-2345). a_actor is a captive with or without a mind ---------------------------
	// capture (Captivity::Enslave): NotifyCapture + NotifyCaptureCircumstances1 (DOM_SlaveManager.Capture 389-390) and
	// NotifyCaptureCircumstances2 (DOM_Keys 10550/10738), from how the capture went
	void OnCaptured(RE::Actor* a_actor, Capture::How a_how);
	void NotifyIsCaptured(RE::Actor* a_actor);                    // DOM_Actor.InformIsCaptured 1501
	void NotifyRelease(RE::Actor* a_actor);                       // DOM_Actor.ReleaseOrDelete 1313 (a freed slave)
	void NotifyReleaseRansom(RE::Actor* a_actor);                 // DOM_SlaveManager 766
	void OnReleased(RE::Actor* a_actor, bool a_dead);             // DOM_Actor.BeforeClear 1241: CloseDiary; a dead one is forgotten
	void NotifyChangeBehaviour(RE::Actor* a_actor, Registry::Behaviour a_old, Registry::Behaviour a_new);  // DOM_Actor 18222
	void NotifyChangeMood(RE::Actor* a_actor);                    // DOM_Mind 301
	void NotifyTrainingStatusUpdate(RE::Actor* a_actor, int a_level);  // DOM_Mind 17056
	void NotifyStrip(RE::Actor* a_actor, std::string_view a_type, bool a_success);  // DOM_Mind 19977 / 20058
	void NotifyEquipGag(RE::Actor* a_actor);        // DOM_Actor 6553
	void NotifyEquipBlindfold(RE::Actor* a_actor);  // DOM_Actor 6578
	void NotifyEquipCollar(RE::Actor* a_actor);     // DOM_Actor 4280
	void NotifyEquipPlug(RE::Actor* a_actor, bool a_anal);  // DOM_Actor 4331 / 4350
	void NotifyBrand(RE::Actor* a_actor, std::string_view a_area);  // DOM_Actor 15412
	void NotifyChangeCombat(RE::Actor* a_actor, bool a_fight);  // DOM_Mind (should_fight_for_player changed)
	void NotifyEndPunishment(RE::Actor* a_actor, std::string_view a_type, std::string_view a_reason, int a_strokes);
	void NotifyEndScold(RE::Actor* a_actor, std::string_view a_reason, bool a_success);
	void NotifyEndPraise(RE::Actor* a_actor, std::string_view a_type, std::string_view a_reason, bool a_gotAngry);
	void NotifyEndChat(RE::Actor* a_actor, std::string_view a_type, bool a_success);
	void NotifyEndInsult(RE::Actor* a_actor, std::string_view a_reason, bool a_success);
	void NotifyEndFlatter(RE::Actor* a_actor, std::string_view a_reason, bool a_success);
	void NotifyEndComforted(RE::Actor* a_actor, std::string_view a_reason, bool a_success);
	void NotifyStartThreat(RE::Actor* a_actor, std::string_view a_reason, bool a_success);
	void NotifyStartPromise(RE::Actor* a_actor, std::string_view a_reason);
	void NotifyKeptPromise(RE::Actor* a_actor, std::string_view a_reason);
	void NotifyKink(RE::Actor* a_actor, int a_stage, std::string_view a_kink);  // 0 discover 2052 / 1 teasing 2070 / 2 acquired 2088
	void NotifyDrunk(RE::Actor* a_actor, std::string_view a_type, int a_level, bool a_passedOut);  // 2215
	void NotifyDrugged(RE::Actor* a_actor, std::string_view a_type, std::string_view a_reason, bool a_passedOut, bool a_addicted);  // 2296 / 2313
	// orders: 24 silent 2245 / 25 respect 2262 / 33 walk on four 2279 / 26 orgasm control 2330
	void NotifyOrder(RE::Actor* a_actor, int a_cat, std::string_view a_type, std::string_view a_reason, bool a_on);
	void NotifyEndSex(RE::Actor* a_actor, std::string_view a_type, std::string_view a_reason, bool a_oral, bool a_vaginal, bool a_anal, bool a_orgasm,
		bool a_nonConsensual);  // 1729
	void NotifyOrgasm(RE::Actor* a_actor, std::string_view a_type, bool a_noOrgasmOrder, bool a_allowed, bool a_nonConsensual);  // 1775
	void NotifyLostVirginity(RE::Actor* a_actor, std::string_view a_type, bool a_orgasm, bool a_nonConsensual);  // 1801
	void NotifyStartSalute(RE::Actor* a_actor, std::string_view a_type, bool a_group, bool a_success);  // 1969
	void NotifyEndCheck(RE::Actor* a_actor, bool a_kiss, std::string_view a_type, std::string_view a_level, bool a_success);  // 2179 / 2197
	void NotifyEndPricing(RE::Actor* a_actor, int a_price, bool a_shown);  // 2160
	void NotifyBathing(RE::Actor* a_actor, std::string_view a_type, float a_dirt, bool a_success);  // 1134
	// 1352: two captives became friends (a_prev*: the friends each of them dropped for it, or nullptr)
	void NotifyFriendship(RE::Actor* a_actor, RE::Actor* a_friend, RE::Actor* a_prevFriend, RE::Actor* a_prevFriendOfFriend);

	// --- what the player reads -------------------------------------------------------------------------------------
	void OpenBook(RE::Actor* a_actor);    // the captive's diary as a book (nullptr: the player's ledger)
	void OpenPages(RE::Actor* a_actor);   // DOM_Diary.OpenDiary: the message-box pages (nullptr: the ledger)
	// DOM_Core info lines (also the slave panel's "Read more" buttons): shown in one or two message boxes
	void ShowTraits(RE::Actor* a_actor);    // DOM_Core.DOMWheelTraits / NPCDialogueTraits (verbose)
	void ShowFeelings(RE::Actor* a_actor);  // DOM_Core.NPCWheelFeelings (verbose)
	void ShowMood(RE::Actor* a_actor);      // DOM_Keys.DOMDOMood -> DOM_Core.NPCMoodMessage
	void ShowStatus(RE::Actor* a_actor);    // DOM_Keys.DOMDoStatus -> DOM_Core.NPCStatsMessage

	int ActorPrice(RE::Actor* a_actor);  // DOM_Generator.getActorPrice 8371 (DOM_API.GetDOMPrice)
}
