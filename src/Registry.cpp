#include "Registry.h"

#include "Forms.h"

#include <nlohmann/json.hpp>

namespace CoD::Registry
{
	namespace
	{
		constexpr std::uint32_t kVersion = 3;  // 2: + bag, oldOutfit; 3: + roles, at the end of each entry (1 and 2 are still read)

		std::recursive_mutex                        g_lock;
		std::unordered_map<RE::FormID, Person>      g_people;
		std::unordered_set<const RE::TESFaction*>   g_projected;
		bool                                        g_projectAll{ false };  // table missing: mirror everything (safe, slower)

		Person* FindLocked(RE::FormID a_ref)
		{
			const auto it = g_people.find(a_ref);
			return it == g_people.end() ? nullptr : &it->second;
		}

		template <class T>
		bool Read(SKSE::SerializationInterface* a_serde, T& a_out)
		{
			return a_serde->ReadRecordData(a_out) == sizeof(T);
		}
	}

	const char* Name(Behaviour a_behaviour)
	{
		static constexpr const char* names[] = { "none", "tied", "follow", "wait", "sandbox", "pose", "work", "caged", "fleeing", "bagged", "chained", "restrained", "masturbate",
			"sweep", "jail", "guard", "travel", "on duty", "follow other", "running away", "furniture", "training" };
		const auto                   i = static_cast<std::size_t>(a_behaviour);
		return i < std::size(names) ? names[i] : "?";
	}

	float DaysPassed()
	{
		auto* calendar = RE::Calendar::GetSingleton();
		return calendar ? calendar->GetDaysPassed() : 0.0f;
	}

	bool LoadTables()
	{
		std::ifstream in(DataFile("forms.json"));
		std::size_t   named = 0;
		if (in) {
			try {
				const auto doc = nlohmann::json::parse(in);
				for (const auto& name : doc.value("projected_factions", nlohmann::json::array())) {
					++named;
					if (auto* faction = Forms::Get<RE::TESFaction>(name.get<std::string>())) {
						g_projected.insert(faction);
					}
				}
			} catch (const std::exception&) {
			}
		}
		// the engine also reads a faction's relations (combat reactions) without any condition: DOMPlayerEnemyFaction is
		// an enemy of the player, DOMNotPlayerSlaverFaction an ally of the NPC-owned slaves. Kept only in the registry,
		// they never acted on the game (16.12). Every DoM faction with a relation is mirrored too.
		std::size_t related = 0;
		if (!g_projected.empty()) {
			if (auto* data = RE::TESDataHandler::GetSingleton()) {
				for (auto* faction : data->GetFormArray<RE::TESFaction>()) {
					const auto* file = faction ? faction->GetFile(0) : nullptr;
					if (file && file->GetFilename() == "DiaryOfMine.esm" && !faction->reactions.empty() && g_projected.insert(faction).second) {
						++related;
					}
				}
			}
		}
		g_projectAll = g_projected.empty();
		logger::info("registry: {} factions with relations mirrored as well", related);
		logger::info("registry: {} of {} factions are read by the engine and mirrored into the game{}", g_projected.size(), named,
			g_projectAll ? " - table missing, EVERY rank will be mirrored" : "; all others stay in the registry");
		return true;
	}

	bool Projected(const RE::TESFaction* a_faction)
	{
		return g_projectAll || g_projected.contains(a_faction);
	}

	int Rank(RE::Actor* a_actor, RE::TESFaction* a_faction)
	{
		if (!a_actor || !a_faction) {
			return kNotMember;
		}
		{
			std::scoped_lock lock(g_lock);
			if (const auto* person = FindLocked(a_actor->GetFormID())) {
				if (const auto it = person->ranks.find(a_faction->GetFormID()); it != person->ranks.end()) {
					return it->second;
				}
				if (!Projected(a_faction)) {
					return kNotMember;  // storage factions exist only in the sheet
				}
			}
		}
		// not in the sheet: what the game itself says (base record factions, other mods' changes)
		const auto live = Forms::FactionRank(a_actor, a_faction);
		return live ? *live : kNotMember;
	}

	int Rank(RE::Actor* a_actor, std::string_view a_editorID) { return Rank(a_actor, Forms::Get<RE::TESFaction>(a_editorID)); }

