#pragma once

#include "Capture.h"
#include "Registry.h"

// What it means to be held: everything Diary of Mine's DOM_SlaveManager.Capture / AddActor and DOM_Actor did to a new
// slave, done natively on the SAME actor, and its exact undo. The content plugin stays in charge of what the player
// sees: the captive is put into one of DoM's own slave aliases (their packages and dialogue conditions do the rest)
// and the factions DoM's dialogue reads are written from the registry.
namespace CoD::Captivity
{
	void Define();   // settings and shim handlers (plugin load)
	void Install();  // kDataLoaded

	// first frame of a capture: combat and alarm stop, the four AI values go to 0 (originals kept), hands bound.
	// Answers Knockout::Wake's result: 1 woken by its own mod, -1 could not be, 0 awake or unconscious the vanilla way.
	std::int32_t Bind(RE::Actor* a_actor);
	// make the actor the player's captive (after Bind). False = no free slot / not allowed; the actor is let go again.
	bool Enslave(RE::Actor* a_actor, Capture::How a_how);
	// free the captive: factions, AI values, alias, restraints - back to what the capture took
	// a_freed false: she escaped (A 1303 ReleaseOrDelete(false) - not freed, no relationship gain)
	// a_ransomed: her family paid (DOM_SlaveManager 766) - the diary notes the ransom (DOM04.NotifyReleaseRansom) instead
	// of the plain release
	void Release(RE::Actor* a_actor, const char* a_why, bool a_freed = true, bool a_ransomed = false);
	// a living DoM actor's release (captive or slaver): A 1298 ExitCuffed and the restraint orders' items off, may move
	void TakeOffRestraints(RE::Actor* a_actor);
	// A 1224-1230 a dead DoM actor's release: behaviour = "dead" - the old state's EndBehaviour runs, nothing starts
	void EndBehaviourOnDeath(RE::Actor* a_actor);
	// the captive died: the registry forgets it; the corpse itself is not touched
	void OnDeath(RE::Actor* a_actor);

	void SetBehaviour(RE::Actor* a_actor, Registry::Behaviour a_behaviour, const char* a_why);
	// The DoM states this module does not own (pose, work, jail, on duty, running away ... - ActorAlias) plug into
	// SetBehaviour here, so every change of behaviour still goes through one path (DOM_Actor's behaviour setter 18171).
	struct Extension
	{
		bool (*veto)(RE::Actor*, Registry::Behaviour){ nullptr };   // true = the change is refused (on duty, A 18192)
		void (*leave)(RE::Actor*, Registry::Behaviour){ nullptr };  // EndBehaviour of the old state (any behaviour)
		bool (*enter)(RE::Actor*, Registry::Behaviour){ nullptr };  // StartBehaviour of a state Captivity does not own
		bool (*held)(RE::Actor*, Registry::Behaviour){ nullptr };   // the state keeps its own pose (no cuffed walk)
		void (*combat)(RE::Actor*, Registry::Behaviour){ nullptr }; // SetCombatStatus (A 18441)
	};
	void SetExtension(const Extension& a_extension);
	void TieUp(RE::Actor* a_actor, const char* a_why);
	void Untie(RE::Actor* a_actor, const char* a_why);

	// --- orders, as the dialogue, the slave panel and the menus give them (main thread) ---
	void SetGag(RE::Actor* a_actor, bool a_on);
	void SetBlindfold(RE::Actor* a_actor, bool a_on);
	// DoM's rope cuffs (DOMCuffsRope) on / off; a walking captive keeps its hands behind its back (DOMHasCuffsBack)
	void SetCuffs(RE::Actor* a_actor, bool a_on);
	[[nodiscard]] bool HasCuffs(RE::Actor* a_actor);
	// the cuffs, gag and blindfold this module puts on (devices for the strip code, whatever keywords they carry)
	[[nodiscard]] bool IsRestraintItem(const RE::TESForm* a_form);
	void SetFollowMode(RE::Actor* a_actor, int a_mode);  // 0 tight .. 3 from afar
	void SetWaitMode(RE::Actor* a_actor, int a_mode);    // 0 stay .. 5 roam
	void OpenInventory(RE::Actor* a_actor);
	// a pose of one of Diary of Mine's lists (Animations.json: DOMTiedUpChained, DOMTiedUpPost, DOMTiedUpCross,
	// DOMTiedUpWheel, DOMTiedUpPillory, DOMTiedUpCaged) by index; chained = no escape, else restrained
	void Restrain(RE::Actor* a_actor, std::string_view a_poseList, int a_index, bool a_chained);
	// an NPC that is not a captive: tied where it is / untied (it may call for help or attack)
	void TieStranger(RE::Actor* a_actor, bool a_gag);
	void UntieStranger(RE::Actor* a_actor, bool a_callForHelp);
	// an NPC tied up as a stranger is enslaved as it is and stays tied
	bool EnslaveTied(RE::Actor* a_actor);

	// Another module may forbid an animation event on an actor (Amputee: a crawling amputee is not stood up).
	void               SetAnimationVeto(std::function<bool(RE::Actor*, std::string_view)> a_allowed);
	[[nodiscard]] bool AnimationAllowed(RE::Actor* a_actor, std::string_view a_event);

	void OnGame();      // new game and load: the player's perks
	void OnPostLoad();  // re-apply what the engine does not save
	void Tick();        // main thread, about once a second
}
