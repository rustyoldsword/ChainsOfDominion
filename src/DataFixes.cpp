#include "DataFixes.h"

#include "Settings.h"

namespace CoD::DataFixes
{
	namespace
	{
		constexpr std::string_view kMaster = "DiaryOfMine.esm";

		// GetIsSex on the player whose sex parameter is a_from becomes a_to; true when one condition was changed
		bool FlipPlayerSex(RE::TESTopicInfo* a_info, RE::SEX a_from, RE::SEX a_to)
		{
			for (auto* item = a_info ? a_info->objConditions.head : nullptr; item; item = item->next) {
				auto& data = item->data;
				if (data.functionData.function.get() != RE::FUNCTION_DATA::FunctionID::kGetIsSex) {
					continue;
				}
				const auto sex = static_cast<RE::SEX>(reinterpret_cast<std::uintptr_t>(data.functionData.params[0]));
				if (sex != a_from) {
					continue;
				}
				data.functionData.params[0] = reinterpret_cast<void*>(static_cast<std::uintptr_t>(a_to));
				return true;
			}
			return false;
		}

		RE::TESTopicInfo* Info(RE::FormID a_local)
		{
			auto* data = RE::TESDataHandler::GetSingleton();
			return data ? data->LookupForm<RE::TESTopicInfo>(a_local, kMaster) : nullptr;
		}

		// "Listen to me. [Abuse]" / "Listen to me, love. [Abuse]" (DOM01DialogueSlavePraiseBranchTopic): DoM offers
		// them to every adult who is not your slave and whose relationship rank to the player is 2 or more, so any
		// friendly NPC (an ally greets you with "love") gets a line that only opens DoM's NPC action menu. Hidden
		// unless the player turns them on; the menu itself stays reachable through DoM's other lines and keys.
		constexpr std::string_view kListenKey = "ShowListenToMeLines";
		constexpr std::array<RE::FormID, 4> kListenInfos{ 0xF8306A, 0xF97476, 0xFED599, 0xFED59A };

		struct Hidden
		{
			RE::TESTopicInfo*     info{ nullptr };
			RE::TESConditionItem* never{ nullptr };  // ours, linked at the head of the info's conditions while hidden
		};
		std::vector<Hidden> g_listen;

		// Subject.GetIsID(Player) == 1: never true for the NPC the player talks to
		RE::TESConditionItem* NeverTrue()
		{
			auto* item = new RE::TESConditionItem();
			item->next = nullptr;
			item->data.object = RE::CONDITIONITEMOBJECT::kSelf;
			item->data.functionData.function = RE::FUNCTION_DATA::FunctionID::kGetIsID;
			item->data.functionData.params[0] = RE::TESForm::LookupByID<RE::TESNPC>(0x7);
			item->data.functionData.params[1] = nullptr;
			item->data.comparisonValue.f = 1.0f;
			item->data.flags.isOR = false;
			item->data.flags.opCode = RE::CONDITION_ITEM_DATA::OpCode::kEqualTo;
			return item;
		}

		bool Linked(const Hidden& a_line)
		{
			for (auto* item = a_line.info->objConditions.head; item; item = item->next) {
				if (item == a_line.never) {
					return true;
				}
			}
			return false;
		}

		// main thread: an AND item at the head of the list cannot join an OR group, so it only ever tightens the line
		void ApplyListenLines()
		{
			const bool show = Settings::Bool(kListenKey);
			for (auto& line : g_listen) {
				const bool linked = Linked(line);
				if (!show && !linked) {
					line.never->next = line.info->objConditions.head;
					line.info->objConditions.head = line.never;
				} else if (show && linked) {
					for (auto** link = &line.info->objConditions.head; *link; link = &(*link)->next) {
						if (*link == line.never) {
							*link = line.never->next;
							line.never->next = nullptr;
							break;
						}
					}
				}
			}
			logger::info("data fixes: {} \"Listen to me [Abuse]\" line(s) {}", g_listen.size(), show ? "shown" : "hidden (setting ShowListenToMeLines off)");
		}
	}

