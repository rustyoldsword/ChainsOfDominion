#pragma once

// A read-only snapshot of one captive, taken on the main thread (registry sheet, behaviour and worn keywords) and
// handed to the panel, which only draws it. Nothing here reads a Papyrus script: the behaviour comes from the
// registry and is spelled the way Diary of Mine's DOM_Actor.behaviour was, so the code that reads the view is unchanged.
namespace DOMFW::Slave
{
	struct View
	{
		bool            valid{ false };
		RE::FormID      id{ 0 };
		RE::ActorHandle handle;
		std::uint64_t   epoch{};
		std::string     name;
		std::string     mood;
		std::string     nature;     // the two strongest HEXACO traits
		std::string     behaviour;  // follow_player, wait, wait_sandbox, tied, chained, restrained, do_nothing, flee_and_cower

		int submission{ 0 }, fear{ 0 }, respect{ 0 }, resignation{ 0 };
		std::array<int, 6> training{};
		std::array<int, 6> hexaco{};

		bool tied{ false }, following{ false }, waiting{ false }, standing{ false }, onDuty{ false };
		bool naked{ false }, armor{ false }, weapons{ false };
		bool respectful{ false }, silent{ false }, fight{ false }, walkOnFour{ false }, orgasmAllowed{ true };
		bool gag{ false }, blindfold{ false }, collar{ false }, cuffs{ false }, marked{ false }, branded{ false };
		int  gagKind{ -1 };    // the worn gag: 1 cloth, 2 ball, 3 ring, 4 log bit (DOM_ZAZ.GetGag order), 0 another gag, -1 none
		int  cuffsKind{ -1 };  // the cuffs order: 0 back .. 5 armbinder (CoD::Devices::Cuffs), -1 none
		bool plugAnal{ false }, plugVaginal{ false };

		// Amputator Framework Reborn (Amputator.esm), absent = all whole: limb ranks -1 whole, 0 hand/foot,
		// 1 forearm/lower leg, 2 upper arm/thigh (left arm, right arm, left leg, right leg)
		bool                amputator{ false };
		std::array<int, 4>  limbs{ -1, -1, -1, -1 };
		bool                regrowthPotion{ false };  // the player carries a Potion of Regrowth
	};

	// main thread only, all of them (the registry is not locked)
	bool IsPlayerSlave(RE::Actor* a_actor);  // alive and currently the player's captive (CoD::Registry::IsCaptive)
	// still in the first-capture dialogue: DOMMoodJustCaptured holds until that dialogue informs the captive
	// (DOM_Actor.InformIsCaptured -> the mood is reset)
	bool IsJustCaptured(RE::Actor* a_actor);
	// Fleeing/escape dialogue must remain visible instead of the slave panel.
	bool NeedsEscapeDialogue(RE::Actor* a_actor);
	View Read(RE::Actor* a_actor);
}
