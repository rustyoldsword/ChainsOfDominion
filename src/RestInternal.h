#pragma once

// Shared by the Rest*.cpp / Actor{Drinks,Sack,Leash,Friends,Marks,Routes}.cpp files only (other modules use Rest.h).
#include "Mind.h"
#include "MindState.h"
#include "Registry.h"
#include "Rest.h"
#include "Shim.h"

namespace CoD::Rest::Detail
{
	using C = Shim::Call;

	// --- co-save helpers ('REST' v1: one section per part, each with its own count) ----------------------------------
	struct Writer
	{
		SKSE::SerializationInterface* s;
		template <class T>
		void operator()(const T& a_value)
		{
			s->WriteRecordData(&a_value, sizeof(T));
		}
		void Str(const std::string& a_text)
		{
			const auto n = static_cast<std::uint32_t>(a_text.size());
			s->WriteRecordData(&n, sizeof(n));
			if (n) {
				s->WriteRecordData(a_text.data(), n);
			}
		}
	};
	struct Reader
	{
		SKSE::SerializationInterface* s;
		bool                          ok{ true };
		template <class T>
		void operator()(T& a_value)
		{
			ok = ok && s->ReadRecordData(&a_value, sizeof(T)) == sizeof(T);
		}
		void Str(std::string& a_text)
		{
			std::uint32_t n = 0;
			(*this)(n);
			if (!ok || n > 4096) {
				ok = false;
				return;
			}
			a_text.resize(n);
			ok = n == 0 || s->ReadRecordData(a_text.data(), n) == n;
		}
		// a saved FormID of a reference: 0 when the plugin that held it is gone
		RE::FormID Id(RE::FormID a_saved)
		{
			RE::FormID now = 0;
			return a_saved && s->ResolveFormID(a_saved, now) ? now : 0;
		}
	};

	// --- the parts (each Define registers its shim handlers) -------------------------------------------------------
	void DefineDrinks();     // ActorDrinks.cpp
	void DefineSack();       // ActorSack.cpp
	void DefineLeash();      // ActorLeash.cpp
	void DefineFriends();    // ActorFriends.cpp
	void DefineMarks();      // ActorMarks.cpp
	void DefineRoutes();     // ActorRoutes.cpp (DOM_Actor routes, getters, the order bus additions)
	void DefineInteractor(); // RestInteractor.cpp
	void DefineAnimator();   // RestAnimator.cpp
	void DefineGenerator();  // RestGenerator.cpp
	void DefineDiary();      // RestDiary.cpp
	void DefineMcm();        // RestMcm.cpp
	void DefineWidget();     // RestWidget.cpp
	void DefineSlavers();    // RestSlavers.cpp (DOM_SlaverManager, the farmhand / SBC fragments)
	void DefineFragments();  // RestFragments.cpp (notes, oath, Drela, DOM_Mind leftovers)
	void DefineGrab();       // RestGrab.cpp (the inspection / grab, the bathers, the hose, an NPC's dress / undress)
	void DefinePersona();    // RestPersona.cpp (the personality files, memories, journals, the HSH home cell)

	void SaveSack(Writer& w);
	bool LoadSack(Reader& r);
	void RevertSack();
	void SaveFriends(Writer& w);
	bool LoadFriends(Reader& r);
	void RevertFriends();
	void SaveMarks(Writer& w);
	bool LoadMarks(Reader& r);
	void RevertMarks();
	// RestPersona.cpp: DOM_Actor.hsh_home_cell, its own record 'RHSH' v1 (an older build skips it)
	void SaveHome(SKSE::SerializationInterface* a_serde);
	void LoadHome(SKSE::SerializationInterface* a_serde, std::uint32_t a_version);
	void RevertHome();
	void SaveLeash(Writer& w);
	bool LoadLeash(Reader& r);
	void RevertLeash();