	bool In(RE::Actor* a_actor, RE::TESFaction* a_faction) { return Rank(a_actor, a_faction) >= 0; }
	bool In(RE::Actor* a_actor, std::string_view a_editorID) { return In(a_actor, Forms::Get<RE::TESFaction>(a_editorID)); }

	void SetRank(RE::Actor* a_actor, RE::TESFaction* a_faction, int a_rank)
	{
		if (!a_actor || !a_faction) {
			return;
		}
		{
			std::scoped_lock lock(g_lock);
			auto&            person = g_people[a_actor->GetFormID()];
			person.ref = a_actor->GetFormID();
			person.ranks[a_faction->GetFormID()] = static_cast<std::int16_t>(std::clamp(a_rank, -32768, 32767));
		}
		if (Projected(a_faction)) {
			Forms::SetFaction(a_actor, a_faction, a_rank);
		}
	}

	void SetRank(RE::Actor* a_actor, std::string_view a_editorID, int a_rank) { SetRank(a_actor, Forms::Get<RE::TESFaction>(a_editorID), a_rank); }

	void Remove(RE::Actor* a_actor, RE::TESFaction* a_faction)
	{
		if (!a_actor || !a_faction) {
			return;
		}
		{
			std::scoped_lock lock(g_lock);
			if (auto* person = FindLocked(a_actor->GetFormID())) {
				person->ranks.erase(a_faction->GetFormID());
			}
		}
		if (Projected(a_faction)) {
			Forms::RemoveFaction(a_actor, a_faction);
		}
	}

	void Remove(RE::Actor* a_actor, std::string_view a_editorID) { Remove(a_actor, Forms::Get<RE::TESFaction>(a_editorID)); }

	void Project(RE::Actor* a_actor)
	{
		if (!a_actor) {
			return;
		}
		std::vector<std::pair<RE::FormID, std::int16_t>> ranks;
		{
			std::scoped_lock lock(g_lock);
			const auto*      person = FindLocked(a_actor->GetFormID());
			if (!person) {
				return;
			}
			ranks.assign(person->ranks.begin(), person->ranks.end());
		}
		for (const auto& [id, rank] : ranks) {
			auto* faction = RE::TESForm::LookupByID<RE::TESFaction>(id);
			if (faction && Projected(faction)) {
				const auto live = Forms::FactionRank(a_actor, faction);
				if (!live || *live != rank) {
					Forms::SetFaction(a_actor, faction, rank);
				}
			}
		}
	}

	Person* Find(RE::FormID a_ref)
	{
		std::scoped_lock lock(g_lock);
		return FindLocked(a_ref);
	}

	Person* Find(RE::Actor* a_actor) { return a_actor ? Find(a_actor->GetFormID()) : nullptr; }

	Person& Ensure(RE::Actor* a_actor)
	{
		std::scoped_lock lock(g_lock);
		auto&            person = g_people[a_actor->GetFormID()];
		person.ref = a_actor->GetFormID();
		return person;
	}

	bool IsCaptive(RE::Actor* a_actor)
	{
		const auto* person = Find(a_actor);
		return person && person->Is(kCaptive);
	}

	bool IsSlaver(RE::Actor* a_actor)
	{
		const auto* person = Find(a_actor);
		return person && person->Is(kSlaver);
	}

	void Forget(RE::FormID a_ref)
	{
		std::scoped_lock lock(g_lock);
		g_people.erase(a_ref);
	}

	std::vector<RE::FormID> Captives()
	{
		std::vector<RE::FormID> out;
		std::scoped_lock        lock(g_lock);
		for (const auto& [id, person] : g_people) {
			if (person.Is(kCaptive)) {
				out.push_back(id);
			}
		}
		return out;
	}

	std::vector<RE::FormID> SlaverIDs()
	{
		std::vector<RE::FormID> out;
		std::scoped_lock        lock(g_lock);
		for (const auto& [id, person] : g_people) {
			if (person.Is(kSlaver)) {
				out.push_back(id);
			}
		}
		return out;
	}

	std::size_t Count() { return Captives().size(); }

