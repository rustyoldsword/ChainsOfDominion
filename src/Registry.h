#pragma once

// The registry is the single source of truth about every person the mod knows (design: CAPTIVITY-SYSTEM 2.1).
//
// Sheet: Diary of Mine keeps a person's whole state as faction ranks (259 factions). Here the ranks live in the
// registry, in the SKSE co-save. Only the factions the ENGINE reads - the 145 used by dialogue, package, perk and
// effect conditions (forms.json "projected_factions") - are mirrored into the game, at the moment they change; the
// rest never touch the actor. Ported code therefore reads and writes ranks exactly where the Papyrus did
// (SetRank / Rank / Remove instead of SetFactionRank / GetFactionRank / RemoveFromFaction).
//
// Captive: what a capture took and must give back (original AI values, the Respawn flag, home quests), where and
// when it happened, and the current behaviour.
namespace CoD::Registry
{
	enum class Behaviour : std::uint8_t
	{
		None = 0,
		Tied,        // bound on the spot
		Follow,
		Wait,
		Sandbox,     // waits and wanders
		Pose,
		Work,
		Caged,
		Fleeing,
		Bagged,
		Chained,     // as tied, no escape (DOMActionTied rank 2)
		Restrained,  // on a post, cross, wheel, pillory, in a cage (DOMActionTied rank 3)
		// the DoM states owned by ActorAlias (ActorBehaviours.cpp); Captivity::SetBehaviour hands them to its extension
		Masturbate,   // masturbate (DOMActionMasturbating 1)
		Sweep,        // clean_house (DOMActionSweeping)
		Jail,         // jail_stand / jail_sandbox / jail_restrained / jail_travel (DOMActionJailed)
		Guard,        // guard (DOMActionGuard)
		Travel,       // travel (DOMActionTravel)
		OnDuty,       // on_duty / on_duty_clean / on_duty_work / on_duty_restrained / on_duty_overseer (DOMActionOnDuty)
		FollowOther,  // follow_trainer / follow_target (DOMActionFollowing 2 / 3)
		RunAway,      // running_away (DOMActionFleeing 3)
		Furniture,    // restrained_in_furniture (DOMActionTied 4)
		Training      // punishing / fetch_trainee / punish_trainee (DOMActionPunishing)
	};
	const char* Name(Behaviour a_behaviour);

	enum Flag : std::uint32_t
	{
		kKept = 1 << 0,            // the NPC itself, never a copy
		kRespawnCleared = 1 << 1,  // we cleared its own base's Respawn flag
		kOriginals = 1 << 2,       // the four AI values before the capture are known
		kSharedBase = 1 << 3,      // its base is shared with other NPCs: nothing may be written to the base
		kTeammateBefore = 1 << 4,
		kCaptive = 1 << 5,         // currently the player's captive (a sheet can outlive that)
		kClothesInit = 1 << 6,     // the clothing orders got DoM's defaults for a new slave (Clothes.cpp)
		kAllyByBind = 1 << 7,      // Captivity::Bind put her into DunPlayerAllyFaction (she was not in it): undone if not taken
		// a recruited slaver of the player (DOM_SlaverManager, RestSlavers.cpp): a DoM actor with an alias state, a mind
		// (is_slaver) and a behaviour like a captive, but no captive (SM 387-390 AfterAssign(isSlave = false)). Its alias
		// is a slaver slot of DOM01 (aliasQuest / aliasID / targetAliasID). Set on recruit, cleared on release.
		kSlaver = 1 << 8
	};

	struct Person
	{
		RE::FormID   ref{ 0 };
		std::uint32_t flags{ 0 };
		float        capturedDay{ 0.0f };
		RE::FormID   cell{ 0 };
		float        aggression{ 0.0f }, confidence{ 0.0f }, assistance{ 0.0f }, morality{ 0.0f };
		Behaviour    behaviour{ Behaviour::None };
		RE::FormID   aliasQuest{ 0 };   // the content quest whose alias holds the captive (packages, dialogue)
		std::int32_t aliasID{ -1 };
		std::int32_t targetAliasID{ -1 };  // the slot's own target alias (follow / travel target of its package)
		std::string  pose;                 // animation event of the pose the captive is held in (tied, cowering)
		RE::FormID   crimeFaction{ 0 };    // crime faction before the capture
		std::vector<RE::FormID>                       homeQuests;
		std::unordered_map<RE::FormID, std::int16_t>  ranks;   // faction -> rank; absent = not a member
		RE::FormID   bag{ 0 };        // the slave's bundle: a DOMInventoryBag container placed in DoM's hidden cell (PERS v2)
		RE::FormID   oldOutfit{ 0 };  // the outfit taken off its own base, given back on release (PERS v2)
		std::vector<std::pair<RE::FormID, std::uint32_t>> roles;  // quest + alias id it was cleared from, given back on release (PERS v3)

		[[nodiscard]] bool Is(Flag a_flag) const { return (flags & a_flag) != 0; }
	};

	bool LoadTables();  // kDataLoaded, after Forms::Load: the projected faction set

	// --- sheet (main thread) ---
	inline constexpr int kNotMember = -2;  // what Papyrus GetFactionRank answers for a non-member
	int  Rank(RE::Actor* a_actor, RE::TESFaction* a_faction);
	int  Rank(RE::Actor* a_actor, std::string_view a_editorID);
	bool In(RE::Actor* a_actor, RE::TESFaction* a_faction);
	bool In(RE::Actor* a_actor, std::string_view a_editorID);
	void SetRank(RE::Actor* a_actor, RE::TESFaction* a_faction, int a_rank);
	void SetRank(RE::Actor* a_actor, std::string_view a_editorID, int a_rank);
	void Remove(RE::Actor* a_actor, RE::TESFaction* a_faction);
	void Remove(RE::Actor* a_actor, std::string_view a_editorID);
	bool Projected(const RE::TESFaction* a_faction);
	void Project(RE::Actor* a_actor);  // write every projected rank of the sheet to the actor again (after load)

	// --- captives (main thread) ---
	Person* Find(RE::FormID a_ref);
	Person* Find(RE::Actor* a_actor);
	Person& Ensure(RE::Actor* a_actor);
	bool    IsCaptive(RE::Actor* a_actor);
	bool    IsSlaver(RE::Actor* a_actor);  // kSlaver: a recruited slaver with its DoM actor state (not the roster test)
	void    Forget(RE::FormID a_ref);
	std::vector<RE::FormID> Captives();
	std::vector<RE::FormID> SlaverIDs();  // the people with kSlaver
	std::size_t             Count();

	// --- co-save ---
	void Save(SKSE::SerializationInterface* a_serde);
	void Load(SKSE::SerializationInterface* a_serde, std::uint32_t a_version, std::uint32_t a_length);
	void Revert();
	void OnPostLoad();  // re-protect kept captives, drop the gone, project sheets

	float DaysPassed();
}