	void Define()
	{
		Settings::Define(kListenKey, "Chains of Dominion", "Dialogue", "Show \"Listen to me\" lines",
			"Diary of Mine's \"Listen to me. [Abuse]\" and \"Listen to me, love. [Abuse]\" lines, offered to every friendly NPC "
			"(relationship rank 2 or more) who is not your slave. They only open the NPC action menu. Off by default.",
			"bool", 0);
		Settings::OnChange(kListenKey, ApplyListenLines);
	}

	void Install()
	{
		for (const auto id : kListenInfos) {
			if (auto* info = Info(id)) {
				g_listen.push_back({ info, NeverTrue() });
			} else {
				logger::warn("data fixes: INFO {:06X} (\"Listen to me [Abuse]\") not found in {} - not switchable", id, kMaster);
			}
		}
		ApplyListenLines();

		int fixed = 0, missing = 0;

		// INFO FED5A0 "Yes, Mistress." (DOM01DialogueSlaveUndressTopic): DoM gates it on Ref(PLAYER).GetIsSex(Male),
		// so a female player never hears "Mistress" and a male one does. The line is for a female player.
		if (auto* info = Info(0xFED5A0)) {
			if (FlipPlayerSex(info, RE::SEX::kMale, RE::SEX::kFemale)) {
				++fixed;
				logger::info("data fixes: INFO FED5A0 \"Yes, Mistress.\" now asks for a female player (DoM asked for a male one)");
			} else {
				logger::warn("data fixes: INFO FED5A0 has no GetIsSex(Male) condition any more - left as it is");
			}
		} else {
			++missing;
		}

		// One owner per state (18.12): an actor Acheron has defeated is Acheron's - its AcheronInteraction perk opens the
		// Hunter's Pride panel on activation. DoM's own activation choices (Abduct [DOM], Untie, Bag, ...) came up on top
		// of it in the engine's "What would you like to do?" box: two menus on one actor (owner's screenshot 18:11:52).
		// Every Activate entry of DoM's perks gets "the target has no AcheronDefeated keyword" at the head of its target
		// tab; the actor is DoM's again once Acheron rescues it (CoD's Enslave / Tie Up do that first).
		auto* data = RE::TESDataHandler::GetSingleton();
		if (auto* defeated = data ? data->LookupForm<RE::BGSKeyword>(0x000801, "Acheron.esm") : nullptr) {
			int entries = 0;
			for (auto* perk : data->GetFormArray<RE::BGSPerk>()) {
				const auto* file = perk ? perk->GetFile(0) : nullptr;
				if (!file || file->GetFilename() != kMaster) {
					continue;
				}
				for (auto* entry : perk->perkEntries) {
					if (!entry || entry->GetType() != RE::PERK_ENTRY_TYPE::kEntryPoint) {
						continue;
					}
					auto* point = static_cast<RE::BGSEntryPointPerkEntry*>(entry);
					if (point->entryData.entryPoint != RE::BGSEntryPoint::ENTRY_POINT::kActivate || point->conditions.size() < 2) {
						continue;
					}
					auto* item = new RE::TESConditionItem();
					item->data.object = RE::CONDITIONITEMOBJECT::kSelf;  // the target tab: Subject = the activated actor
					item->data.functionData.function = RE::FUNCTION_DATA::FunctionID::kHasKeyword;
					item->data.functionData.params[0] = defeated;
					item->data.functionData.params[1] = nullptr;
					item->data.comparisonValue.f = 0.0f;
					item->data.flags.isOR = false;
					item->data.flags.opCode = RE::CONDITION_ITEM_DATA::OpCode::kEqualTo;
					auto& tab = point->conditions[1];
					item->next = tab.head;
					tab.head = item;
					++entries;
				}
			}
			logger::info("data fixes: {} DoM activation choice(s) hidden on actors Acheron has defeated (its Hunter's Pride panel only)", entries);
		}

		logger::info("data fixes: {} record(s) fixed in memory, {} not found", fixed, missing);
	}
}
