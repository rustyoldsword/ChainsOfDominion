#pragma once

// "Predator's eye": when the player looks at an NPC that could be abducted, a small HUD mark shows how the abduction
// would go - an eye (sees you / does not / out cold) inside a ring of chain links filled by the chance - and an inner
// voice line in the diary's style when the situation changes ("Out cold. Nothing stands between us now.").
//
// Taken over from the Diary Of Mine Framework. There the eye sat on top of Diary of Mine's Papyrus (it asked DOM_Keys
// for the target's personality, served the rolls and watched the abduction key itself). Here the capture is native, so:
//  - what the mark shows is CoD::Capture::Peek(target): certain prey = the full pulsing ring, otherwise the ring is
//    filled by the chance, and a target that cannot be taken shows the empty ring with the reason as the voice line;
//  - the key is not read: CoD::Capture binds it. The eye is told how an attempt ended (SetOutcomeListener: the ring
//    bursts or its links scatter, with the reason) and shows the closing ring while an attempt is running;
//  - the witness search (who of the victim's crime faction or family would see it - one walk over the cell in one
//    frame) is the check CoD::Capture asks before every attempt (SetWitnessCheck), and the eye uses the same search;
//  - the chance of a target that sees the player already includes DoM's isOverwhelmed roll against its personality
//    (Wilfulness, Toughness, Smartness, Submissivity, Honesty): CoD::Capture::Peek computes it, the eye only shows it.
// No Papyrus is called or registered.
namespace DOMFW::Prey
{
	void Define();   // plugin load: the settings (page "Chains of Dominion", section "Predator's eye")
	void Install();  // kDataLoaded, after the forms: HUD element, witness check, outcome listener
	void Tick();     // main thread, every ~100 ms
	void Reset();    // new game / load

	// The NPC that would see an abduction of a_victim and raise the alarm (nullptr = nobody). Main thread.
	RE::Actor* Witness(RE::Actor* a_victim);
}