	void TickMarks();    // the timed fade of the marks (A 16142 HandleSlappedOnUpdate)
	void TickLeash();    // the magic leash effects (DOMMagicLeashEffect.OnUpdate)
	void OnGameSack();   // the sack perk, victims whose sack is gone
	void OnGameSlavers();  // the recruit perk; the slavers of the loaded save get / keep their DoM actor state
	void TickSlavers();    // RestSlavers.cpp: a dead slaver or one whose slot was emptied leaves (every ~2 s)
	void OnGameGrab();    // RestGrab.cpp: what the captives felt in a grab that did not end
	void OnGamePersona();  // RestPersona.cpp: the HSH home cells of the last game
	void OnGameAnimator(); // RestAnimator.cpp: the free camera is off after a load
	void OnGameRoutes();   // ActorRoutes.cpp: the dual-animation partners of the last game

	// one line per part at data load
	void InstallSlavers();

	// helpers used by several parts
	RE::Actor*  Player();
	RE::TESForm* CoreForm(std::string_view a_property);  // a DOM_Core property (the form DoM's own code named)
	RE::Actor*   ScriptActor(C& c, std::size_t a_index);   // a DOM_Actor / Actor argument: the actor
	float        AnimSpeed();                               // DOM01.anim_speed_sec (DOM_MCM stores it x 100)
	// Descriptions.json (DOM_Generator.ReadDescriptionsFile 3928): a stringList / intList by key, read once, any type
	// tolerated (an entry that is not a string is ""), empty when the key or the file is missing (RestGenerator.cpp)
	const std::vector<std::string>&  DescList(std::string_view a_key);
	const std::vector<std::int32_t>& DescIntList(std::string_view a_key);
	// DOM_Generator.GetFriendshipString (G 4030): malerelation / femalerelation by type, the last one past the end
	std::string RelationName(RE::Actor* a_actor, int a_type);
	// DOM_Generator.GetTrainingFactionByIndex (G 5717): the EditorID of the n-th training faction (submission past the end)
	const char* TrainingFactionName(int a_index);
	// DOM_Interactor.IncreaseArousal (I 223) for anyone: the arousal of SexLab Aroused / OSL by the facet (RestInteractor.cpp)
	void NpcIncreaseArousal(RE::Actor* a_target, RE::Actor* a_abuser, float a_amount, std::string_view a_facet);
	// DOM_Interactor.SendNotificationOrder (I 3270-ish) of an actor with or without a mind
	void OrderLine(RE::Actor* a_target, const std::string& a_text);
	int          FacetRank(RE::Actor* a_actor, std::string_view a_faction);  // GetFactionRank, 0 for non-members
	int          RelationshipRank(RE::Actor* a_actor, RE::Actor* a_other);    // Actor.GetRelationshipRank (4 lover .. -4 archnemesis)
	// A 3078 OnOrderDrinkThis (ActorDrinks.cpp): the order "DrinkThis" of the bus - alcohol, a narcotic or a potion
	void OnOrderDrinkThis(RE::Actor* a_slave, RE::Actor* a_abuser, const std::string& a_type);
	// the DOM_Actor script object of a captive (for natives whose return type is DOM_Actor)
	RE::BSTSmartPointer<RE::BSScript::Object> ActorScript(RE::Actor* a_actor);
	// a call of a DOM_Actor native on a captive's alias (queued on the VM): the content's own entry, for the few
	// functions whose C++ sits inside another file's anonymous namespace (farmhand fragments)
	template <class... Args>
	bool CallActorScript(RE::Actor* a_actor, const char* a_function, Args... a_args);
	bool DispatchOnAlias(RE::Actor* a_actor, const char* a_function, RE::BSScript::IFunctionArguments* a_args);

	template <class... Args>
	bool CallActorScript(RE::Actor* a_actor, const char* a_function, Args... a_args)
	{
		return DispatchOnAlias(a_actor, a_function, RE::MakeFunctionArguments(std::move(a_args)...));
	}
}
