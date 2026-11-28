#pragma once

// NPCs lying down by another mod's hand: knocked out by Knockout Extensions (unconscious; only that mod's own wake-up
// stands them up properly - woken any other way they copy the player's movement) and defeated by Acheron (a bleedout
// Acheron owns). Before this mod acts on such an NPC it is handed back the way its own mod does it.
namespace CoD::Knockout
{
	void Probe();  // kDataLoaded

	[[nodiscard]] bool IsDefeated(RE::Actor* a_actor);    // Acheron
	[[nodiscard]] bool IsKnockedOut(RE::Actor* a_actor);  // unconscious while Knockout Extensions is installed
	// 1 woken / rescued, 0 neither knocked out nor defeated, -1 it is and could not be woken (leave it alone)
	std::int32_t Wake(RE::Actor* a_actor);
	// not yet fully on its feet after a wake-up
	[[nodiscard]] bool IsGettingUp(RE::Actor* a_actor);

	// the menu on a downed NPC (knocked-out menu, Acheron's Hunter's Pride options)
	enum class Choice : std::int32_t { Enslave = 0, TieUp = 1, Sack = 2, Hire = 3, WakeUp = 4 };
	bool Choose(RE::Actor* a_target, Choice a_choice);
}
