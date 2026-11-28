#include "Forms.h"

#include "../Forms.h"
#include "../Registry.h"

namespace DOMFW::Forms
{
	namespace
	{
		DomForms g_forms;

		RE::TESFaction* Fact(const char* a_editorID) { return CoD::Forms::Get<RE::TESFaction>(a_editorID); }
	}

	const DomForms& Get() { return g_forms; }

	bool Load()
	{
		auto& f = g_forms;
		f.keysQuest = CoD::Forms::Get<RE::TESQuest>("DOM02Topic");
		if (!f.keysQuest) {
			return false;
		}
		f.playerSlave = Fact("DOMPlayerSlaveFaction");
		f.actor = Fact("DOMActorFaction");
		f.tied = Fact("DOMActionTied");
		f.following = Fact("DOMActionFollowing");
		f.waiting = Fact("DOMActionWaiting");
		f.onDuty = Fact("DOMActionOnDuty");
		f.fleeing = Fact("DOMActionFleeing");
		f.naked = Fact("DOMShouldBeNaked");
		f.wearArmor = Fact("DOMShouldWearArmor");
		f.holdWeapons = Fact("DOMShouldHoldWeapons");
		f.respectful = Fact("DOMShouldBeRespectful");
		f.silent = Fact("DOMShouldBeSilent");
		f.fightForPlayer = Fact("DOMShouldFightForPlayer");
		f.walkOnFour = Fact("DOMShouldWalkOnFour");
		f.noOrgasm = Fact("DOMShouldBeNoOrgasm");
		f.marks = Fact("DOMActorHasTatsMarks");
		f.brand = Fact("DOMActorHasTatsBrand");

		f.submission = Fact("DOMTrainSubmission");
		f.fear = Fact("DOMTrainFear");
		f.respect = Fact("DOMTrainRespect");
		f.resignation = Fact("DOMTrainResignation");
		static constexpr const char* training[] = { "DOMTrainHumiliation", "DOMTrainAnger", "DOMTrainPose", "DOMTrainHouse", "DOMTrainCombat", "DOMTrainWorking" };
		static constexpr const char* hexaco[] = { "DOMTraitHonesty", "DOMTraitEmotionality", "DOMTraitExtraversion", "DOMTraitAgreeableness",
			"DOMTraitConscientiousness", "DOMTraitOpenness" };
		static constexpr const char* moods[] = { "DOMMoodJustCaptured", "DOMMoodNeutral", "DOMMoodAngry", "DOMMoodAfraid", "DOMMoodHappy", "DOMMoodAshamed",
			"DOMMoodSad", "DOMMoodShock", "DOMMoodBroken", "DOMMoodLoyal", "DOMMoodInlove" };
		for (std::size_t i = 0; i < 6; ++i) {
			f.training[i].faction = Fact(training[i]);
			f.hexaco[i].faction = Fact(hexaco[i]);
		}
		for (std::size_t i = 0; i < 11; ++i) {
			f.moods[i].faction = Fact(moods[i]);
		}
		f.personality = Fact("DOMHasPersonality");
		f.wilful = Fact("DOMFacetWilfulness");
		f.tough = Fact("DOMFacetToughness");
		f.smart = Fact("DOMFacetSmartness");
		f.submissive = Fact("DOMFacetSubmissivity");

		return true;
	}

	std::optional<int> FactionRank(RE::Actor* a_actor, const RE::TESFaction* a_faction)
	{
		if (!a_actor || !a_faction) {
			return std::nullopt;
		}
		const int rank = CoD::Registry::Rank(a_actor, const_cast<RE::TESFaction*>(a_faction));
		return rank == CoD::Registry::kNotMember ? std::nullopt : std::optional<int>(rank);
	}

	bool InFaction(RE::Actor* a_actor, const RE::TESFaction* a_faction)
	{
		const auto rank = FactionRank(a_actor, a_faction);
		return rank && *rank != -1;
	}

	bool IsDeadState(RE::Actor* a_actor) { return CoD::Forms::IsDeadState(a_actor); }
}