	// --------------------------------------------------------------------------------------------- co-save
	void Save(SKSE::SerializationInterface* a_serde)
	{
		std::scoped_lock lock(g_lock);
		if (g_people.empty() || !a_serde->OpenRecord('PERS', kVersion)) {
			return;
		}
		a_serde->WriteRecordData(static_cast<std::uint32_t>(g_people.size()));
		for (const auto& [id, p] : g_people) {
			a_serde->WriteRecordData(id);
			a_serde->WriteRecordData(p.flags);
			a_serde->WriteRecordData(p.capturedDay);
			a_serde->WriteRecordData(p.cell);
			a_serde->WriteRecordData(p.aggression);
			a_serde->WriteRecordData(p.confidence);
			a_serde->WriteRecordData(p.assistance);
			a_serde->WriteRecordData(p.morality);
			a_serde->WriteRecordData(static_cast<std::uint8_t>(p.behaviour));
			a_serde->WriteRecordData(p.aliasQuest);
			a_serde->WriteRecordData(p.aliasID);
			a_serde->WriteRecordData(p.targetAliasID);
			a_serde->WriteRecordData(p.crimeFaction);
			a_serde->WriteRecordData(static_cast<std::uint32_t>(p.pose.size()));
			if (!p.pose.empty()) {
				a_serde->WriteRecordData(p.pose.data(), static_cast<std::uint32_t>(p.pose.size()));
			}
			a_serde->WriteRecordData(static_cast<std::uint32_t>(p.homeQuests.size()));
			for (const auto quest : p.homeQuests) {
				a_serde->WriteRecordData(quest);
			}
			a_serde->WriteRecordData(static_cast<std::uint32_t>(p.ranks.size()));
			for (const auto& [faction, rank] : p.ranks) {
				a_serde->WriteRecordData(faction);
				a_serde->WriteRecordData(rank);
			}
			a_serde->WriteRecordData(p.bag);
			a_serde->WriteRecordData(p.oldOutfit);
			a_serde->WriteRecordData(static_cast<std::uint32_t>(p.roles.size()));
			for (const auto& [quest, alias] : p.roles) {
				a_serde->WriteRecordData(quest);
				a_serde->WriteRecordData(alias);
			}
		}
	}

	void Load(SKSE::SerializationInterface* a_serde, std::uint32_t a_version, std::uint32_t)
	{
		if (a_version != kVersion && a_version != 1 && a_version != 2) {
			logger::warn("registry: PERS record version {} is not readable by this build (expects {}) - skipped", a_version, kVersion);
			return;
		}
		std::uint32_t count = 0;
		if (!Read(a_serde, count)) {
			return;
		}
		std::unordered_map<RE::FormID, Person> loaded;
		std::uint32_t                          lost = 0;
		for (std::uint32_t i = 0; i < count; ++i) {
			Person        p;
			RE::FormID    id{}, resolved{};
			std::uint8_t  behaviour{};
			std::uint32_t n{};
			if (!Read(a_serde, id) || !Read(a_serde, p.flags) || !Read(a_serde, p.capturedDay) || !Read(a_serde, p.cell) || !Read(a_serde, p.aggression) ||
				!Read(a_serde, p.confidence) || !Read(a_serde, p.assistance) || !Read(a_serde, p.morality) || !Read(a_serde, behaviour) ||
				!Read(a_serde, p.aliasQuest) || !Read(a_serde, p.aliasID) || !Read(a_serde, p.targetAliasID) || !Read(a_serde, p.crimeFaction) ||
				!Read(a_serde, n) || n > 255) {
				logger::warn("registry: PERS record cut short at entry {} of {}", i, count);
				break;
			}
			if (n) {
				p.pose.resize(n);
				if (a_serde->ReadRecordData(p.pose.data(), n) != n) {
					logger::warn("registry: PERS record cut short at entry {} of {}", i, count);
					break;
				}
			}
			if (!Read(a_serde, n) || n > 4096) {
				logger::warn("registry: PERS record cut short at entry {} of {}", i, count);
				break;
			}
			p.behaviour = static_cast<Behaviour>(behaviour);
			bool cut = false;
			for (std::uint32_t q = 0; q < n && !cut; ++q) {
				RE::FormID quest{}, rq{};
				cut = !Read(a_serde, quest);
				if (!cut && a_serde->ResolveFormID(quest, rq)) {
					p.homeQuests.push_back(rq);
				}
			}
			if (cut || !Read(a_serde, n) || n > 65536) {
				logger::warn("registry: PERS record cut short at entry {} of {}", i, count);
				break;
			}
			for (std::uint32_t r = 0; r < n && !cut; ++r) {
				RE::FormID   faction{}, rf{};
				std::int16_t rank{};
				cut = !Read(a_serde, faction) || !Read(a_serde, rank);
				if (!cut && a_serde->ResolveFormID(faction, rf)) {
					p.ranks[rf] = rank;
				}
			}
			if (!cut && a_version >= 2) {
				cut = !Read(a_serde, p.bag) || !Read(a_serde, p.oldOutfit);
			}
			if (!cut && a_version >= 3) {
				cut = !Read(a_serde, n) || n > 4096;
				for (std::uint32_t r = 0; r < n && !cut; ++r) {
					RE::FormID    quest{}, rq{};
					std::uint32_t alias{};
					cut = !Read(a_serde, quest) || !Read(a_serde, alias);
					if (!cut && a_serde->ResolveFormID(quest, rq)) {
						p.roles.emplace_back(rq, alias);
					}
				}
			}
			if (cut) {
				logger::warn("registry: PERS record cut short at entry {} of {}", i, count);
				break;
			}
			if (!a_serde->ResolveFormID(id, resolved)) {
				++lost;
				continue;
			}
			RE::FormID fixed{};
			p.cell = p.cell && a_serde->ResolveFormID(p.cell, fixed) ? fixed : 0;
			p.aliasQuest = p.aliasQuest && a_serde->ResolveFormID(p.aliasQuest, fixed) ? fixed : 0;
			p.crimeFaction = p.crimeFaction && a_serde->ResolveFormID(p.crimeFaction, fixed) ? fixed : 0;
			p.bag = p.bag && a_serde->ResolveFormID(p.bag, fixed) ? fixed : 0;
			p.oldOutfit = p.oldOutfit && a_serde->ResolveFormID(p.oldOutfit, fixed) ? fixed : 0;
			p.ref = resolved;
			loaded[resolved] = std::move(p);
		}
		std::scoped_lock lock(g_lock);
		g_people = std::move(loaded);
		logger::info("registry: {} people read from the save ({} lost with their plugin)", g_people.size(), lost);
	}

