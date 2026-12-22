#pragma once

// The capture, as one native state machine (design: CAPTIVITY-SYSTEM 2.3):
//   Candidate -> Weakened / unaware -> (Struggle) -> Bound -> Committed
// One record per attempt, every step timed, one summary line in the log. Nothing in here waits on Papyrus: the key is
// read natively, the victim is bound in the frame the struggle ends, and the same NPC stays - no copy is ever made.
namespace CoD::Capture
{
	enum class How : std::uint8_t
	{
		Unconscious,  // knocked out, defeated, paralysed
		Asleep,
		FromBehind,   // did not notice the player
		Trusting,     // in love with the player
		Wounded,      // bleeding out
		ByForce,      // conscious and aware: weak enough (or overwhelmed) - the struggle decides
	};
	const char* Name(How a_how);

	void Define();   // settings, key binding (plugin load)
	void Install();  // kDataLoaded
	void OnGame();   // new game / load

	// why this actor cannot be taken right now ("" = it can). The same text is shown to the player.
	// a_fromDefeatMenu: asked from Acheron's Hunter's Pride menu, the one way to take an actor Acheron has defeated
	std::string Refusal(RE::Actor* a_target, bool a_fromDefeatMenu = false);
	// start an attempt on the actor (the key, the activation perk, another mod); false = refused
	bool Try(RE::Actor* a_target);
	bool TryFromDefeatMenu(RE::Actor* a_target);  // Hunter's Pride "Enslave" (Knockout::Choose)

	// What pressing the key on this actor would do right now, without doing it and without rolling anything
	// (the predator's eye draws this).
	struct Outlook
	{
		bool        possible{ false };  // false: reason says why not (follower, child, slave already, busy ...)
		How         how{ How::ByForce };
		bool        certain{ false };   // taken without a roll and without a struggle
		bool        struggle{ false };  // a struggle (QTE) would decide
		float       chance{ 0.0f };     // 0..1 that the attempt gets as far as binding (1 when certain)
		bool        seesPlayer{ false };
		std::string reason;
	};
	Outlook Peek(RE::Actor* a_target);

	// Asked before every attempt: an NPC that would see the abduction and raise the alarm (nullptr = nobody).
	void SetWitnessCheck(std::function<RE::Actor*(RE::Actor* a_victim)> a_check);
	// Told how every attempt ended: target, success, a short English reason ("captured", "broke free of the struggle" ...)
	void SetOutcomeListener(std::function<void(RE::Actor* a_target, bool a_done, std::string_view a_what)> a_listener);
	bool InProgress();
}
