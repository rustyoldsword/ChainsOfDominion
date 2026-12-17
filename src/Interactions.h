#pragma once

// The entry points of the mind's interactions: Diary of Mine 8.5.6f DOM_Actor (Interact_Punish 17090, Interact_Praise
// 17026, StartScolding 12918, StartThreatening 12838, StartComfortingWith 12804, StartFlattering(With) 12742,
// StartInsulting(With) 12773, StartPromising 12822, the respectful / walk-on-four orders, OnHit 1791, CorrectBehaviour
// 13470), DOM_Keys (DOMDoFlatter, DOMDoInsult, DOMDoPraise, DOMDoScold, DOMDoBeRespectful, DOMDoBeSilent,
// DOMDoFightForMe, DOMDoWalkOnFour), DOM_Interactor (Interact_Punish / Interact_Praise / Interact_PunishWithTag for a
// captive) and DOM_Core (the chat adjustments, SetAsVictim). The mind side is in MindInteract.cpp / MindLife.cpp.
// Contract: docs-mind2-contract.md. Main thread only.
namespace CoD::Interactions
{
	void Define();   // plugin load: shim handlers
	void Install();  // kDataLoaded: PunishmentTypes.json / PraisingTypes.json
	void OnGame();   // new game / load: per-captive hit state and the victim are cleared

	// --- orders, as the dialogue, the hotkeys and the slave panel give them (captives with a mind) -----------------
	// "" = DoM's defaults; a_tag: the sex tags of a "rape" punishment
	void Punish(RE::Actor* a_slave, RE::Actor* a_abuser, const std::string& a_reason, const std::string& a_type, const std::string& a_tag = {});
	void Praise(RE::Actor* a_slave, RE::Actor* a_abuser, const std::string& a_reason, const std::string& a_type);
	void Scold(RE::Actor* a_slave, RE::Actor* a_abuser, const std::string& a_reason);
	void Threaten(RE::Actor* a_slave, RE::Actor* a_abuser, const std::string& a_reason);  // "" = her next punishment reason
	void Comfort(RE::Actor* a_slave, RE::Actor* a_abuser, const std::string& a_type);
	void Flatter(RE::Actor* a_slave, RE::Actor* a_abuser, const std::string& a_type);   // "" = the best one for her
	void Insult(RE::Actor* a_slave, RE::Actor* a_abuser, const std::string& a_type);    // "" = the best one for her
	void Promise(RE::Actor* a_slave, RE::Actor* a_abuser, const std::string& a_oath);   // "" = the one she was promised, or freedom
	void ToggleRespectful(RE::Actor* a_slave);
	void ToggleSilent(RE::Actor* a_slave);
	void ToggleFightForMe(RE::Actor* a_slave);
	void ToggleWalkOnFour(RE::Actor* a_slave);

	// PunishmentTypes.json / PraisingTypes.json as read at Install (JsonUtil.PathMembers order = key order), for the
	// DOM_Core GetJSON*Type* getters (CoreLib.cpp)
	struct JsonType
	{
		std::string key, name, desc, text, anim, animBounded, tat, tatBounded;
	};
	std::vector<JsonType> JsonTypes(bool a_punish);
}
