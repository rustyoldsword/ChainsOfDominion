#pragma once

// Compatibility layer for the modules taken over from the old Diary Of Mine Framework (namespace DOMFW): they keep
// asking DOMFW::Forms as before, and the answers now come from the new tables (forms by EditorID) and from the
// registry (ranks that live only there). New code uses CoD::Forms / CoD::Registry directly.
namespace DOMFW::Forms
{
	struct Trait
	{
		const char*     name;
		RE::TESFaction* faction{ nullptr };
	};

	struct Mood
	{
		const char*     name;
		RE::TESFaction* faction{ nullptr };
	};

	struct DomForms
	{
		RE::TESQuest* keysQuest{ nullptr };  // DOM02Topic

		RE::TESFaction* playerSlave{ nullptr };
		RE::TESFaction* actor{ nullptr };
		RE::TESFaction* tied{ nullptr };
		RE::TESFaction* following{ nullptr };
		RE::TESFaction* waiting{ nullptr };
		RE::TESFaction* onDuty{ nullptr };
		RE::TESFaction* fleeing{ nullptr };
		RE::TESFaction* naked{ nullptr };
		RE::TESFaction* wearArmor{ nullptr };
		RE::TESFaction* holdWeapons{ nullptr };
		RE::TESFaction* respectful{ nullptr };
		RE::TESFaction* silent{ nullptr };
		RE::TESFaction* fightForPlayer{ nullptr };
		RE::TESFaction* walkOnFour{ nullptr };
		RE::TESFaction* noOrgasm{ nullptr };
		RE::TESFaction* marks{ nullptr };
		RE::TESFaction* brand{ nullptr };

		RE::TESFaction* submission{ nullptr };
		RE::TESFaction* fear{ nullptr };
		RE::TESFaction* respect{ nullptr };
		RE::TESFaction* resignation{ nullptr };
		std::array<Trait, 6>  training{ { { "Humiliation" }, { "Anger" }, { "Pose" }, { "House" }, { "Combat" }, { "Work" } } };
		std::array<Trait, 6>  hexaco{ { { "Honesty" }, { "Emotionality" }, { "Extraversion" }, { "Agreeableness" }, { "Conscientiousness" }, { "Openness" } } };
		std::array<Mood, 11>  moods{ { { "Just captured" }, { "Neutral" }, { "Angry" }, { "Afraid" }, { "Happy" }, { "Ashamed" }, { "Sad" }, { "In shock" }, { "Broken" }, { "Loyal" }, { "In love" } } };

		// Prey (predator's eye): the generated personality the abduction chance is read from
		RE::TESFaction* personality{ nullptr };  // DOMHasPersonality
		RE::TESFaction* wilful{ nullptr };
		RE::TESFaction* tough{ nullptr };
		RE::TESFaction* smart{ nullptr };
		RE::TESFaction* submissive{ nullptr };

		// the worn-restraint keywords moved to CoD::Devices (Devices.h)
	};

	const DomForms& Get();
	bool            Load();  // kDataLoaded, after CoD::Forms::Load

	// rank as the content sees it: the registry first (ranks kept only there), then the actor's own faction list
	std::optional<int> FactionRank(RE::Actor* a_actor, const RE::TESFaction* a_faction);
	bool               InFaction(RE::Actor* a_actor, const RE::TESFaction* a_faction);
	bool               IsDeadState(RE::Actor* a_actor);
}
