#include "Forms.h"

#include "Vm.h"

#include <nlohmann/json.hpp>

namespace CoD::Forms
{
	namespace
	{
		using json = nlohmann::json;

		struct Ref
		{
			std::string  plugin;
			RE::FormID   local{ 0 };
			std::int32_t alias{ -1 };  // quest alias id when the property points at an alias
		};

		struct Binding
		{
			std::vector<Ref> refs;
			bool             list{ false };
		};

		std::unordered_map<std::string, Ref>            g_byName;    // lower EditorID -> where
		std::unordered_map<std::string, RE::TESForm*>   g_cache;     // lower EditorID -> resolved (nullptr = missing)
		std::unordered_map<std::string, Binding>        g_bindings;  // "script.property" lower
		std::unordered_map<const RE::TESForm*, std::string> g_names;
		struct SlotRef
		{
			Ref                        quest;
			std::vector<std::uint32_t> aliases;
		};
		std::unordered_map<std::string, Ref>                  g_homes;  // lower script -> quest
		std::unordered_map<std::string, std::vector<SlotRef>> g_slots;  // lower alias script -> quests and alias ids
		std::unordered_set<std::string>                 g_complained;
		std::mutex                                      g_lock;

		RE::TESForm* Resolve(const Ref& a_ref)
		{
			auto* data = RE::TESDataHandler::GetSingleton();
			return data ? data->LookupForm(a_ref.local, a_ref.plugin) : nullptr;
		}

		bool ReadRef(const json& a_json, Ref& a_out)
		{
			if (!a_json.is_array() || a_json.size() < 2 || !a_json[0].is_string() || !a_json[1].is_string()) {
				return false;
			}
			a_out.plugin = a_json[0].get<std::string>();
			a_out.local = static_cast<RE::FormID>(std::strtoul(a_json[1].get<std::string>().c_str(), nullptr, 16));
			a_out.alias = a_json.size() >= 3 && a_json[2].is_number_integer() ? a_json[2].get<std::int32_t>() : -1;
			return true;
		}
	}

	bool Load()
	{
		auto* data = RE::TESDataHandler::GetSingleton();
		if (!data || !data->LookupModByName(kContent)) {
			logger::error("forms: {} is not loaded - Chains of Dominion needs it for dialogue, voice and items; nothing will run", kContent);
			return false;
		}
		const auto    path = DataFile("forms.json");
		std::ifstream in(path);
		if (!in) {
			logger::error("forms: {} is missing", path.string());
			return false;
		}
		json doc;
		try {
			doc = json::parse(in);
		} catch (const std::exception& e) {
			logger::error("forms: {} is not valid JSON: {}", path.string(), e.what());
			return false;
		}
		std::scoped_lock lock(g_lock);
		std::size_t      forms = 0;
		std::size_t      bindings = 0;
		try {  // a table of the wrong shape must end in a log line, not in an exception
		for (const auto& [plugin, table] : doc.value("forms", json::object()).items()) {
			const bool content = plugin == kContent;
			for (const auto& [name, id] : table.items()) {
				if (!id.is_string()) {
					continue;
				}
				const auto key = Lower(name);
				if (!content && g_byName.contains(key)) {
					continue;  // the content master wins a name clash
				}
				g_byName[key] = { plugin, static_cast<RE::FormID>(std::strtoul(id.get<std::string>().c_str(), nullptr, 16)) };
				++forms;
			}
		}
		for (const auto& [script, props] : doc.value("bindings", json::object()).items()) {
			for (const auto& [prop, value] : props.items()) {
				Binding b;
				Ref     ref;
				if (ReadRef(value, ref)) {
					b.refs.push_back(ref);
				} else if (value.is_object() && value.contains("list")) {
					b.list = true;
					for (const auto& item : value["list"]) {
						if (ReadRef(item, ref)) {
							b.refs.push_back(ref);
						} else {
							b.refs.push_back({});  // keep the index: a None element
						}
					}
				} else {
					continue;  // plain values (numbers, strings) are not forms
				}
				g_bindings[Lower(script) + "." + Lower(prop)] = std::move(b);
				++bindings;
			}
		}
		for (const auto& [script, where] : doc.value("homes", json::object()).items()) {
			Ref ref;
			if (ReadRef(where, ref)) {
				g_homes[Lower(script)] = ref;
			}
		}
		for (const auto& [script, quests] : doc.value("alias_slots", json::object()).items()) {
			for (const auto& [quest, ids] : quests.items()) {
				const auto bar = quest.find('|');
				if (bar == std::string::npos) {
					continue;
				}
				SlotRef slot;
				slot.quest = { quest.substr(0, bar), static_cast<RE::FormID>(std::strtoul(quest.substr(bar + 1).c_str(), nullptr, 16)) };
				for (const auto& id : ids) {
					slot.aliases.push_back(id.get<std::uint32_t>());
				}
				std::ranges::sort(slot.aliases);
				g_slots[Lower(script)].push_back(std::move(slot));
			}
		}
		} catch (const std::exception& e) {
			logger::error("forms: {} has an unexpected shape ({}) - {} forms were read before the error", path.string(), e.what(), forms);
		}
		logger::info("forms: Diary of Mine {} table - {} forms by EditorID, {} script property bindings", doc.value("upstream", "?"), forms, bindings);
		return forms > 0;
	}

