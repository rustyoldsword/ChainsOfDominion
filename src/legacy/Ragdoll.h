#pragma once

// 0.16.0 - a calm death for an actor killed in a static pose (owner 17.11: tied Aela, sitting in a pose, beheaded -
// the body went wild). An actor held in place - movement blocked (SetDontMove/SetRestrained), paralysed, sitting or
// lying in furniture, in a paired animation, tied by Diary of Mine - starts its ragdoll from a pose the engine pins
// it to; the bodies then fight that hold or each other and fly apart.
//
// On TESDeathEvent (dying) of such an actor: the hold is released through Papyrus (SetRestrained/SetDontMove false,
// ClearKeepOffsetFromActor, SetVehicle None), and for [Ragdoll] Seconds every frame each rigid body of its ragdoll is
// held under [Ragdoll] MaxSpeed (m/s) and MaxSpin (rad/s) - normal falls stay far below; only the explosion is cut.
// Shouts and other deaths of free actors are not touched ([Ragdoll] AllDeaths=1 calms every death). The log tells
// which hold the actor had and the highest speeds seen, so the next report shows what really happened.
// 0.17.1: [Ragdoll] Mode=Observe (default) only measures and logs, so the real cause is found before any fix;
// Mode=Calm is the 0.16.0 behaviour above.
// 0.17.2: the cause, found on Aela 18.11 - the DoM tie idle keeps looping on the corpse and drags the ragdoll into
// the tied pose in mid-air. [Ragdoll] ResetTiedIdle=1 (default) sends IdleForceDefaultState to a tied actor at death.
namespace DOMFW::Ragdoll
{
	struct Settings
	{
		bool  enabled{ true };
		bool  observe{ true };  // 0.17.1 (owner 18.11): only watch and log - no hold released, no speed touched
		bool  allDeaths{ false };
		bool  resetTiedIdle{ true };  // 0.17.2: a tied actor leaves the looping tie idle when it dies (see Ragdoll.cpp)
		bool  unbindTied{ true };     // 0.19.9: a tied corpse is unbound from DoM's pose marker at death (see Ragdoll.cpp)
		bool  corpseLayer{ true };    // 0.18.3: a held corpse's bodies left on BipedNoCC go to DeadBip (see Ragdoll.cpp)
		float seconds{ 3.0f };
		float maxSpeed{ 10.0f };  // Havok m/s (a 2 m fall reaches ~6)
		float maxSpin{ 15.0f };   // rad/s
	};
	void Configure(const Settings& a_settings);
	void Install();  // kDataLoaded
	// 0.19.10: a line in the journal of every corpse being watched (CaptureWatch adds the Papyrus calls DoM runs from
	// DOM_Actor.OnDeath, to find what throws and re-dresses a tied corpse seconds after death)
	void NoteWatched(const std::string& a_what);
}
