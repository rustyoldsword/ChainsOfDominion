#pragma once

// Diary of Mine 8.5.6f DOM_Keys (the hot keys, the wheel / message menus and the orders they end in) done natively:
// every DOM_Keys native the other modules do not own. The menus are DoM's own: UIExtensions' wheel menu when
// "WheelIsDefaultMenu" is on and UIExtensions is installed, else DoM's Message forms (DOM_Keys properties); the chosen
// option runs the same order DoM ran. An order DoM routes to another script (DOM_Actor, DOM_Interactor, DOM_PAH,
// DOM_Core, DOM_BurlapSack) goes to that script's native handler by a queued Papyrus call. Contract:
// docs-core-contract.md (DOM_Keys section, K <line> = DOM_Keys.psc line). Main thread only.
namespace CoD::CoreKeys
{
	void Define();   // plugin load: shim handlers and the hot keys (Input::Bind)
	void OnGame();   // new game / load: an open menu, the selections and the last action target are forgotten

	// the abduction's helpers (Capture.cpp): main thread
	void AnimKnockout(RE::Actor* a_victim);                           // K 10508 AnimKnockout: SetUnconscious, calmed, knocked-out idles
	bool WitnessAlarm(RE::Actor* a_witness, RE::Actor* a_victim);     // K 10343-10347: the witness found yells for help
	bool WitnessRescue(RE::Actor* a_victim, bool a_check);            // K 10268 isRescuedByWitness (search + alarm)

	// the menus behind the slave panel's buttons that have no native page (legacy\Actions.cpp routes): main thread
	void MenuKiss(RE::Actor* a_actor);        // DOMDoKissMenu
	void MenuInspect(RE::Actor* a_actor);     // DOMDoInspectMenu
	void MenuAttention(RE::Actor* a_actor);   // DOMDoAttentionMenu
	void MenuDrink(RE::Actor* a_actor);       // DOMDoDrinkThis
	bool LeashFramework();                    // Leash.esm / Leash.esp loaded (DOM_Core 1506 DOM_HasLeash)
	void Leash(RE::Actor* a_actor, int a_type);  // one choice of the leash wheel (K 4831): 0..4 leash types, 5 to an actor, 6 to the spot, 7 unleash
	void MenuBathing(RE::Actor* a_actor);     // DOMDoUpkeeping 0 -> ShowDOMBathingMenu
	void MenuSex(RE::Actor* a_actor);         // DOMDoSexMenu
	void MenuRape(RE::Actor* a_actor);        // DOMDoRapeMenu
	void MenuFollowTarget(RE::Actor* a_actor);  // DOMDoUpkeeping 4 -> DOMDoFollowTarget
	void Favor(RE::Actor* a_actor);           // DOMDoFavor
	void PutInBag(RE::Actor* a_actor);        // DOMDoPutInBag
	void SetOrgasmStatus(RE::Actor* a_actor); // DOMDoSetOrgasmStatus
	void GroupMenu(int a_which);              // 0 order, 1 status, 2 abuse, 3 training, 4 clothes, 5 upkeep, 6 attention
}
