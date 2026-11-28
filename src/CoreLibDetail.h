#pragma once

// Internal to CoreLib.cpp / CoreInfo.cpp (Diary of Mine 8.5.6f DOM_Core, C <line>).
#include "CoreLib.h"
#include "Forms.h"
#include "Shim.h"

namespace CoD::Mind
{
	struct Mind;
}

namespace CoD::CoreLib::detail
{
	using C = Shim::Call;

	RE::Actor*      Player();
	RE::TESFaction* Fac(std::string_view a_editorID);                    // a faction of DiaryOfMine.esm by EditorID
	template <class T>
	T* Prop(std::string_view a_property);                                // a DOM_Core script property
	RE::TESForm*    FromFile(RE::FormID a_local, std::string_view a_plugin);  // soft: nullptr when the plugin is absent
	bool            Loaded(std::string_view a_plugin);

	RE::Actor*  ScriptActor(C& a_call, std::size_t a_index);  // a DOM_Actor / DOM_Mind argument -> the actor of its alias
	Mind::Mind* MindOf(RE::Actor* a_actor);                    // the captive's mind, nullptr otherwise
	int         ActorSex(RE::Actor* a_actor);                  // DOM_Actor.actorSex (mind) or the leveled base's sex
	std::string Name(RE::Actor* a_actor);
	bool        HasKw(RE::Actor* a_actor, std::string_view a_property);  // HasKeyword(DOM_Core.<property>)

	// isA* (C 3553-3688) and the other mods' slave factions (soft)
	bool IsAnActor(RE::Actor* a_actor);          // DOMActorFaction
	bool IsAnActorOrASlave(RE::Actor* a_actor);  // C 3602
	bool IsAHouseSlave(RE::Actor* a_actor);      // C 3570 (Home Sweet Home)
	bool IsPahSlave(RE::Actor* a_actor);         // DOM_PAH.isPAHSlave
	bool IsPahSlaver(RE::Actor* a_actor);
	bool IsZazSlave(RE::Actor* a_actor);
	bool IsZazSlaver(RE::Actor* a_actor);
	bool IsHshNpcSlave(RE::Actor* a_actor);
	bool IsAygasSlave(RE::Actor* a_actor);
	bool IsFleeing(RE::Actor* a_actor);          // C 3582

	// Descriptions.json stringList (DOM_Generator's description tables), read once
	std::string DescAt(std::string_view a_list, int a_index, std::string_view a_fallback);
	std::size_t DescCount(std::string_view a_list);

	// the DoM training statistics of anyone (the mind's TRAINING_Stats, else the factions as DOM_Core.NPCTrainingMessage)
	std::array<int, 35> TrainingCounters(RE::Actor* a_actor);  // DOM_Generator.GetNPCTrainingCounters 6988
	int DateInDays(RE::Actor* a_actor, const char* a_days, const char* a_months, const char* a_years);  // C 6149

	void Hud(const std::string& a_text);                          // DOM_Core.HudNotification
	void Notification(int a_level, const std::string& a_msg, bool a_isPlayer);  // SendNotification* 7109-7185

	void DefineInfo();  // CoreInfo.cpp
}

namespace CoD::CoreLib::detail
{
	template <class T>
	T* Prop(std::string_view a_property)
	{
		auto* form = Forms::Prop("DOM_Core", a_property);
		return form ? form->As<T>() : nullptr;
	}
}
