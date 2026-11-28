#pragma once

// Diary of Mine 8.5.6f DOM_PlayerAlias (P <line>), the player's alias script, native: the player as a slaver - the
// ledger events of the slave trade (HasSold / HasBought / HasRansomed / ...: the player's slaver skills and counters
// in the player's own mind, the slave's kink, the training of the slaves and slavers who watch), the player's words
// (title, pronouns, bad / neutral name, gender by string), the location type, the self-cast of DoM's info / diary /
// menu spells, vampire feeding. The player as a slave (Simple Slavery, Submissive Lola, PlayerIsEnslaved ...) is not
// part of this mod (owner's decision 26.11). Contract: docs-core-contract.md. Main thread only.
namespace CoD::CorePlayer
{
	void Define();  // plugin load: shim handlers
	void OnGame();  // new game / load: the player's words and the location type are recomputed

	// --- the slave trade, as the other modules may report it (P 899-1011); a_slave may be nullptr (no captive) ----
	void HasSold(RE::Actor* a_slave, bool a_auction);
	void HasBought(RE::Actor* a_slave, bool a_auction);
	void HasRansomed(RE::Actor* a_slave);
	void HasWhored(RE::Actor* a_slave);
	void HasRecruited(RE::Actor* a_slave);
	void HasBroken(RE::Actor* a_slave);

	// --- the player's words (P 671-737) ---------------------------------------------------------------------------
	[[nodiscard]] int         PlayerSex();         // DOM_Actor.actorSex of the player: 0 male, 1 female, 4..7 by string
	[[nodiscard]] std::string PlayerTitle();       // "Master" / "Mistress" / a title set by string
	[[nodiscard]] std::string PlayerBadName();     // "bastard" / "bitch" / "bitchard"
	[[nodiscard]] std::string PlayerNeutralName(); // "guy" / "girl" / "person"
	[[nodiscard]] int         PlayerLocationType();  // P 687: 0 unknown, 1 dungeon, 2 city, 3 wilderness
}