	RE::TESQuest* Home(std::string_view a_script)
	{
		std::scoped_lock lock(g_lock);
		const auto       it = g_homes.find(Lower(a_script));
		auto*            form = it == g_homes.end() ? nullptr : Resolve(it->second);
		return form ? form->As<RE::TESQuest>() : nullptr;
	}

	std::vector<Slots> AliasSlots(std::string_view a_script)
	{
		std::vector<Slots> out;
		std::scoped_lock   lock(g_lock);
		const auto         it = g_slots.find(Lower(a_script));
		if (it == g_slots.end()) {
			return out;
		}
		for (const auto& slot : it->second) {
			auto* form = Resolve(slot.quest);
			if (auto* quest = form ? form->As<RE::TESQuest>() : nullptr) {
				out.push_back({ quest, slot.aliases });
			}
		}
		return out;
	}

	RE::TESForm* Find(std::string_view a_editorID)
	{
		const auto       key = Lower(a_editorID);
		std::scoped_lock lock(g_lock);
		if (const auto it = g_cache.find(key); it != g_cache.end()) {
			return it->second;
		}
		RE::TESForm* form = nullptr;
		if (const auto it = g_byName.find(key); it != g_byName.end()) {
			form = Resolve(it->second);
			if (!form && g_complained.insert(key).second) {
				logger::warn("forms: {} ({} {:06X}) is in the table but not in the game - is its plugin loaded?", a_editorID, it->second.plugin, it->second.local);
			}
		} else if (g_complained.insert(key).second) {
			logger::warn("forms: no form named {} in this Diary of Mine version", a_editorID);
		}
		g_cache[key] = form;
		if (form) {
			g_names[form] = std::string(a_editorID);
		}
		return form;
	}

	RE::TESForm* Prop(std::string_view a_script, std::string_view a_property)
	{
		const auto key = Lower(a_script) + "." + Lower(a_property);
		std::scoped_lock lock(g_lock);
		const auto       it = g_bindings.find(key);
		if (it == g_bindings.end() || it->second.refs.empty() || it->second.list) {
			if (g_complained.insert("prop:" + key).second) {
				logger::warn("forms: script property {}.{} has no single form bound in this Diary of Mine version", a_script, a_property);
			}
			return nullptr;
		}
		return it->second.refs[0].plugin.empty() ? nullptr : Resolve(it->second.refs[0]);
	}

