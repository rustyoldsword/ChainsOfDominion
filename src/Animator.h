#pragma once

// Diary of Mine's JSON animations (StorageUtilData\Diary Of Mine\Animations.json, DOM_Animator / DOM_Actor
// StartJSONAnimation 7312, PlayJSONAnimation 7400, EndJSONAnimation 7547) done natively: the pose lists the mind picks
// from by personality (cover self, shamed, shocked) and the two-actor scenes of the punishment and praise types
// (choke, spank, slap, kiss, pat ...). Plain animation events (FNIS / Pandora), no SexLab or OStim. Main thread only;
// a scene advances from the main ticker, nothing re-queues itself.
namespace CoD::Animator
{
	void Install();  // kDataLoaded: Animations.json (a malformed entry is skipped, never thrown)
	void OnGame();   // new game / load: running scenes are dropped (their actors reset)
	void Tick();     // main thread, from the main ticker

	// animationsN of a key (N = 1 or 2); empty when unknown
	[[nodiscard]] const std::vector<std::string>& List(std::string_view a_key, int a_actor = 1);
	[[nodiscard]] bool                            InList(std::string_view a_key, std::string_view a_pose);  // case-insensitive

	// DOM_Animator.GetPoseFromArray 1166: the pose of a list by the personality index (0..28, -1 = random); "GS" = a
	// random GS pose; a_default when the list is empty. GSPoses (Gunslicer, _GSPoses.esp) come first (owner, 18.12):
	// with it loaded a list that holds GS entries picks among those only; without it the GS entries are skipped.
	[[nodiscard]] std::string PoseFromList(std::string_view a_key, int a_personalityIndex, std::string_view a_default);

	// a GSPoses event ("GS", "GS12") and a list as it can play now (a sequence such as a bath keeps its order; its GS
	// steps are dropped only when GSPoses is not loaded)
	[[nodiscard]] bool                     IsGSPose(std::string_view a_pose);
	[[nodiscard]] std::vector<std::string> Playable(const std::vector<std::string>& a_list);

	// what DoM's script did between two PlayJSONAnimation calls (a reaction line in Interact_Praise / Interact_Punish):
	// run when the scene at position a_at of the play order starts; a position past the last runs when the scene ends
	// (also an early end). When nothing plays, every cue runs at once, in order; a load drops them.
	struct Cue
	{
		int                   at{ 0 };
		std::function<void()> run;
	};

	// a two-actor scene of a key: the slave plays animations1, the partner animations2, both at the slave's spot. A
	// slave that is tied (DOMActionTied, DoM's is_restrained) only animates when a_bounded; the player animates when
	// doPlayerAnim is on. a_scenes: how many scenes to play (-1 = all). False = nothing to play (unknown key, nobody can
	// animate).
	bool Play(RE::Actor* a_slave, RE::Actor* a_partner, std::string_view a_key, bool a_bounded, int a_scenes = -1);
	// as Play, with the scenes chosen by index and played in this order (DoM's check sequences call PlayJSONAnimation(i)
	// for some scenes and skip others: the grab, the bath of another actor). Indices past the key's scenes are dropped.
	// a_maxSeconds > 0: when the scenes' timers add up to more, every scene is shortened in proportion to fit.
	bool PlayScenes(RE::Actor* a_slave, RE::Actor* a_partner, std::string_view a_key, bool a_bounded, std::vector<int> a_order,
		float a_maxSeconds = 0.0f, std::vector<Cue> a_cues = {});
	[[nodiscard]] int SceneCount(std::string_view a_key);  // DOM_Actor.GetNbAnimScenes: 0 for an unknown key
	// a woman other than the player, and modesty animations are installed - ours (OAR ChainsOfDominion_Modesty, shipped with
	// the mod) or Dynamic Feminine Female Modesty: they cover her standing and walking alike, so DoM's fixed full-body
	// cover idle is not played on her
	[[nodiscard]] bool ModestyCovers(RE::Actor* a_actor);
	[[nodiscard]] bool Busy(RE::Actor* a_actor);  // in a scene of this module
}
