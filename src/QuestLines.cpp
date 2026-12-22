#include "QuestLines.h"

#include "Forms.h"
#include "Vm.h"

namespace CoD::QuestLines
{
	namespace
	{
		using Fn = RE::FUNCTION_DATA::FunctionID;

		// Diary of Mine's own plugins (DiaryOfMine.esm, DOMFarmhands.esp, DOMSBC.esp ...): their lines are for slaves
		bool DomFile(const RE::TESFile* a_file)
		{
			if (!a_file) {
				return false;
			}
			const auto name = Lower(a_file->GetFilename());
			return name.starts_with("diaryofmine") || name.starts_with("dom");
		}

		// The first parameter is a form only when the condition picks it directly: with "Use Aliases" or "Use Package
		// Data" it holds an alias / package-data index (a small number, not a pointer). Reading such an index as a form
		// crashed the game at data load (30.11, BaboInteractiveDia INFO 85BC4F: GetIsReference on alias 1).
		const RE::TESForm* FormParam(const RE::TESConditionItem& a_item)
		{
			const auto& data = a_item.data;
			if (data.flags.usesAliases || data.flags.usePackData) {
				return nullptr;
			}
			return static_cast<const RE::TESForm*>(data.functionData.params[0]);
		}

		// a condition on one of Diary of Mine's forms: the line was written for its actors. Only functions whose first
		// parameter is a form are read - for the others (GetIsSex, GetIsAliasRef ...) it is a number, not a pointer.
		bool OnDomForm(const RE::TESConditionItem& a_item)
		{
			switch (a_item.data.functionData.function.get()) {
			case Fn::kGetInFaction:
			case Fn::kGetFactionRank:
			case Fn::kGetIsID:
			case Fn::kGetItemCount:
			case Fn::kGetQuestRunning:
			case Fn::kGetStage:
			case Fn::kGetStageDone:
			case Fn::kGetQuestCompleted:
			case Fn::kGetVMQuestVariable:
			case Fn::kGetIsCurrentPackage:
			case Fn::kGetEquipped:
			case Fn::kHasKeyword:
			case Fn::kHasMagicEffect:
			case Fn::kHasSpell:
			case Fn::kHasPerk:
			case Fn::kIsInList:
			case Fn::kIsScenePlaying:
				break;
			default:
				return false;
			}
			const auto* form = FormParam(a_item);
			return form && DomFile(form->GetFile(0));
		}

		// does the condition hold for a function value a_value (0 or 1 here)
		bool Holds(RE::CONDITION_ITEM_DATA::OpCode a_op, float a_value, float a_comparison)
		{
			using Op = RE::CONDITION_ITEM_DATA::OpCode;
			switch (a_op) {
			case Op::kEqualTo:
				return a_value == a_comparison;
			case Op::kNotEqualTo:
				return a_value != a_comparison;
			case Op::kGreaterThan:
				return a_value > a_comparison;
			case Op::kGreaterThanOrEqualTo:
				return a_value >= a_comparison;
			case Op::kLessThan:
				return a_value < a_comparison;
			case Op::kLessThanOrEqualTo:
				return a_value <= a_comparison;
			default:
				return false;
			}
		}

		// a condition that names who speaks: this NPC, this actor, the actor of this alias. It names the speaker only
		// when it is true exactly when the speaker IS that one (== 1, != 0, >= 1, > 0): true for the value 1 and false
		// for 0. "GetIsID(Player) == 0" (anyone but the player) or "GetIsReference(X) != 1" name nobody (audit 18.12 row 4:
		// such lines of Skyrim.esm - generic combat barks - were closed to captives). A comparison against a global
		// (flags.global) is not read: its value is unknown at data load.
		bool NamesSpeaker(const RE::TESConditionItem& a_item)
		{
			const auto& data = a_item.data;
			if (data.object != RE::CONDITIONITEMOBJECT::kSelf || data.flags.global) {
				return false;
			}
			const auto op = data.flags.opCode;
			const float value = data.comparisonValue.f;
			if (!Holds(op, 1.0f, value) || Holds(op, 0.0f, value)) {
				return false;
			}
			const auto* param = FormParam(a_item);
			switch (data.functionData.function.get()) {
			case Fn::kGetIsID:
				return param && param->Is(RE::FormType::NPC);
			case Fn::kGetIsReference:
				// on an alias ("Use Aliases") it names the actor of that alias; else the reference itself
				return data.flags.usesAliases || (param && param->Is(RE::FormType::ActorCharacter));
			case Fn::kGetIsAliasRef:
				return true;
			default:
				return false;
			}
		}

		bool IsGuard(const RE::TESConditionItem* a_item, const RE::TESFaction* a_faction)
		{
			return a_item && a_item->data.functionData.function.get() == Fn::kGetInFaction && a_item->data.functionData.params[0] == a_faction &&
			       a_item->data.object == RE::CONDITIONITEMOBJECT::kSelf && a_item->data.comparisonValue.f == 0.0f;
		}

		RE::TESConditionItem* Guard(RE::TESFaction* a_faction, RE::TESConditionItem* a_next)
		{
			auto* item = new RE::TESConditionItem();
			item->next = a_next;
			item->data.object = RE::CONDITIONITEMOBJECT::kSelf;
			item->data.functionData.function = Fn::kGetInFaction;
			item->data.functionData.params[0] = a_faction;
			item->data.functionData.params[1] = nullptr;
			item->data.comparisonValue.f = 0.0f;
			item->data.flags.isOR = false;  // AND: a leading item of its own, before every OR group of the line
			item->data.flags.opCode = RE::CONDITION_ITEM_DATA::OpCode::kEqualTo;
			return item;
		}