	std::vector<RE::TESForm*> PropList(std::string_view a_script, std::string_view a_property)
	{
		std::vector<RE::TESForm*> out;
		const auto                key = Lower(a_script) + "." + Lower(a_property);
		std::scoped_lock          lock(g_lock);
		const auto                it = g_bindings.find(key);
		if (it == g_bindings.end()) {
			if (g_complained.insert("prop:" + key).second) {
				logger::warn("forms: script property {}.{} is not bound in this Diary of Mine version", a_script, a_property);
			}
			return out;
		}
		for (const auto& ref : it->second.refs) {
			out.push_back(ref.plugin.empty() ? nullptr : Resolve(ref));
		}
		return out;
	}

	std::vector<std::int32_t> PropAliasIDs(std::string_view a_script, std::string_view a_property)
	{
		std::vector<std::int32_t> out;
		std::scoped_lock          lock(g_lock);
		const auto                it = g_bindings.find(Lower(a_script) + "." + Lower(a_property));
		if (it != g_bindings.end()) {
			for (const auto& ref : it->second.refs) {
				out.push_back(ref.alias);
			}
		}
		return out;
	}

	std::string_view NameOf(const RE::TESForm* a_form)
	{
		std::scoped_lock lock(g_lock);
		const auto       it = g_names.find(a_form);
		return it == g_names.end() ? std::string_view{} : std::string_view(it->second);
	}

	std::optional<int> FactionRank(RE::Actor* a_actor, const RE::TESFaction* a_faction)
	{
		if (!a_actor || !a_faction) {
			return std::nullopt;
		}
		std::optional<int> rank;
		a_actor->VisitFactions([&](RE::TESFaction* a_f, std::int8_t a_rank) {
			if (a_f == a_faction) {
				rank = a_rank;  // runtime changes come after the base list and win
			}
			return false;
		});
		return rank;
	}

	bool InFaction(RE::Actor* a_actor, const RE::TESFaction* a_faction)
	{
		const auto rank = FactionRank(a_actor, a_faction);
		return rank && *rank != -1;
	}

	void SetFaction(RE::Actor* a_actor, RE::TESFaction* a_faction, int a_rank)
	{
		if (a_actor && a_faction) {
			// AddToFaction adds the membership or changes the rank of an existing one (Papyrus AddToFaction + SetFactionRank)
			a_actor->AddToFaction(a_faction, static_cast<std::int8_t>(std::clamp(a_rank, -128, 127)));
		}
	}

	void RemoveFaction(RE::Actor* a_actor, RE::TESFaction* a_faction)
	{
		if (a_actor && a_faction && FactionRank(a_actor, a_faction)) {
			a_actor->RemoveFromFaction(a_faction);  // the engine call behind Papyrus RemoveFromFaction (leaves rank -1)
		}
	}

	bool IsDeadState(RE::Actor* a_actor)
	{
		const auto* state = a_actor ? a_actor->AsActorState() : nullptr;
		if (!state) {
			return true;
		}
		const auto life = state->GetLifeState();
		return life == RE::ACTOR_LIFE_STATE::kDying || life == RE::ACTOR_LIFE_STATE::kDead;
	}

	void StopCombatAlarm(RE::Actor* a_actor)
	{
		if (auto* lists = a_actor ? RE::ProcessLists::GetSingleton() : nullptr) {
			// the fight reactions are cached per actor pair: a captive whose factions were just changed (enemy factions
			// out, DunPlayerAllyFaction in) is otherwise still read as the enemy she was. Acheron's pacify does the same
			// two steps (Defeat.cpp PacifyUnsafe).
			lists->ClearCachedFactionFightReactions();
			lists->StopCombatAndAlarmOnActor(a_actor, false);
			// The two engine calls above are not the whole of Actor.StopCombatAlarm, which is what DoM calls (U 216):
			// a captive calmed by them alone read the player as an enemy again 4-9 s later with no hit in between
			// (GetFactionReaction 1, combat state 0, no enemy faction), while the game's own StopCombatAlarm on the same
			// actor gave reaction 2 at once and it held (owner 19.12, Bandit 000E5F74; seen the same way 18.12 and
			// 19.12 05:00). The game's own function runs as well, a frame later.
			Vm::CallNative(a_actor, "StopCombatAlarm", Vm::Callback{});
		}
	}
}
