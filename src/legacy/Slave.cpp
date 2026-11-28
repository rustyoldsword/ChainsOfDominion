#include "Slave.h"

#include "Forms.h"

#include "../ActorAlias.h"
#include "../Captivity.h"
#include "../Devices.h"
#include "../Registry.h"

namespace DOMFW::Slave
{
	namespace
	{
		bool In(RE::Actor* a_actor, const RE::TESFaction* a_faction)
		{
			return Forms::InFaction(a_actor, a_faction);
		}

		// DoM stores 0..255 in faction ranks; ranks above 127 read back negative (DOM_Util.GetFactionRankFloat)
		int Rank(RE::Actor* a_actor, RE::TESFaction* a_faction)
		{
			if (!In(a_actor, a_faction)) {
				return 0;
			}
			const int rank = Forms::FactionRank(a_actor, a_faction).value_or(0);
			return std::clamp(rank < 0 ? 256 + rank : rank, 0, 100);
		}

		// the registry's behaviour, spelled as Diary of Mine's DOM_Actor.behaviour was ("" = not a captive)
		std::string Behaviour(RE::Actor* a_actor)
		{
			using B = CoD::Registry::Behaviour;
			const auto* person = CoD::Registry::Find(a_actor);
			if (!person || !person->Is(CoD::Registry::kCaptive)) {
				return {};
			}
			switch (person->behaviour) {
			case B::None:
				return "do_nothing";
			case B::Tied:
				return "tied";
			case B::Chained:
				return "chained";
			case B::Restrained:
				return "restrained";
			case B::Follow:
				return "follow_player";
			case B::Wait:
				return "wait";
			case B::Sandbox:
				return "wait_sandbox";
			case B::Fleeing:
				return "flee_and_cower";
			default:  // the DoM states of ActorAlias (pose, work, jail, on duty ...) by their DoM names
			{
				auto name = CoD::ActorAlias::StateName(a_actor);
				return name.empty() ? std::string(CoD::Registry::Name(person->behaviour)) : name;
			}
			}
		}
	}

	bool IsPlayerSlave(RE::Actor* a_actor)
	{
		return a_actor && !Forms::IsDeadState(a_actor) && CoD::Registry::IsCaptive(a_actor);
	}

	bool IsJustCaptured(RE::Actor* a_actor)
	{
		return a_actor && In(a_actor, Forms::Get().moods[0].faction);
	}

	bool NeedsEscapeDialogue(RE::Actor* a_actor)
	{
		if (!a_actor) {
			return false;
		}
		if (In(a_actor, Forms::Get().fleeing)) {
			return true;
		}
		const auto* person = CoD::Registry::Find(a_actor);
		return person && person->Is(CoD::Registry::kCaptive) && person->behaviour == CoD::Registry::Behaviour::Fleeing;
	}

