#pragma once

// Native alignment of the two actors of a paired scene (owner, 04.12: heels and height must count).
//
// A paired clip is made for two actors of the reference height without heels. Real actors differ: the race, the NPC,
// RaceMenu's height slider and the heels (NiOverride's lift of the "NPC" node) all move the touching points apart - the
// captor's hand passes over her neck, the kiss lands on her forehead. Diary of Mine rescales the slave to the partner's
// height for the scene; this does without rescaling. After each actor's animation pose is written (UpdateAnimation), the
// touching points of the clip (data/anchors.json, made from the clips by tools/anchor_table.py) are measured on the live
// skeletons and mapped back to the reference size; the difference is what height and heels did. The partner is moved
// sideways by it; up and down, the taller of the two lowers the whole body and bends the knees so the feet stay on the
// floor (two-bone leg IK). Heels stay on and simply count as height. What that body move cannot do (a kneeling slave,
// the 16-unit limit, the pose itself) is reached with the touching limb: the partner's hand by two-bone arm IK, an arm
// round her neck by swinging it at the shoulder, a mouth by turning the neck and head (in a kiss both bend, the taller
// more). Our own implementation of the idea of OStim Anchor Align; no code of it.
namespace CoD::Align
{
	void Install();             // kDataLoaded: anchors.json and the UpdateAnimation hooks
	[[nodiscard]] bool Ready();  // the table was read: paired scenes are aligned here, DoM's rescale is not needed

	// main thread: the slave plays a_slaveEvent and the partner a_partnerEvent from now on (each scene of a run)
	void Begin(RE::Actor* a_slave, RE::Actor* a_partner, std::string_view a_slaveEvent, std::string_view a_partnerEvent, std::string_view a_key);
	// main thread: the scene is over, the skeletons are given back as they were
	void Stop(RE::Actor* a_slave, RE::Actor* a_partner);
	void Reset();  // load / new game: everything forgotten (the 3D is gone anyway)
}