	void Revert()
	{
		std::scoped_lock lock(g_lock);
		g_people.clear();
	}

	void OnPostLoad()
	{
		std::vector<Person> people;
		{
			std::scoped_lock lock(g_lock);
			for (const auto& [id, p] : g_people) {
				people.push_back(p);
			}
		}
		std::uint32_t captives = 0, recleared = 0, dropped = 0, unmarked = 0;
		// A 572 ReCheck / DOM_PlayerAlias 547: no scene survives a load, so the "in a scene" mark goes from everyone. The
		// port lost this sweep: a mark left by a scene cut short by a load (or one whose end was never seen) kept
		// SceneBusy true for good - the slave refused every order and the player every paired animation (16.12).
		if (auto* player = RE::PlayerCharacter::GetSingleton(); player && In(player, "DOMAnimatingFaction")) {
			Remove(player, "DOMAnimatingFaction");
			++unmarked;
		}
		for (const auto& p : people) {
			auto* actor = RE::TESForm::LookupByID<RE::Actor>(p.ref);
			if (!actor) {
				if (p.Is(kCaptive)) {
					logger::info("registry: captive {:08X} no longer exists - dropped", p.ref);
				}
				Forget(p.ref);
				++dropped;
				continue;
			}
			if (!actor->IsPlayerRef() && In(actor, "DOMAnimatingFaction")) {
				Remove(actor, "DOMAnimatingFaction");
				++unmarked;
			}
			if (p.Is(kSlaver) && !p.Is(kCaptive)) {
				Project(actor);  // a recruited slaver's behaviour ranks (DOMActionGuard, DOMActionTravel ...) as its sheet says
				continue;
			}
			if (!p.Is(kCaptive)) {
				continue;
			}
			++captives;
			if (p.Is(kKept) && !p.Is(kSharedBase)) {
				auto* base = actor->GetActorBase();
				if (base && base->Respawns()) {
					base->SetActorBaseFlag(RE::ACTOR_BASE_DATA::Flag::kRespawn, false, true);
					++recleared;
				}
			}
			Project(actor);
		}
		logger::info("registry: {} captive(s) after load, {} re-protected from the cell reset, {} gone, {} scene mark(s) cleared", captives, recleared, dropped,
			unmarked);
	}
}
