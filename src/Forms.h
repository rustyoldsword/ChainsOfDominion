#pragma once

// Every form of the content plugins is addressed by EditorID through Data\SKSE\Plugins\ChainsOfDominion\forms.json
// (generated per Diary of Mine version by tools\gen_forms.py). FormIDs appear nowhere in the C++: when a new DoM
// version moves a record, only the generated table changes. The table also carries the script property bindings of
// the plugin (VMAD), so native code can name a form exactly as the original Papyrus did: Prop("DOM_Core", "DOMFollowMode").
namespace CoD::Forms
{
	bool Load();  // kDataLoaded; false = the content master is not loaded

	// by EditorID, any plugin of the table; nullptr and one log line when unknown or not loaded
	RE::TESForm* Find(std::string_view a_editorID);

	template <class T>
	T* Get(std::string_view a_editorID)
	{
		auto* form = Find(a_editorID);
		return form ? form->As<T>() : nullptr;
	}

	// the form a script property is bound to in the plugin (same for every record the script is attached to)
	RE::TESForm*              Prop(std::string_view a_script, std::string_view a_property);
	std::vector<RE::TESForm*> PropList(std::string_view a_script, std::string_view a_property);

	template <class T>
	T* PropAs(std::string_view a_script, std::string_view a_property)
	{
		auto* form = Prop(a_script, a_property);
		return form ? form->As<T>() : nullptr;
	}

	// the quest a core script is attached to (DOM_Keys -> DOM02Topic): the object Papyrus calls are dispatched to
	RE::TESQuest* Home(std::string_view a_script);

	// quest aliases that carry an alias script (DOM_Actor: the 128 slave slots and the 33 slaver slots)
	struct Slots
	{
		RE::TESQuest*              quest{ nullptr };
		std::vector<std::uint32_t> aliases;
	};
	std::vector<Slots> AliasSlots(std::string_view a_script);

	// alias ids of a script property that holds quest aliases (DOM_SlaveManager.actorAliases: slave001..128 in order)
	std::vector<std::int32_t> PropAliasIDs(std::string_view a_script, std::string_view a_property);

	// EditorID of a form of the table ("" when it is not one of ours)
	std::string_view NameOf(const RE::TESForm* a_form);

	// --- factions, read and written the way Papyrus sees them -----------------------------------------------
	// The engine's virtual Actor::IsInFaction / IsDead are hooked by other DLLs in this load order and have answered
	// wrongly for a living captive, so the faction list and the life state are read directly.
	std::optional<int> FactionRank(RE::Actor* a_actor, const RE::TESFaction* a_faction);
	bool               InFaction(RE::Actor* a_actor, const RE::TESFaction* a_faction);
	void               SetFaction(RE::Actor* a_actor, RE::TESFaction* a_faction, int a_rank);  // add or set rank
	void               RemoveFaction(RE::Actor* a_actor, RE::TESFaction* a_faction);
	bool               IsDeadState(RE::Actor* a_actor);

	// Papyrus Actor.StopCombatAlarm: out of combat AND the alarm (the anger at the player an assault leaves) cleared.
	// CommonLib's Actor::StopAlarmOnActor() clears no alarm (it only ends the interrupt package and the head-track), and
	// Actor::StopCombat() keeps it: a captive taken through Acheron fought the player again the moment Acheron let her
	// go (18.12). Main thread.
	void StopCombatAlarm(RE::Actor* a_actor);
}
