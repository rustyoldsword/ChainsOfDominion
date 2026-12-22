#pragma once

// The sex layer of Diary of Mine 8.5.6f done natively: DOM_Sexlab (scene builder, SexLab P+ / SexLab interface, the
// timed scene without an animation framework, PostRape / PostFornicate, NPC sex training), DOM_Ostim (OStim Standalone
// scenes, act detection, thread end), the scene entry points of DOM_Actor (Anim_Sexlab*, Anim_OStim*, StartSex*,
// OnSexStart*, OnSexEnd, SexlabEndScene, the sex partners), DOM_Keys (DOMDoSex, DOMDoSexOstim, DOMDoSexWith, orgasm
// control), DOM_Core (the actors to join a scene) and DOM_API (orgasm and arousal calls of other mods). The mind's part
// (arousal, orgasm, virginity, training after sex) is MindSex.cpp. Contract: docs-sex-contract.md (copy root).
//
// Other frameworks are reached only by Papyrus calls by name and their mod events, and only when their plugin is
// loaded: SexLab (SexLab.esm, P+ 2.x or the classic 1.6x API) and OStim (OStim.esp) each work without the other.
// Scene events come from one native mod-event sink (SexLab's thread events are Form.SendModEvent, OStim's are SKSE
// mod callback events). Callbacks that arrive on the VM thread hop to the main thread before touching game state.
namespace CoD::Sex
{
	void Define();      // plugin load: shim handlers, settings
	void Install();     // kDataLoaded: frameworks, factions, the event sink, one log line
	void OnGame();      // new game / load: running scenes are forgotten, the globals DOM_HasSexlab / DOM_HasOstim are set
	void Tick();        // main thread, from the main ticker: timed scene steps, stale scene requests

	// --- environment ------------------------------------------------------------------------------------------------
	[[nodiscard]] bool HasSexLab();       // SexLab.esm loaded
	[[nodiscard]] bool HasSexLabPPlus();  // SexLabUtil.GetVersion() >= 1000000 (read once after the first load)
	[[nodiscard]] bool HasOStim();        // OStim.esp loaded

	// --- DOM_Sexlab queries (main thread) -------------------------------------------------------------------------------
	[[nodiscard]] bool IsAnimating(RE::Actor* a_actor);    // 154: SexLab's animating faction, or OStim (factions)
	[[nodiscard]] bool IsActorActive(RE::Actor* a_actor);  // 141: IsAnimating or the keyword SexLabActive
	[[nodiscard]] int  GetGender(RE::Actor* a_actor);      // 323: the base sex (SexLab's treat-as is not read)
	[[nodiscard]] float ArousalValue(RE::Actor* a_actor);  // 499 GetArousalValue: the SexLab Aroused / OSL faction rank, 0 without
	// SexLab Aroused / OSL Aroused / Aroused Redux factions (441-523)
	float HandleArousalAfterAssign(RE::Actor* a_actor, int a_actorSex);
	void  HandleArousalBeforeClear(RE::Actor* a_actor);
	void  HandleArousal(RE::Actor* a_actor, float a_prev, float a_next, int a_actorSex);
	// DOM_Actor.SexlabPlayOrgasm (A 23708): SexLab's moan of the actor's voice and the orgasm sound, near the player
	void PlayOrgasm(RE::Actor* a_actor, bool a_isVictim);
	// TrainNPC (812): an NPC that is not a captive learns from the scene its DOMAnimating* factions recorded
	void TrainNPC(RE::Actor* a_actor);
	// DOM_Core.ResetDOMActor1ToJoinSexlab / the join faction when a scene ends (A 23643)
	void OnSceneEndJoin(RE::Actor* a_actor);
	// a released actor leaves every join slot it holds (SM 424-432 / S 495-503: GetActorNToJoinSexlab == akActor ->
	// ResetDOMActorNToJoinSexlab)
	void ResetJoin(RE::Actor* a_actor);

	// --- scenes (main thread) -----------------------------------------------------------------------------------------
	// DOM_Actor.Anim_Sexlab (A 8059): the captive with another actor (player, another captive or an NPC);
	// a_punishment = aggressive. Goes to OStim when the settings say so or when SexLab is missing.
	void AnimSexlab(RE::Actor* a_slave, RE::Actor* a_other, const std::string& a_tag, bool a_punishment, const std::string& a_reason);
	// DOM_Actor.Anim_OStim (A 7993): the same through OStim, SexLab when OStim is missing
	void AnimOStim(RE::Actor* a_slave, RE::Actor* a_other, const std::string& a_tag, bool a_punishment, const std::string& a_reason);
	// DOM_Actor.StartSexWith (A 13240) / StartSexWithOstim (A 13257): asks the captive first (WillObey) unless aggro
	void StartSexWith(RE::Actor* a_slave, RE::Actor* a_abuser, const std::string& a_type, bool a_aggro, const std::string& a_reason, bool a_ostim);
	// DOM_Interactor.Interact_Sex (I 3226) between two actors that are not captives: the scene of StartSexlabWithArrays
	void StartPlain(RE::Actor* a_first, RE::Actor* a_second, const std::string& a_type, bool a_aggressive);
	[[nodiscard]] bool InDomScene(RE::Actor* a_actor);  // a scene this module started or tracks holds the actor
	// DOM_Actor.Anim_SexlabWith3AAA / 4AAAA (A 8150-8328): a captive with two or three other captives (a trainer's orgy)
	void AnimWithCaptives(RE::Actor* a_slave, std::vector<RE::Actor*> a_partners, const std::string& a_tag, bool a_punishment);

	// --- OStim (SexOStim.cpp) -----------------------------------------------------------------------------------------
	namespace OStim
	{
		void Install();  // kDataLoaded: factions
		void OnGame();   // the participant cache is dropped
		// DOM_Ostim.StartOStimWithArrays (275); a captive among a_actors is found by its mind
		void Start(std::vector<RE::Actor*> a_actors, const std::string& a_tags, bool a_punishment, const std::string& a_reason);
		void OnModEvent(std::string_view a_name, std::string_view a_str, float a_num, RE::TESForm* a_sender);  // main thread
		[[nodiscard]] bool IsAnimating(RE::Actor* a_actor);  // 235: OSA / OStim factions
		void Define();   // DOM_Ostim natives
	}
}