	View Read(RE::Actor* a_actor)
	{
		View v;
		if (!IsPlayerSlave(a_actor)) {
			return v;
		}
		const auto& f = Forms::Get();
		v.valid = true;
		v.id = a_actor->GetFormID();
		v.handle = a_actor->GetHandle();
		v.epoch = WorldSession::Current();
		v.name = a_actor->GetDisplayFullName();
		for (const auto& mood : f.moods) {
			if (In(a_actor, mood.faction)) {
				v.mood = mood.name;
				break;
			}
		}
		v.submission = Rank(a_actor, f.submission);
		v.fear = Rank(a_actor, f.fear);
		v.respect = Rank(a_actor, f.respect);
		v.resignation = Rank(a_actor, f.resignation);
		for (std::size_t i = 0; i < 6; ++i) {
			v.training[i] = Rank(a_actor, f.training[i].faction);
			v.hexaco[i] = Rank(a_actor, f.hexaco[i].faction);
		}
		// the two strongest traits, as adjectives
		static constexpr std::array<const char*, 6> adjectives{ "honest", "emotional", "outgoing", "agreeable", "diligent", "curious" };
		std::array<int, 6> order{ 0, 1, 2, 3, 4, 5 };
		std::ranges::sort(order, [&](int a, int b) { return v.hexaco[a] > v.hexaco[b]; });
		if (v.hexaco[order[0]] > 0) {
			v.nature = adjectives[order[0]];
			if (v.hexaco[order[1]] > 0) {
				v.nature += ", "s + adjectives[order[1]];
			}
			v.nature[0] = static_cast<char>(std::toupper(v.nature[0]));
		}

		v.behaviour = Behaviour(a_actor);
		v.tied = In(a_actor, f.tied);
		v.following = v.behaviour == "follow_player" || (v.behaviour.empty() && In(a_actor, f.following));
		v.standing = v.behaviour == "wait";
		v.waiting = v.behaviour == "wait_sandbox" || (v.behaviour.empty() && In(a_actor, f.waiting));
		v.onDuty = In(a_actor, f.onDuty);
		v.naked = In(a_actor, f.naked);
		v.armor = In(a_actor, f.wearArmor);
		v.weapons = In(a_actor, f.holdWeapons);
		v.respectful = In(a_actor, f.respectful);
		v.silent = In(a_actor, f.silent);
		v.fight = In(a_actor, f.fightForPlayer);
		v.walkOnFour = In(a_actor, f.walkOnFour);
		v.orgasmAllowed = !In(a_actor, f.noOrgasm);
		v.marked = In(a_actor, f.marks);
		v.branded = In(a_actor, f.brand);

		// worn restraints (CoD::Devices: DoM's own keyword lists of ZaZ, DD, PAH and its items) and the sheet flags the
		// orders set
		v.gag = CoD::Devices::HasMouthGag(a_actor);
		v.blindfold = CoD::Devices::HasBlindfold(a_actor);
		v.collar = CoD::Devices::WornCollar(a_actor);
		v.cuffs = CoD::Devices::WornWrist(a_actor) || CoD::Captivity::HasCuffs(a_actor);
		if (auto* gag = v.gag ? CoD::Devices::EquippedGag(a_actor) : nullptr) {
			v.gagKind = 0;
			for (int i = 1; i <= 4; ++i) {
				if (gag == CoD::Devices::Gag(i)) {
					v.gagKind = i;
					break;
				}
			}
		}
		v.cuffsKind = static_cast<int>(CoD::Devices::CuffsOf(a_actor));
		v.plugAnal = CoD::Devices::HasPlug(a_actor, false);
		v.plugVaginal = CoD::Devices::HasPlug(a_actor, true);

		// Amputator's limb factions (_AMP_AmputeeArmLeft/ArmRight/LegLeft/LegRightFact) and the Potion of Regrowth
		auto* handler = RE::TESDataHandler::GetSingleton();
		static constexpr std::array<RE::FormID, 4> kLimbFactions{ 0x00BF77, 0x00BF79, 0x00BF76, 0x00BF78 };
		if (handler && handler->LookupModByName("Amputator.esm"sv)) {
			v.amputator = true;
			for (std::size_t i = 0; i < kLimbFactions.size(); ++i) {
				const auto* faction = handler->LookupForm<RE::TESFaction>(kLimbFactions[i], "Amputator.esm"sv);
				const auto rank = faction ? Forms::FactionRank(a_actor, faction) : std::nullopt;
				v.limbs[i] = rank && *rank >= 0 ? std::min(*rank, 2) : -1;
			}
			if (auto* potion = handler->LookupForm<RE::AlchemyItem>(0x00EAA9, "Amputator.esm"sv)) {
				auto* player = RE::PlayerCharacter::GetSingleton();
				const auto counts = player->GetInventoryCounts([potion](RE::TESBoundObject& a_obj) { return &a_obj == potion; });
				const auto it = counts.find(potion);
				v.regrowthPotion = it != counts.end() && it->second > 0;
			}
		}
		return v;
	}
}
