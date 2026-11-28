#pragma once

#include "Slave.h"

// The slave panel's actions. Every button keeps the name of the Diary of Mine menu function it stood for (DOM_Keys.DOMDo*)
// and the wheel choices that led to it; a native router maps (function, first choice) to code of this plugin
// (CoD::Captivity / CoD::Knockout). Nothing here calls a Diary of Mine script. An action without a route stays in the
// panel, greyed, and says "Not ported yet"; the full list is in PORT-NOTES.md.
// The Body tab ("AMP:*") calls Amputator Framework Reborn by name, as before.
namespace DOMFW::Actions
{
	enum class Kind
	{
		Button,  // runs and closes the dialogue
		More,    // as Button; in Diary of Mine the last choice came from one of its wheels (none of these is ported)
		Toggle,  // runs in place, the panel stays open
		Choice   // one option of a row (distances); runs in place
	};

	struct Action
	{
		const char*      id;     // also the icon file: Data/Interface/ChainsOfDominion/icons/<id>.png
		const char*      label;
		const char*      tip;
		const char*      func;   // router key: the DOM_Keys function this button stood for; takes the slave unless noActor
		std::vector<int> choices;  // router key: the first one; a second one is a detail (pose index)
		Kind             kind{ Kind::Button };
		bool             danger{ false };
		bool             confirm{ false };
		bool             noActor{ false };
		bool (*on)(const Slave::View&){ nullptr };           // Toggle / Choice: current state
		const char* (*blocked)(const Slave::View&){ nullptr };  // reason it cannot run now, or nullptr
		bool             ported{ true };  // false: no native route yet (set from the router when the table is built)
	};

	struct Section
	{
		const char*         title;
		std::vector<Action> actions;
		bool                row{ false };  // options in one row (distances)
	};

	struct Tab
	{
		const char*          id;
		const char*          label;
		const char*          title;
		const char*          tip;
		std::vector<Section> sections;
	};

	const std::vector<Tab>&    Tabs();
	const std::vector<Action>& Commands(const Slave::View& a_view);  // the command bar, resolved for the slave's state

	// why the action cannot run now ("Not ported yet", or its own reason), or nullptr; any thread (reads only its arguments)
	const char* Blocked(const Action& a_action, const Slave::View& a_view);

	// render thread: queue the action; the main thread runs it (after the dialogue closes, unless it stays open)
	void Request(const Action& a_action, RE::ActorHandle a_target, std::uint64_t epoch);
	void Reset();     // new game / load
	bool InFlight();  // a request is waiting, or an Amputator call has not answered yet
	void Tick();      // main thread: runs requests waiting for the dialogue to close

	// The knocked-out menu goes through the same router (function "KO"): 0 enslave, 1 tie up, 2 sack, 3 hire, 4 wake up
	// (the numbers of CoD::Knockout::Choice), 5 untie an NPC tied up as a stranger.
	inline constexpr int kKoUntie = 5;
	bool KnockedOutRouted(int a_choice);                                           // any thread (static table)
	bool RunKnockedOut(RE::Actor* a_target, int a_choice, const char* a_label);  // main thread

	void LogCoverage();  // kDataLoaded: one line, how many panel actions have a native route
}