		void GuardLines(const char* a_when)
		{
			auto* data = RE::TESDataHandler::GetSingleton();
			auto* player = Forms::Get<RE::TESFaction>("DOMPlayerSlaveFaction");
			auto* other = Forms::Get<RE::TESFaction>("DOMNotPlayerSlaveFaction");
			if (!data || !player || !other) {
				logger::warn("quest lines: slave factions not found - lines of other mods are not guarded");
				return;
			}
			std::size_t guarded = 0, already = 0, dom = 0;
			std::map<std::string, std::size_t> byPlugin;
			for (auto* topic : data->GetFormArray<RE::TESTopic>()) {
				if (!topic || !topic->topicInfos) {
					continue;
				}
				const bool domTopic = topic->ownerQuest && DomFile(topic->ownerQuest->GetFile(0));
				for (std::uint32_t i = 0; i < topic->numTopicInfos; ++i) {
					auto* info = topic->topicInfos[i];
					if (!info || !info->objConditions.head) {
						continue;
					}
					auto& conditions = info->objConditions;
					if (IsGuard(conditions.head, player)) {
						++already;
						continue;
					}
					bool names = false, forDom = domTopic || DomFile(info->GetFile(0));
					for (auto* item = conditions.head; item; item = item->next) {
						names = names || NamesSpeaker(*item);
						forDom = forDom || OnDomForm(*item);
					}
					if (forDom) {
						dom += names ? 1 : 0;
						continue;
					}
					if (!names) {
						continue;
					}
					conditions.head = Guard(player, Guard(other, conditions.head));
					++guarded;
					if (const auto* file = info->GetFile(0)) {
						++byPlugin[std::string(file->GetFilename())];
					}
				}
			}
			std::string top;
			std::vector<std::pair<std::size_t, std::string>> order;
			for (const auto& [plugin, count] : byPlugin) {
				order.emplace_back(count, plugin);
			}
			std::ranges::sort(order, std::greater{});
			for (std::size_t i = 0; i < order.size() && i < 12; ++i) {
				top += std::format("{}{} {}", i ? ", " : "", order[i].second, order[i].first);
			}
			logger::info("quest lines ({}): {} line(s) that name their speaker are no longer offered by slaves ({} already guarded, {} of Diary of Mine left "
						 "alone){}{}",
				a_when, guarded, already, dom, top.empty() ? "" : " - most: ", top);
		}
	}

	void Install() { GuardLines("data loaded"); }

	void OnGame() { GuardLines("game"); }

	std::vector<Role> Leave(RE::Actor* a_actor)
	{
		std::vector<std::pair<RE::TESQuest*, RE::BGSRefAlias*>> held;
		if (auto* extra = a_actor ? a_actor->extraList.GetByType<RE::ExtraAliasInstanceArray>() : nullptr) {
			RE::BSReadLockGuard guard(extra->lock);
			for (const auto* data : extra->aliases) {
				auto* quest = data ? data->quest : nullptr;
				auto* alias = data ? const_cast<RE::BGSBaseAlias*>(data->alias) : nullptr;
				if (!quest || !alias || alias->GetVMTypeID() != RE::BGSRefAlias::VMTYPEID || DomFile(quest->GetFile(0))) {
					continue;
				}
				held.emplace_back(quest, static_cast<RE::BGSRefAlias*>(alias));
			}
		}
		std::vector<Role> out;
		for (auto [quest, alias] : held) {
			// ReferenceAlias.Clear on an alias the author did not mark "Allow Cleared" is refused by the engine; the flag
			// is set in memory (it only allows clearing - the quest's own record is not changed)
			if (!alias->flags.any(RE::BGSBaseAlias::FLAGS::kAllowCleared)) {
				alias->flags.set(RE::BGSBaseAlias::FLAGS::kAllowCleared);
			}
			Vm::CallNative(alias, "Clear", Vm::Callback{});
			out.push_back({ quest->GetFormID(), alias->aliasID });
			logger::info("quest lines: {} {:08X} leaves alias '{}' ({}) of quest '{}' {:08X} ({})", a_actor->GetDisplayFullName(), a_actor->GetFormID(),
				alias->aliasName.c_str(), alias->aliasID, quest->GetFormEditorID(), quest->GetFormID(), quest->GetFile(0) ? quest->GetFile(0)->GetFilename() : "?");
		}
		return out;
	}

	void Return(RE::Actor* a_actor, const std::vector<Role>& a_roles)
	{
		for (const auto& role : a_roles) {
			auto* quest = RE::TESForm::LookupByID<RE::TESQuest>(role.quest);
			if (!a_actor || !quest) {
				continue;
			}
			if (!quest->IsRunning() || quest->GetAliasedRef(role.alias)) {
				logger::info("quest lines: {} {:08X} not put back into alias {} of '{}' ({})", a_actor->GetDisplayFullName(), a_actor->GetFormID(), role.alias,
					quest->GetFormEditorID(), quest->IsRunning() ? "someone else holds it" : "the quest no longer runs");
				continue;
			}
			quest->ForceRefIntoAlias(role.alias, a_actor);
			logger::info("quest lines: {} {:08X} back in alias {} of '{}'", a_actor->GetDisplayFullName(), a_actor->GetFormID(), role.alias, quest->GetFormEditorID());
		}
	}
}
