#pragma once

#include "Personality.h"

// The mind of a captive or a recruited slaver (is_slaver, OnRecruited): Diary of Mine 8.5.6f DOM_Mind (moods, mood
// swings, mood chances, training values, the answer to "does she obey this order", talking, notifications) done
// natively, one object per DoM actor, kept in the co-save record 'MIND' (is_slave / is_slaver are saved fields). Contract: docs-mind-contract.md (DoM line numbers in every comment of Mind*.cpp).
// The factions the content's dialogue reads (DOMMood*, DOMTrain*, DOMLove*, DOMLoyal*, DOMNb*, DOMPunishmentReason*,
// DOMPraiseReason*, DOMIsLoveInterest, DOMPotentialSlaverFaction, ...) are written through the Registry.
// Everything runs on the main thread.
namespace CoD::Mind
{
	void Define();   // plugin load: shim handlers
	void Install();  // kDataLoaded, after Forms / Settings / Registry / Personality: tables, one log line

	void Save(SKSE::SerializationInterface* a_serde);  // record 'MIND' v4 (v1-v3 still load; v1 / v2 memories are dropped, arousal starts at 0)
	void Load(SKSE::SerializationInterface* a_serde, std::uint32_t a_version, std::uint32_t a_length);
	void Revert();

	void OnGame();      // new game / load
	void OnPostLoad();  // re-project the mood factions of the loaded minds
	void Tick();        // main thread, from the main ticker (~10 Hz): DOM_Mind.OnUpdate / OnUpdateGameTime by time

	// --- life cycle (Captivity) ---------------------------------------------------------------------------------------
	// DOM_Mind.AfterAssign(isSlave = true, newActor, playerOwned = true) (M 603): a new mind for a new captive, after
	// Personality::OnCaptured (whose profile carries the traits, base traits and virginity SetPersonality reads).
	// newActor: DOM_SlaveManager.Capture adds with newActor = true (mood "just_captured").
	void OnCaptured(RE::Actor* a_actor, bool a_newActor, const Personality::Profile& a_profile);
	// DOM_Actor.InformIsCaptured -> mind.ResetMood (M 712): the first words to a new slave
	void OnInformed(RE::Actor* a_actor);
	// DOM_Mind.SetMoodReleased (M 1358) + BeforeClear (M 1234), before the slot is cleared
	void OnReleased(RE::Actor* a_actor, bool a_freed);
	void Forget(RE::Actor* a_actor);  // the captive died: the mind is dropped
	// DOM_SlaverManager.AddActor -> DOM_Mind.AfterAssign(isSlave = false, newActor, playerOwned = true) (SM 390, M 603):
	// the mind of a recruited slaver (is_slaver), with the generated part of SetPersonality as for a capture
	void OnRecruited(RE::Actor* a_actor, bool a_newActor, const Personality::Profile& a_profile);
	// a slaver leaves its slot (SM 441 DoClear -> M 1234 BeforeClear); a_moodReleased: through A 1296 ReleaseOrDelete,
	// which ran SetMoodReleased first (DOMThugRelease). A dead slaver's mind is dropped (as a captive's, Forget).
	void OnSlaverReleased(RE::Actor* a_actor, bool a_moodReleased);
	[[nodiscard]] bool Has(RE::Actor* a_actor);

	// --- orders (Clothes, panel, dialogue) ---------------------------------------------------------------------------
	// DOM_Mind.WillObey (M 16909)
	bool WillObey(RE::Actor* a_actor, int a_reason, int a_ifacet, int a_itraining, float a_strength = 1.0f, bool a_doMsg = true, bool a_chooseNot = true);
	// DOM_Actor.SetShouldBeNaked (A 17967), the mind's part: WillObey(2,-15,2,1.0,false), else naivety, else humiliation.
	// True = she obeys ("broken").
	bool AcceptsNakedOrder(RE::Actor* a_actor);
	// the refusal of SetShouldBeNaked (A 17980-17990): punishment reason 2 (or 17 when already naked) with its message,
	// MakeAngryFor(10)
	void RefusesNakedOrder(RE::Actor* a_actor, bool a_wasNaked);
	bool StartUndressing(RE::Actor* a_actor, RE::Actor* a_abuser);        // M 19995: order to strip (may refuse)
	void StartUndressingForced(RE::Actor* a_actor, RE::Actor* a_abuser);  // M 19968: ripped off
	bool TryWearClothes(RE::Actor* a_actor);  // M 5753: true = a naked slave dares to dress
	// DOM_Actor.OnEquipInventory (A 5505): a forced dress-up of a slave that should be naked -> "covering self"
	void SetNextPunishmentReasonForceMessage(RE::Actor* a_actor, int a_reason, const std::string& a_message);

	// --- slaver skills (DOM_Core 824-1028, DOM_PlayerAlias 842-897): a_skill = training index 12 enforcer, 13 persuader,
	// 14 depraver, 15 predator, 16 slaver, 17 deceiver. The player's live in the player's own mind (co-save 'MIND' v2+).
	[[nodiscard]] float SkillModifier(RE::Actor* a_abuser, int a_skill);  // 0.5 + skill / 100
	void                TrainSkill(RE::Actor* a_abuser, int a_skill, float a_amount);

	// --- read access (panel, status, other modules) -------------------------------------------------------------------
	[[nodiscard]] std::string MoodName(RE::Actor* a_actor);  // the state name, "" without a mind
	[[nodiscard]] std::string TrainingStatusName(RE::Actor* a_actor);
}
