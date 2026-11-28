#include "DiaryState.h"

#include "Forms.h"
#include "MindState.h"
#include "Personality.h"
#include "PersonalityData.h"
#include "Registry.h"
#include "Settings.h"
#include "Shim.h"
#include "Vm.h"

#include <nlohmann/json.hpp>
#include <random>

// Diary of Mine 8.5.6f DOM_Diary (state, memory notifications, the books) natively. Line numbers: DOM_Diary.psc unless
// another script is named (M = DOM_Mind, A = DOM_Actor, C = DOM_Core, B = DOM_DiaryBook, P = DOM_PlayerAlias).
// Owner's rules: a bug of DoM is fixed and commented "DoM bug, fixed"; no player-as-slave branches; main thread only.
namespace CoD::Diary
{
	namespace detail
	{
		namespace
		{
			std::unordered_map<RE::FormID, Memory> g_memories;
			Ledger                                  g_ledger;
			Tables                                  g_tables;
			std::mt19937                            g_rng{ std::random_device{}() };
		}

		std::unordered_map<RE::FormID, Memory>& Memories() { return g_memories; }
		Ledger&                                 TheLedger() { return g_ledger; }
		const Tables&                           Data() { return g_tables; }

		Who Find(RE::Actor* a_actor, bool a_create)
		{
			Who who;
			if (!a_actor) {
				return who;
			}
			who.actor = a_actor;
			if (a_create) {
				who.mem = &g_memories[a_actor->GetFormID()];
			} else if (const auto it = g_memories.find(a_actor->GetFormID()); it != g_memories.end()) {
				who.mem = &it->second;
			}
			who.mind = Mind::Find(a_actor);
			return who;
		}

		// ------------------------------------------------------------------------------------------------- the mind
		int MoodIndex(const Who& a_who) { return a_who.mind ? a_who.mind->GetMoodIndex() : 10; }
		int TrainingStatus(const Who& a_who) { return a_who.mind ? a_who.mind->training_status : 0; }
		bool IsSlave(const Who& a_who) { return a_who.mind ? a_who.mind->is_slave() : true; }
		bool IsDevoted(const Who& a_who) { return a_who.mind && a_who.mind->IsDevoted(); }

		bool IsRespectfulWritings(const Who& a_who)  // M 16468
		{
			if (!a_who.mind || !a_who.mind->is_slave()) {
				return !a_who.mind ? false : true;
			}
			if (!a_who.mind->should_be_respectful()) {
				return a_who.mind->IsBrainwashed();
			}
			return !a_who.mind->IsNotRespectfullyWriting(1.0f);
		}

		float Trait(const Who& a_who, int a_index)
		{
			if (!a_who.mind || a_index < 0 || a_index >= 12) {
				return 50.0f;
			}
			return a_who.mind->HEXACO_Traits[static_cast<std::size_t>(a_index)];
		}

		int ActorSex(RE::Actor* a_actor)
		{
			const auto* base = a_actor ? a_actor->GetActorBase() : nullptr;
			return base && base->GetSex() == RE::SEX::kFemale ? 1 : 0;
		}

		std::string Name(RE::Actor* a_actor)
		{
			const char* name = a_actor ? a_actor->GetDisplayFullName() : nullptr;
			return name ? name : "";
		}

		// ------------------------------------------------------------------------------------------------- tables
		namespace
		{
			std::filesystem::path StoragePath(std::string_view a_name)
			{
				return std::filesystem::current_path() / L"Data" / L"SKSE" / L"Plugins" / L"StorageUtilData" / L"Diary Of Mine" / std::filesystem::path(a_name);
			}

			nlohmann::json ReadJson(std::string_view a_name)
			{
				std::ifstream in(StoragePath(a_name));
				if (!in) {
					logger::error("diary: {} is missing - its texts stay empty", a_name);
					return {};
				}
				auto doc = nlohmann::json::parse(in, nullptr, false);
				if (doc.is_discarded() || !doc.is_object()) {
					logger::error("diary: {} is not readable JSON - its texts stay empty", a_name);
					return {};
				}
				return doc;
			}

			// a value read type-tolerantly: a string, a number, or the first element of a list
			std::string AsText(const nlohmann::json& a_value)
			{
				if (a_value.is_string()) {
					return a_value.get<std::string>();
				}
				if (a_value.is_array()) {
					return a_value.empty() ? std::string{} : AsText(a_value.front());
				}
				if (a_value.is_number_integer()) {
					return std::to_string(a_value.get<long long>());
				}
				if (a_value.is_number()) {
					return std::format("{}", a_value.get<double>());
				}
				return {};
			}

			int AsInt(const nlohmann::json& a_value)
			{
				if (a_value.is_number()) {
					return static_cast<int>(a_value.get<double>());
				}
				if (a_value.is_string()) {
					try {
						return std::stoi(a_value.get<std::string>());
					} catch (...) {
						return 0;
					}
				}
				if (a_value.is_array() && !a_value.empty()) {
					return AsInt(a_value.front());
				}
				return 0;
			}

			// JsonUtil sections: "stringList": { key: [...] } (a single string is a list of one)
			std::vector<std::string> StringList(const nlohmann::json& a_doc, std::string_view a_key)
			{
				std::vector<std::string> out;
				const auto section = a_doc.find("stringList");
				if (section == a_doc.end() || !section->is_object()) {
					return out;
				}
				for (const auto& [key, value] : section->items()) {
					if (Lower(key) != Lower(a_key)) {
						continue;
					}
					if (value.is_array()) {
						for (const auto& v : value) {
							out.push_back(AsText(v));
						}
					} else {
						out.push_back(AsText(value));
					}
				}
				return out;
			}

			std::vector<int> IntList(const nlohmann::json& a_doc, std::string_view a_key)
			{
				std::vector<int> out;
				const auto       section = a_doc.find("intList");
				if (section == a_doc.end() || !section->is_object()) {
					return out;
				}
				for (const auto& [key, value] : section->items()) {
					if (Lower(key) != Lower(a_key)) {
						continue;
					}
					if (value.is_array()) {
						for (const auto& v : value) {
							out.push_back(AsInt(v));
						}
					} else {
						out.push_back(AsInt(value));
					}
				}
				return out;
			}

			// PunishmentTypes.json / PraisingTypes.json: <base>.<key>.{name, desc, text}; JsonUtil.PathMembers order (by key)
			std::vector<Tables::Type> Types(const nlohmann::json& a_doc, std::string_view a_base)
			{
				std::vector<Tables::Type> out;
				const auto                base = a_doc.find(std::string(a_base));
				if (base == a_doc.end() || !base->is_object()) {
					return out;
				}
				for (const auto& [key, entry] : base->items()) {  // nlohmann objects iterate sorted by key
					Tables::Type type;
					if (entry.is_object()) {
						type.name = entry.contains("name") ? AsText(entry["name"]) : key;
						type.desc = entry.contains("desc") ? AsText(entry["desc"]) : "";
						type.text = entry.contains("text") ? AsText(entry["text"]) : "";
					} else {
						type.name = key;
					}
					out.push_back(std::move(type));
				}
				return out;
			}

			void LoadTables()
			{
				auto& t = g_tables;
				t = {};
				try {
					const auto d = ReadJson("Descriptions.json");
					if (d.is_object()) {
						t.moodStatus = StringList(d, "moodstatus");
						t.trainingStatus = StringList(d, "trainingstatus");
						t.behaviourStatus = StringList(d, "behaviourstatus");
						t.timeDescs = StringList(d, "timedescs");
						t.timeDiffDescs = StringList(d, "timediffdescs");
						t.femaleRelation = StringList(d, "femalerelation");
						t.maleRelation = StringList(d, "malerelation");
						t.counterDescs = StringList(d, "counterdescs");
						static constexpr const char* kLevels[7] = { "08", "16", "34", "50", "66", "84", "92" };
						for (int i = 0; i < 7; ++i) {
							t.feel[i] = StringList(d, std::string("feelmessage") + kLevels[i]);
							t.love[i] = StringList(d, std::string("lovemessage") + kLevels[i]);
							t.npcs[i] = StringList(d, std::string("npcsmessage") + kLevels[i]);
							t.npc2[i] = StringList(d, std::string("npc2message") + kLevels[i]);
						}
						t.traitLow = StringList(d, "traitmessagelow");
						t.traitLc1 = StringList(d, "traitmessagelc1");
						t.traitLc2 = StringList(d, "traitmessagelc2");
						t.traitHig = StringList(d, "traitmessagehig");
						t.traitHc1 = StringList(d, "traitmessagehc1");
						t.traitHc2 = StringList(d, "traitmessagehc2");
						t.correlLc1 = IntList(d, "traitcorrellc1");
						t.correlLc2 = IntList(d, "traitcorrellc2");
						t.correlHc1 = IntList(d, "traitcorrelhc1");
						t.correlHc2 = IntList(d, "traitcorrelhc2");
					}
					t.punishTypes = Types(ReadJson("PunishmentTypes.json"), "punishmentTypes");
					t.praiseTypes = Types(ReadJson("PraisingTypes.json"), "praiseTypes");
				} catch (const std::exception& e) {
					logger::error("diary: reading Diary of Mine's description tables failed ({}) - some texts stay empty", e.what());
				}
			}

			std::string ListAt(const std::vector<std::string>& a_list, int a_index, std::string_view a_fallback)
			{
				if (a_index >= static_cast<int>(a_list.size())) {
					a_index = 0;
				}
				if (a_index >= 0 && a_index < static_cast<int>(a_list.size())) {
					return a_list[static_cast<std::size_t>(a_index)];
				}
				return std::string(a_fallback);
			}

			const Tables::Type* TypeByName(const std::vector<Tables::Type>& a_types, std::string_view a_name)
			{
				if (a_types.empty()) {
					return nullptr;
				}
				for (const auto& t : a_types) {
					if (t.name == a_name) {
						return &t;
					}
				}
				return &a_types.front();  // GetJSON*TypeIndexByName: 0 when not found (C 2057)
			}
		}

		std::string MoodStatus(int a_index) { return ListAt(g_tables.moodStatus, a_index, "unknown mood"); }
		std::string TrainingStatusName(int a_index) { return ListAt(g_tables.trainingStatus, a_index, "Unknown status"); }
		std::string BehaviourStatus(int a_index) { return ListAt(g_tables.behaviourStatus, a_index, "Unknown status"); }

		std::string PunishmentTypeText(std::string_view a_name)
		{
			const auto* t = TypeByName(g_tables.punishTypes, a_name);
			return t ? t->text : "";
		}
		std::string PunishmentTypeDesc(std::string_view a_name)
		{
			const auto* t = TypeByName(g_tables.punishTypes, a_name);
			return t ? t->desc : "";
		}
		std::string PraisingTypeText(std::string_view a_name)
		{
			const auto* t = TypeByName(g_tables.praiseTypes, a_name);
			return t ? t->text : "tell";
		}
		std::string PraisingTypeDesc(std::string_view a_name)
		{
			const auto* t = TypeByName(g_tables.praiseTypes, a_name);
			return t ? t->desc : "";
		}

		std::string KinkReasonName(int a_index, int a_sex)  // C 1869
		{
			const auto& p = Personality::Data::Get();
			const auto& list = (a_sex % 2) == 1 ? p.kinkReasonsF : p.kinkReasonsM;
			if (a_index >= 0 && a_index < static_cast<int>(list.size())) {
				return list[static_cast<std::size_t>(a_index)];
			}
			return list.empty() ? std::string("no kink") : list.front();
		}

		// ------------------------------------------------------------------------------------------------- helpers
		float Now()
		{
			auto* calendar = RE::Calendar::GetSingleton();
			return calendar ? calendar->GetCurrentGameTime() : 0.0f;
		}

		// Utility.GameTimeToString printed "MM/DD/YYYY HH:MM". Deviation: the diary writes the day the way Skyrim names
		// it ("17th of Last Seed, 4E 201"); the date is counted from the calendar's current day.
		std::string GameTimeToString(float a_days)
		{
			static constexpr int         kLength[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
			static constexpr const char* kMonth[12] = { "Morning Star", "Sun's Dawn", "First Seed", "Rain's Hand", "Second Seed", "Midyear", "Sun's Height",
				"Last Seed", "Hearthfire", "Frostfall", "Sun's Dusk", "Evening Star" };
			auto* calendar = RE::Calendar::GetSingleton();
			if (!calendar || a_days <= 0.0f) {
				return "a day I can't remember";
			}
			int year = static_cast<int>(calendar->GetYear());
			int month = std::clamp(static_cast<int>(calendar->GetMonth()), 0, 11);
			int day = std::clamp(static_cast<int>(calendar->GetDay()), 1, kLength[month]);
			int delta = static_cast<int>(std::floor(a_days)) - static_cast<int>(std::floor(calendar->GetCurrentGameTime()));
			delta = std::clamp(delta, -36500, 36500);
			for (; delta > 0; --delta) {
				if (++day > kLength[month]) {
					day = 1;
					if (++month == 12) {
						month = 0;
						++year;
					}
				}
			}
			for (; delta < 0; ++delta) {
				if (--day < 1) {
					if (--month < 0) {
						month = 11;
						--year;
					}
					day = kLength[month];
				}
			}
			const int         tens = day % 100;
			const char*       suffix = (tens >= 11 && tens <= 13) ? "th" : day % 10 == 1 ? "st" : day % 10 == 2 ? "nd" : day % 10 == 3 ? "rd" : "th";
			return std::format("the {}{} of {}, 4E {}", day, suffix, kMonth[month], year);
		}

		std::string LocationName(RE::Actor* a_actor)  // DOM_Util 62
		{
			if (!a_actor) {
				return "the wilderness";
			}
			const auto cellName = [&]() -> std::string {
				auto* cell = a_actor->GetParentCell();
				const char* name = cell ? cell->GetFullName() : nullptr;
				return name && *name ? name : "the wilderness";
			};
			auto* location = a_actor->GetCurrentLocation();
			if (!location) {
				return cellName();
			}
			const char* name = location->GetFullName();
			return name && *name ? std::string(name) : cellName();
		}

		int TimeIndex(float a_before, float a_origin)  // 2417
		{
			if (a_origin == 0.0f) {
				return 1;
			}
			const float elapsed = a_before - a_origin;
			if (elapsed < 0.0f) {
				return 2;
			}
			if (elapsed < 1.0f) {
				const float hours = elapsed * 24.0f;
				if (hours < 0.84f) {
					const float minutes = hours * 60.0f;
					return minutes < 5.0f ? 3 : minutes < 24.0f ? 4 : 5;
				}
				return hours < 1.24f ? 6 : hours < 20.4f ? 7 : hours < 23.8f ? 8 : 9;
			}
			static constexpr float kLimits[] = { 1.24f, 1.84f, 2.24f, 6.12f, 8.42f, 11.09f, 20.64f, 50.11f, 90.36f, 150.36f, 300.01f, 407.56f, 666.66f, 800.08f,
				1000.01f, 3000.1f, 10000.1f };
			for (int i = 0; i < static_cast<int>(std::size(kLimits)); ++i) {
				if (elapsed < kLimits[i]) {
					return 9 + i;
				}
			}
			return 0;
		}

		// DoM bug, fixed: GetTimeIndex answers up to 25 while both description lists have 25 entries (0..24); the
		// Generator then fell back to entry 0 ("I can't remember when") for anything older than 3000 days. Clamped to the last.
		std::string DifferenceTimeString(float a_before, float a_origin)  // 2407
		{
			const auto& list = g_tables.timeDiffDescs;
			const int   idx = std::min(TimeIndex(a_before, a_origin), static_cast<int>(list.size()) - 1);
			return ListAt(list, idx, "After a certain amount of time");
		}

		std::string ElapsedTimeString(float a_origin)  // 2412
		{
			const auto& list = g_tables.timeDescs;
			const int   idx = std::min(TimeIndex(Now(), a_origin), static_cast<int>(list.size()) - 1);
			return ListAt(list, idx, "Ages ago");
		}

		float RandomFloat() { return std::uniform_real_distribution<float>(0.0f, 1.0f)(g_rng); }
		int   RandomInt(int a_min, int a_max) { return std::uniform_int_distribution<int>(a_min, std::max(a_min, a_max))(g_rng); }

		std::string PlaceOfOrigin(RE::Actor* a_actor) { return Personality::OriginName(a_actor, Personality::Origin::Place); }

		std::string Occupation(RE::Actor* a_actor)  // 220
		{
			using O = Personality::Origin;
			std::string job = Personality::OriginName(a_actor, O::Job);
			std::string emp = Personality::OriginName(a_actor, O::Employer);
			std::string skill = Personality::OriginName(a_actor, O::Trainer);
			std::string cls = Personality::OriginName(a_actor, O::Class);
			if (!job.empty() && !cls.empty()) {  // check for doubles
				if (job.find(cls) != std::string::npos) {
					cls.clear();
				} else if (cls.find(job) != std::string::npos) {
					job = cls;
					cls.clear();
				}
			}
			if (!cls.empty()) {
				if (cls == "Archer" || cls == "Assassin") {
					cls = "an " + cls;
				} else if (cls != "Missile" && cls != "Melee") {
					cls = "a " + cls;
				}
			}
			if (job.empty() && !cls.empty()) {
				job = cls;
				cls.clear();
			}
			if (job.empty()) {
				if (emp.empty()) {
					return skill.empty() ? "" : "a trainer in " + skill;
				}
				return skill.empty() ? "working in " + emp : "working in " + emp + " and a trainer in " + skill;
			}
			if (cls.empty()) {
				if (emp.empty()) {
					return skill.empty() ? job : job + " and a trainer in " + skill;
				}
				return skill.empty() ? job + " in " + emp : job + " in " + emp + " and a trainer in " + skill;
			}
			if (emp.empty()) {
				return skill.empty() ? job + " and " + cls : job + " and " + cls + ". I am also a trainer in " + skill;
			}
			return skill.empty() ? job + " and " + cls + " in " + emp : job + " and " + cls + " in " + emp + ". I am also a trainer in " + skill;
		}

		std::vector<RE::Actor*> Slaves()
		{
			std::vector<RE::Actor*> out;
			for (const auto id : Registry::Captives()) {
				const auto* person = Registry::Find(id);
				if (!person || !person->Is(Registry::kCaptive)) {
					continue;
				}
				if (auto* actor = RE::TESForm::LookupByID<RE::Actor>(id); actor && !Forms::IsDeadState(actor)) {
					out.push_back(actor);
				}
			}
			return out;
		}

		// DOM_Mind keeps hidden_kinks_slot / known_kinks_slot; the registry holds them as DOMHiddenKink0..7 /
		// DOMKnownKink0..7 ranks (Personality::OnCaptured writes them), rank = kink index, 0 = empty slot
		namespace
		{
			std::vector<int> KinkSlots(RE::Actor* a_actor, std::string_view a_prefix)
			{
				std::vector<int> out;
				for (int i = 0; i < 8; ++i) {
					const int rank = Registry::Rank(a_actor, std::format("{}{}", a_prefix, i));
					if (rank > 0) {
						out.push_back(rank);
					}
				}
				return out;
			}
		}

		int HiddenKinkCount(RE::Actor* a_actor) { return a_actor ? static_cast<int>(KinkSlots(a_actor, "DOMHiddenKink").size()) : 0; }

		int AnyHiddenKink(RE::Actor* a_actor)  // M 17769: a hidden kink that is not known yet, -1 when all are known
		{
			if (!a_actor) {
				return -1;
			}
			const auto hidden = KinkSlots(a_actor, "DOMHiddenKink");
			const auto known = KinkSlots(a_actor, "DOMKnownKink");
			std::vector<int> unknown;
			for (const int k : hidden) {
				if (std::ranges::find(known, k) == known.end()) {
					unknown.push_back(k);
				}
			}
			if (unknown.empty()) {
				return -1;
			}
			return unknown[static_cast<std::size_t>(RandomInt(0, static_cast<int>(unknown.size()) - 1))];
		}

		// ---------------------------------------------------------------------------- the owner (GetOwner* 3864-4001)
		// The captives of this mod belong to the player (is_player_slave): DOMPlayerAlias.GetPlayer* - the player's
		// title and pronouns by sex. The branch for another owner (actor_owner) is kept for a mind that names one.
		namespace
		{
			bool PlayerIsFemale() { return ActorSex(RE::PlayerCharacter::GetSingleton()) == 1; }

			// 0 = the player, 1 = another owner, 2 = several owners ("Masters")
			int OwnerKind(const Who& a_who, bool& a_female)
			{
				if (!a_who.mind) {
					a_female = false;
					return 2;
				}
				if (a_who.mind->is_player_slave()) {
					a_female = PlayerIsFemale();
					return 0;
				}
				if (auto* owner = a_who.mind->actor_owner ? RE::TESForm::LookupByID<RE::Actor>(a_who.mind->actor_owner) : nullptr) {
					a_female = ActorSex(owner) == 1;
					return 1;
				}
				a_female = false;
				return 2;
			}
		}

		std::string OwnerPossessive(const Who& a_who)
		{
			bool f;
			return OwnerKind(a_who, f) == 2 ? "their" : (f ? "her" : "his");
		}
		std::string OwnerObjective(const Who& a_who)
		{
			bool       f;
			const auto k = OwnerKind(a_who, f);
			if (k == 1 && !a_who.mind->actor_owner_objective.empty()) {
				return a_who.mind->actor_owner_objective;
			}
			return k == 2 ? "them" : (f ? "her" : "him");
		}
		std::string OwnerPronoun(const Who& a_who)
		{
			bool       f;
			const auto k = OwnerKind(a_who, f);
			if (k == 1 && !a_who.mind->actor_owner_pronoun.empty()) {
				return a_who.mind->actor_owner_pronoun;
			}
			return k == 2 ? "they" : (f ? "she" : "he");
		}
		std::string OwnerBeVerb(const Who& a_who)
		{
			bool f;
			return OwnerKind(a_who, f) == 2 ? "are" : "is";
		}
		// DoM bug, fixed: GetOwnerHaveVerb (3919) answered "is" / "are" for another owner ("he is feelings of his own")
		std::string OwnerHaveVerb(const Who& a_who)
		{
			bool f;
			return OwnerKind(a_who, f) == 2 ? "have" : "has";
		}
		std::string OwnerTitle(const Who& a_who)
		{
			bool       f;
			const auto k = OwnerKind(a_who, f);
			if (k == 1 && !a_who.mind->actor_owner_title.empty()) {
				return a_who.mind->actor_owner_title;
			}
			return k == 2 ? "Masters" : (f ? "Mistress" : "Master");
		}
		std::string OwnerBadName(const Who& a_who)
		{
			bool f;
			return OwnerKind(a_who, f) == 2 ? "bastards" : (f ? "bitch" : "bastard");
		}
		std::string OwnerNeutralName(const Who& a_who)
		{
			bool f;
			return OwnerKind(a_who, f) == 2 ? "persons" : (f ? "girl" : "guy");
		}
		std::string OwnerDemonstrative(const Who& a_who)
		{
			bool f;
			return OwnerKind(a_who, f) == 2 ? "these" : "this";
		}
		std::string OwnerTitleIfRespectful(const Who& a_who, bool a_respectful)  // 3948; P 671 for the player
		{
			bool f;
			if (OwnerKind(a_who, f) == 0) {
				return a_respectful ? OwnerTitle(a_who) : "this " + OwnerBadName(a_who);
			}
			return a_respectful ? OwnerTitle(a_who) : OwnerBadName(a_who);
		}

		// ---------------------------------------------------------------------------- message boxes (DOM_Util 506-540)
		int FindSplitPoint(const std::string& a_text)  // DOM_Util 753
		{
			const int len = static_cast<int>(a_text.size());
			if (len == 0) {
				return -1;
			}
			const int middle = len / 2;
			int       out = -1, in = -1;
			for (int i = middle; i < len; ++i) {
				if (a_text[static_cast<std::size_t>(i)] == '.') {
					out = i;
					break;
				}
			}
			for (int i = middle - 1; i >= 0; --i) {
				if (a_text[static_cast<std::size_t>(i)] == '.') {
					in = i;
					break;
				}
			}
			if (out < 0) {
				return in;
			}
			if (in < 0) {
				return out;
			}
			return (out - middle > middle - in) ? in : out;
		}

		namespace
		{
			void MessageBox(const std::string& a_text)  // DOM_Util.SendMessage 506: Debug.MessageBox
			{
				if (!a_text.empty()) {
					Vm::CallStatic("Debug", "MessageBox", Vm::Callback{}, a_text);
				}
			}
		}

		void SendMessage2(const std::string& a_text)  // DOM_Util 510
		{
			if (a_text.empty()) {
				return;
			}
			if (a_text.size() < 512) {
				MessageBox(a_text);
				return;
			}
			const int   split = FindSplitPoint(a_text);
			std::string part1 = split < 0 ? a_text : a_text.substr(0, static_cast<std::size_t>(split) + 1);
			std::string part2;
			if (split >= 0) {
				std::size_t start = static_cast<std::size_t>(split) + 1;
				while (start < a_text.size() && a_text[start] == ' ') {
					++start;
				}
				part2 = a_text.substr(start);
			}
			MessageBox(part1);
			MessageBox(part2);
		}
	}

	using namespace detail;

	namespace
	{
		constexpr std::uint32_t kRecord = 'DIAR';
		constexpr std::uint32_t kVersion = 1;
		constexpr const char*   kDiary = "DOM_Diary";

		bool Toggle(std::string_view a_key) { return Settings::Bool(a_key); }

		// the toggles every Notify* starts with (e.g. 875-880)
		bool Allowed(const Who& a_who)
		{
			const bool slave = IsSlave(a_who);
			if (!Toggle("SlaveDiaryToggle") && slave) {
				return false;
			}
			if (!Toggle("SlaverDiaryToggle") && !slave) {
				return false;
			}
			return true;
		}

	}

	// -------------------------------------------------------------------------- the memory store (DOM_Mind 2838-3287)
	// The only store of memories: Mind's memory functions (MindLife.cpp) call these with the captive's entry.
	namespace detail
	{
		Memory* MemoryOf(RE::FormID a_actor, bool a_create)
		{
			if (!a_actor) {
				return nullptr;
			}
			if (a_create) {
				return &g_memories[a_actor];
			}
			const auto it = g_memories.find(a_actor);
			return it == g_memories.end() ? nullptr : &it->second;
		}

		void CollapseMemory(Memory& a_mem, int a_index)  // M 3201
		{
			// DoM bug, fixed: CollapseMemory returned while memory_entries - 1 <= 0 (M 3203), so a single memory could
			// not be removed (MCM / content calls)
			if (a_index < 0 || a_index >= static_cast<int>(a_mem.entries.size())) {
				return;
			}
			const int cat = a_mem.entries[static_cast<std::size_t>(a_index)].cat;
			if (cat >= 0 && cat < kMaxEntries) {
				a_mem.ncat[static_cast<std::size_t>(cat)] -= 1;
			}
			// DoM bug, fixed: CollapseMemory moved every array but memory_abuse_ntimes, so after a collapse each later
			// memory carried the repeat count of its neighbour ("twice" on an event that happened once). The entry is
			// removed whole; as in DoM the texts of the moved memories are composed again.
			a_mem.entries.erase(a_mem.entries.begin() + a_index);
			for (std::size_t i = static_cast<std::size_t>(a_index); i < a_mem.entries.size(); ++i) {
				a_mem.entries[i].txt.clear();
			}
		}

		bool MergeMemories(Memory& a_mem)  // M 3043
		{
			int n = static_cast<int>(a_mem.entries.size()) - 1;
			if (n <= 0) {
				return true;
			}
			auto& e = a_mem.entries;
			int   idx = 1, prevIdx = 0;
			bool  someLost = false;
			int   prevCat = e[0].cat;
			auto  prevType = e[0].type, prevReason = e[0].reason;
			bool  prevFlag = e[0].flag;
			// DoM bug, fixed: DoM looped "while idx < n" with n = memory_entries - 1 (M 3044-3058), so the newest memory
			// was never compared with the one before it
			while (idx <= n) {
				auto&       cur = e[static_cast<std::size_t>(idx)];
				bool        lost = false;
				if (prevCat == cur.cat && prevReason == cur.reason && prevFlag == cur.flag) {
					if (prevType == cur.type || cur.cat == 13 || cur.cat == 14) {  // same type or kiss/check with same outcome
						lost = true;
					}
				} else if (prevCat == cur.cat && prevType == cur.type && cur.cat <= 2) {  // merge praising and punishment
					lost = true;
					auto& prevReasonRef = e[static_cast<std::size_t>(prevIdx)].reason;
					if (prevReasonRef.empty() || prevReasonRef == "no reason") {
						prevReasonRef = cur.reason;
					} else if (!cur.reason.empty() && cur.reason != "no reason") {
						prevReasonRef += ", " + cur.reason;
					}
				}
				if (lost) {
					someLost = true;
					auto& prev = e[static_cast<std::size_t>(prevIdx)];
					prev.ntimes = std::max(prev.ntimes, 1) + 1;
					prev.txt.clear();
					CollapseMemory(a_mem, idx);
					n = static_cast<int>(e.size()) - 1;
				} else {
					prevCat = cur.cat;
					prevType = cur.type;
					prevReason = cur.reason;
					prevFlag = cur.flag;
					prevIdx = idx;
					++idx;
				}
			}
			return someLost;
		}

	}

	namespace
	{
		// M FreeSomeNotSoImportantMemory 3106 (a_more = false) / FreeSomeMoreImportantMemory 3142 (a_more = true)
		bool FreeSome(Memory& a_mem, int a_catLevel, bool a_more)
		{
			int n = static_cast<int>(a_mem.entries.size()) - 1;
			if (n <= 0) {
				return true;
			}
			bool someLost = false, prevLost = false;
			int  prevCat = a_mem.entries[0].cat;
			for (int idx = 1; idx < n; ++idx) {
				int  cat = a_mem.entries[static_cast<std::size_t>(idx)].cat;
				bool lost = false;
				if (prevLost) {
					prevLost = false;
				} else if (a_more ? cat < a_catLevel : (cat <= a_catLevel && prevCat == cat)) {
					lost = someLost = prevLost = true;
				}
				if (lost) {
					CollapseMemory(a_mem, idx);
					n = static_cast<int>(a_mem.entries.size()) - 1;
					if (idx < static_cast<int>(a_mem.entries.size())) {
						cat = a_mem.entries[static_cast<std::size_t>(idx)].cat;
					}
				}
				prevCat = cat;
			}
			return someLost;
		}
	}

	namespace detail
	{
		bool FreeSomeNotSoImportantMemory(Memory& a_mem, int a_catLevel) { return FreeSome(a_mem, a_catLevel, false); }
		bool FreeSomeMoreImportantMemory(Memory& a_mem, int a_catLevel) { return FreeSome(a_mem, a_catLevel, true); }

		bool FreeSomeMemory(Memory& a_mem)  // M 3002
		{
			if (static_cast<int>(a_mem.entries.size()) < kMaxEntries) {
				return true;
			}
			return MergeMemories(a_mem) || FreeSome(a_mem, 1, false) || FreeSome(a_mem, 12, false) || FreeSome(a_mem, 12, true) || FreeSome(a_mem, 25, false) ||
			       FreeSome(a_mem, 25, true) || FreeSome(a_mem, 60, false) || FreeSome(a_mem, 60, true) || FreeSome(a_mem, 100, false) || FreeSome(a_mem, 100, true);
		}

		int StoreNewMemory(Memory& a_mem, int a_cat, float a_time, std::string a_loc, std::string a_type, std::string a_reason, int a_mood, int a_level,
			bool a_respectful, bool a_flag)  // M 3226
		{
			if (a_cat < 0 || a_cat >= kMaxEntries) {
				return -1;  // DoM indexed memory_abuse_ncat[cat] (an error out of 0..127)
			}
			if (static_cast<int>(a_mem.entries.size()) >= kMaxEntries && (!FreeSomeMemory(a_mem) || static_cast<int>(a_mem.entries.size()) >= kMaxEntries)) {
				return -1;  // memory is full, forget it
			}
			const int idx = static_cast<int>(a_mem.entries.size());
			// DoM bug, fixed: "if idx > 1" never merged the second memory into the first (a repeat of the first event
			// became a second entry); any previous memory is compared now
			if (idx > 0) {
				auto& prev = a_mem.entries.back();
				if (prev.cat == a_cat && (prev.type == a_type || a_cat == 13 || a_cat == 14) && prev.reason == a_reason) {
					prev.ntimes += 1;
					prev.txt.clear();
					return idx - 1;
				}
			}
			Entry e;
			e.time = a_time;
			e.cat = a_cat;
			e.mood = a_mood;
			e.level = a_level;
			e.ntimes = 1;
			e.respectful = a_respectful;
			e.flag = a_flag;
			e.loc = std::move(a_loc);
			e.type = std::move(a_type);
			e.reason = std::move(a_reason);
			a_mem.entries.push_back(std::move(e));
			a_mem.ncat[static_cast<std::size_t>(a_cat)] += 1;
			return idx;
		}

		void ResetTextMemories(Memory& a_mem)  // M 3177
		{
			for (auto& e : a_mem.entries) {
				e.txt.clear();
			}
			a_mem.capture_txt.clear();
			a_mem.origin_txt.clear();
			a_mem.description_txt.clear();
			a_mem.journal1_txt.clear();
			a_mem.journal2_txt.clear();
		}

		void ResetAllMemories(Memory& a_mem)  // M 3191
		{
			// DoM bug, fixed: ResetAllMemories (M 3191) and ClearMemories (M 2838) set memory_entries = 0 but kept
			// memory_abuse_ncat, so HasMemory still answered true for the forgotten categories and the "for the first
			// time" memories (shock 29, broken 30, in love 31) were never written again
			a_mem.entries.clear();
			a_mem.ncat.fill(0);
		}

		void ClearMemories(Memory& a_mem)  // M 2838
		{
			ResetTextMemories(a_mem);
			ResetAllMemories(a_mem);
			a_mem.capture_time = 0.0f;
			a_mem.capture_mood = -1;
			a_mem.capture_ntimes = 0;
			a_mem.capture_rtimes = 0;
			a_mem.capture_ftimes = 0;
		}

		bool LastMemoryIsCat(const Memory& a_mem, int a_cat, std::string_view a_type)  // M 3263
		{
			if (a_mem.entries.empty() || a_mem.entries.back().cat != a_cat) {
				return false;
			}
			return a_type.empty() || a_mem.entries.back().type == a_type;
		}
	}

	namespace
	{

		// the common body of every memory notification: StoreNewMemory(cat, now, here, ...) + SetTextSlave*(idx) +
		// RegisterNewMemory(idx). RegisterNewMemory only sends the external "DiaryUpdate" mod event: dropped, like every
		// SendExternalEvent* of the port.
		int Remember(Who& a_who, int a_cat, std::string a_type, std::string a_reason, bool a_flag, int a_mood = -100, int a_level = -100)
		{
			if (!a_who.mem) {
				return -1;
			}
			const int mood = a_mood == -100 ? MoodIndex(a_who) : a_mood;
			const int level = a_level == -100 ? TrainingStatus(a_who) : a_level;
			const int idx = StoreNewMemory(*a_who.mem, a_cat, Now(), LocationName(a_who.actor), std::move(a_type), std::move(a_reason), mood, level,
				IsRespectfulWritings(a_who), a_flag);
			if (idx >= 0) {
				SetEntryText(a_who, idx);
				logger::info("diary: {} {:08X} remembers #{} (category {}): {}", Name(a_who.actor), a_who.actor->GetFormID(), idx, a_cat,
					a_who.mem->entries[static_cast<std::size_t>(idx)].txt);
			}
			return idx;
		}

		bool DevotedFlag(const Who& a_who) { return IsDevoted(a_who) || !IsSlave(a_who); }  // "akMind.IsDevoted() || !akMind.is_slave"

		void ResetLedgerSummaries(bool a_combat, bool a_ransom)
		{
			auto& q = g_ledger;
			q.mood_txt.clear();
			q.behaviour_txt.clear();
			q.total_txt.clear();
			q.origin_txt.clear();
			if (a_combat) {
				q.combat_txt.clear();
			}
			if (a_ransom) {
				q.ransom_txt.clear();
			}
		}

		// ---------------------------------------------------------------------- the books (DOM_DiaryBook, 283-453)
		struct Books
		{
			std::vector<RE::TESObjectREFR*> slave;  // diaryArray: one per DOM02 slave slot
			RE::TESObjectREFR*              ledger{ nullptr };
			RE::TESObjectREFR*              journal{ nullptr };
			RE::TESObjectREFR*              readPlayer{ nullptr };
			RE::TESObjectREFR*              readSlave{ nullptr };
			RE::TESObjectREFR*              readSlaver{ nullptr };
			RE::TESObjectREFR*              marker{ nullptr };
			RE::BGSMessage*                 pageMessage{ nullptr };
			RE::TESObjectREFR*              messageText{ nullptr };
			std::vector<std::int32_t>       slotAliases;  // DOM_SlaveManager.actorAliases, as alias IDs
		} g_books;

		int SlotOf(RE::Actor* a_actor)  // DOM02.GetAliasIndex
		{
			const auto* person = Registry::Find(a_actor);
			if (!person || person->aliasID < 0) {
				return -1;
			}
			const auto it = std::ranges::find(g_books.slotAliases, person->aliasID);
			return it == g_books.slotAliases.end() ? -1 : static_cast<int>(it - g_books.slotAliases.begin());
		}

		RE::TESObjectREFR* BookOf(RE::Actor* a_actor)  // GetDiary 283 (slaves only: no slaver diaries, no player slave)
		{
			const int slot = SlotOf(a_actor);
			return slot >= 0 && slot < static_cast<int>(g_books.slave.size()) ? g_books.slave[static_cast<std::size_t>(slot)] : nullptr;
		}

		RE::Actor* OwnerOfBook(const RE::TESObjectREFR* a_book)
		{
			const auto it = std::ranges::find(g_books.slave, a_book);
			if (!a_book || it == g_books.slave.end()) {
				return nullptr;
			}
			const auto slot = static_cast<std::size_t>(it - g_books.slave.begin());
			if (slot >= g_books.slotAliases.size()) {
				return nullptr;
			}
			for (const auto id : Registry::Captives()) {
				const auto* person = Registry::Find(id);
				if (person && person->Is(Registry::kCaptive) && person->aliasID == g_books.slotAliases[slot]) {
					return RE::TESForm::LookupByID<RE::Actor>(id);
				}
			}
			return nullptr;
		}

		void SetBookName(RE::TESObjectREFR* a_book, const std::string& a_name)
		{
			if (!a_book) {
				return;
			}
			a_book->SetDisplayName(a_name, true);
			// the base of each diary is its own record (DoMDiary000..127), never shared with NPCs: B SetAsMyDiary renames it too
			if (auto* full = a_book->GetBaseObject() ? a_book->GetBaseObject()->As<RE::TESFullName>() : nullptr) {
				full->fullName = a_name;
			}
		}

		bool Holds(RE::TESObjectREFR* a_container, RE::TESObjectREFR* a_book)
		{
			auto* base = a_book ? a_book->GetBaseObject() : nullptr;
			if (!a_container || !base) {
				return false;
			}
			const auto counts = a_container->GetInventoryCounts([base](RE::TESBoundObject& a_object) { return &a_object == base; });
			return !counts.empty() && counts.begin()->second > 0;
		}

		// B SetAsMyDiary 89: "Diary of <name>", into the given container
		void SetAsMyDiary(RE::TESObjectREFR* a_book, RE::Actor* a_actor, RE::TESObjectREFR* a_container)
		{
			if (!a_book) {
				return;
			}
			if (a_actor) {
				SetBookName(a_book, "Diary of " + Name(a_actor));
			}
			Vm::CallNative(a_book, "SetActorOwner", Vm::Callback{}, static_cast<RE::TESNPC*>(nullptr));
			if (a_container && !Holds(a_container, a_book)) {
				Vm::CallNative(a_container, "AddItem", Vm::Callback{}, static_cast<RE::TESForm*>(a_book), 1, true);
			}
		}

		void CloseDiaryBook(RE::TESObjectREFR* a_book)  // CloseDiary 411
		{
			if (!a_book || !g_books.marker) {
				return;
			}
			Vm::CallNative(a_book, "MoveTo", Vm::Callback{}, g_books.marker, 0.0f, 0.0f, 0.0f, true);
			SetBookName(a_book, "A Diary");
		}

		// CheckDiaryByIndex 309: the captive's diary is named after it and sits in its inventory; capture facts that
		// are still unknown are filled in
		void CheckDiary(RE::Actor* a_actor)
		{
			if (!a_actor) {
				return;
			}
			auto* book = BookOf(a_actor);
			auto  who = Find(a_actor, true);
			auto& m = *who.mem;
			if (m.capture_time == 0.0f) {
				m.capture_time = Now();
			}
			if (m.capture_mood <= 0) {
				m.capture_mood = MoodIndex(who);
			}
			if (m.capture_occupation.empty()) {
				m.capture_occupation = Occupation(a_actor);
			}
			if (m.capture_location.empty()) {
				m.capture_location = LocationName(a_actor);
			}
			if (m.capture_origin.empty()) {
				m.capture_origin = PlaceOfOrigin(a_actor);
			}
			if (m.capture_type.empty()) {
				m.capture_type = "overwhelmed";
			}
			if (!book) {
				return;
			}
			const std::string name = "Diary of " + Name(a_actor);
			const char*       shown = book->GetDisplayFullName();
			if (shown && name == shown && Holds(a_actor, book)) {
				return;  // already set
			}
			SetAsMyDiary(book, a_actor, a_actor);
		}

		// ---------------------------------------------------------------------- composing the book
		struct Pending
		{
			bool       book{ false };    // a book waits to be shown (the cover's book menu is closed first)
			bool       ledger{ false };
			RE::FormID actor{ 0 };
			int        waited{ 0 };      // ticks spent waiting for the cover's book menu to close
			bool       pages{ false };   // a message-box page waits to be shown
			int        page{ 0 };
			bool       pageOpen{ false };  // a page is on screen: its button decides the next
			bool       pageLedger{ false };
			RE::FormID pageActor{ 0 };
		} g_pending;
		std::chrono::steady_clock::time_point g_ownBookUntil{};  // OnRead events right after our own book are ignored

		// the slave diary book (DoMDiaryReadSlave text, A0D466) with UpdateSlaveText 696 as its content
		std::string SlaveBookText(RE::Actor* a_actor)
		{
			auto who = Find(a_actor, true);
			auto& m = *who.mem;
			std::string text = "<font face=\"$HandwrittenFont\">\n\n";
			const auto  para = [&](const std::string& a_par) {
                if (!a_par.empty()) {
                    text += a_par + "\n\n";
                }
			};
			para(PresentationText(who));
			para(Journal1(who));
			para(Journal2(who));
			para(CaptureText(who));
			const int nent = static_cast<int>(m.entries.size());
			if (nent > 0) {
				para(EntryText(who, 0));  // DiarySummary: the first memory
			}
			// The paragraphs (UpdateSlaveText 720-764): at most MaxNumberOfParagraph of the later memories, the last one
			// always shown. DoM bug, fixed: with more than twice as many memories as paragraphs the step was
			// (nent - npar) / npar, so the book stopped half-way through the memories and jumped to the last; the
			// memories are now sampled evenly from the second to the last. DoM bug, fixed: the paragraph list of the
			// quest bound two paragraphs (81, 86) to the same text slot, so two memories were never shown - the book is
			// composed directly now and has no slots.
			const int npar = std::clamp(Settings::Int("MaxNumberOfParagraph"), 1, kMaxEntries);
			const int later = nent - 1;
			if (later > 0) {
				if (later <= npar) {
					for (int i = 1; i < nent; ++i) {
						para(EntryText(who, i));
					}
				} else {
					int last = 0;
					for (int k = 0; k < npar; ++k) {
						const int i = 1 + static_cast<int>(std::lround(static_cast<double>(k) * (later - 1) / std::max(1, npar - 1)));
						if (i != last && i < nent) {
							para(EntryText(who, i));
							last = i;
						}
					}
				}
			}
			// DoM bug, fixed: the book text carried stray paragraph counters ("32", "64", "96", "128") between paragraphs
			para(TraitsVerboseMessage(a_actor));
			if (IsSlave(who)) {
				para(FeelingsVerboseMessage(a_actor));
			}
			para(StatsMessage(a_actor));
			para(MoodMessage(a_actor));
			return text;
		}

		// the ledger book (DoMDiaryReadPlayer text, A4F1C3) with UpdatePlayerText 669 as its content
		std::string LedgerBookText()
		{
			static constexpr const char* kHeadings[] = { "Startup", "Stock report", "Quality management", "Inventory", "Performance", "Accounting", "Storage",
				"Procurement", "Processing", "Training", "Wellbeing", "Interest", "Team building", "Headquarters", "Joint ventures", "Sales report", "Partnerships",
				"Service", "Security", "Latest report" };
			// UpdatePlayerText fills DiaryTitle, DiarySubTitle, DiarySummary and DiaryParagraph0..16 in this order:
			// first capture, total, training, behaviour, mood, value, location, origin, sex, punishment, praise, chat,
			// slavers, home, ransom, sold, release, maid, combat, last capture. DoM bug, fixed: the last capture went to
			// DiaryParagraph16, which the ledger book does not show; its "Latest report" (DiaryLastEntry) showed whatever
			// slave mood text was set last. The ledger order of GetNextParagraphTextPlayer (532) is used for both.
			static constexpr int kOrder[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19 };
			ClearLedgerCache();
			std::string text = "<font face=\"$HandwrittenFont\">\n\n<i>My diary as a slaver,</i>\n\n";
			for (std::size_t i = 0; i < std::size(kOrder); ++i) {
				if (i > 0) {
					text += "[pagebreak]\n";
				}
				text += std::format("<u>{}:</u>\n{}\n", kHeadings[i], LedgerParagraph(kOrder[i]));
			}
			return text;
		}

		void OpenBookMenu(const std::string& a_text, RE::TESObjectREFR* a_readable)
		{
			using func_t = void (*)(const RE::BSString&, const RE::ExtraDataList*, RE::TESObjectREFR*, RE::TESObjectBOOK*, const RE::NiPoint3&, const RE::NiMatrix3&, float, bool);
			// RE::BookMenu::OpenMenu_Impl (CommonLib's own relocation of OpenMenuFromBaseForm), with our text instead of the book's
			static REL::Relocation<func_t> open{ RELOCATION_ID(50122, 51053) };
			auto* book = a_readable && a_readable->GetBaseObject() ? a_readable->GetBaseObject()->As<RE::TESObjectBOOK>() : nullptr;
			RE::NiMatrix3 rot{};
			rot.SetEulerAnglesXYZ(-0.05f, -0.05f, 1.50f);
			// a BSString holds at most 64 KB: a longer diary is cut at a paragraph
			std::string text = a_text;
			if (text.size() > 60000) {
				const auto cut = text.rfind("\n\n", 60000);
				text.resize(cut == std::string::npos ? 60000 : cut);
			}
			const RE::BSString desc(text.c_str());
			g_ownBookUntil = std::chrono::steady_clock::now() + 1500ms;
			open(desc, nullptr, nullptr, book, RE::NiPoint3(), rot, 1.0f, true);
		}

		// ---------------------------------------------------------------------- the message-box pages (OpenDiary 421)
		int NextPageLedger(int a_page, int a_button)  // GetNextParagraphIndexPlayer 455
		{
			switch (a_button) {
			case 0:
			case 7:
				return 0;
			case 1:
				return std::max(0, a_page - 10);
			case 2:
				return std::max(0, a_page - 1);
			case 3:
				return std::min(kLedgerParagraphs - 1, a_page + 1);
			case 4:
				return std::min(kLedgerParagraphs - 1, a_page + 10);
			case 5:
				return 9;
			default:
				return kLedgerParagraphs - 1;
			}
		}

		int NextPageSlave(int a_page, int a_button, int a_entries)  // GetNextParagraphIndexSlave 493
		{
			const int last = a_entries + 7;  // 4 paragraphs before the memories, 4 after
			switch (a_button) {
			case 0:
			case 7:
				return 0;
			case 1:
				return std::max(0, a_page - 10);
			case 2:
				return std::max(0, a_page - 1);
			case 3:
				return std::min(last, a_page + 1);
			case 4:
				return std::min(last, a_page + 10);
			case 5:
				return a_entries + 3;
			default:
				return last;
			}
		}

		std::string SlavePageText(RE::Actor* a_actor, int a_page)  // GetNextParagraphTextSlave 596
		{
			auto who = Find(a_actor, true);
			switch (a_page) {
			case 0:
				return PresentationText(who);
			case 1:
				return Journal1(who);
			case 2:
				return Journal2(who);
			case 3:
				return CaptureText(who);
			default:
				break;
			}
			const int ient = a_page - 4;
			const int nent = static_cast<int>(who.mem->entries.size());
			if (ient < nent) {
				return EntryText(who, ient);
			}
			switch (ient - nent) {
			case 0:
				return TraitsVerboseMessage(a_actor);
			case 1:
				return FeelingsVerboseMessage(a_actor);
			case 2:
				return StatsMessage(a_actor);
			case 3:
				return MoodMessage(a_actor);
			default:
				return "";
			}
		}

		void ShowPage()
		{
			auto& p = g_pending;
			p.pages = false;
			auto* actor = p.pageLedger ? nullptr : RE::TESForm::LookupByID<RE::Actor>(p.pageActor);
			if (!p.pageLedger && !actor) {
				return;
			}
			std::string text = p.pageLedger ? LedgerParagraph(p.page) : SlavePageText(actor, p.page);
			if (text.empty()) {
				text = " ";
			}
			// the message's text is <Alias=DiaryMessageText>: the name of that reference's base object (442)
			auto* base = g_books.messageText ? g_books.messageText->GetBaseObject() : nullptr;
			auto* full = base ? base->As<RE::TESFullName>() : nullptr;
			if (!g_books.pageMessage || !full) {
				SendMessage2(text);  // without the forms: one plain page
				return;
			}
			full->fullName = text;
			p.pageOpen = true;
			Vm::CallNative(g_books.pageMessage, "Show", Vm::OnResult([](RE::BSScript::Variable a_result) {
				auto& q = g_pending;
				q.pageOpen = false;
				const int button = a_result.IsInt() ? a_result.GetSInt() : 7;
				if (button == 7 || button < 0) {  // Exit
					return;
				}
				if (q.pageLedger) {
					q.page = NextPageLedger(q.page, button);
				} else {
					auto* who = RE::TESForm::LookupByID<RE::Actor>(q.pageActor);
					const auto it = who ? g_memories.find(who->GetFormID()) : g_memories.end();
					q.page = NextPageSlave(q.page, button, it == g_memories.end() ? 0 : static_cast<int>(it->second.entries.size()));
				}
				q.pages = true;  // shown by the next tick, never from inside the callback
			}),
				0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
		}

		// ---------------------------------------------------------------------- co-save
		void W(SKSE::SerializationInterface* a_s, const std::string& a_text)
		{
			const auto n = static_cast<std::uint32_t>(a_text.size());
			a_s->WriteRecordData(n);
			if (n) {
				a_s->WriteRecordData(a_text.data(), n);
			}
		}
		template <class T>
		void W(SKSE::SerializationInterface* a_s, const T& a_value)
		{
			a_s->WriteRecordData(a_value);
		}

		struct Reader
		{
			SKSE::SerializationInterface* s;
			bool                          ok{ true };

			template <class T>
			void operator()(T& a_value)
			{
				if (ok && s->ReadRecordData(a_value) != sizeof(T)) {
					ok = false;
				}
			}
			void operator()(std::string& a_text)
			{
				std::uint32_t n = 0;
				(*this)(n);
				if (!ok || n > (1u << 20)) {
					ok = false;
					return;
				}
				a_text.resize(n);
				if (n && s->ReadRecordData(a_text.data(), n) != n) {
					ok = false;
				}
			}
			void Form(RE::FormID& a_id)
			{
				(*this)(a_id);
				if (ok && a_id) {
					RE::FormID resolved = 0;
					a_id = s->ResolveFormID(a_id, resolved) ? resolved : 0;
				}
			}
		};

		// the ledger's fields in one fixed order, for writing and reading
		template <class F, class G>
		void LedgerFields(Ledger& q, F&& f, G&& form)
		{
			f(q.start_txt), f(q.start_time), f(q.start_name), f(q.start_loc), f(q.start_mood), f(q.start_gender), form(q.start_actor);
			f(q.last_txt), f(q.last_time), f(q.last_name), f(q.last_loc), f(q.last_mood), f(q.last_gender), form(q.last_actor);
			f(q.total_txt), f(q.origin_txt), f(q.combat_txt), f(q.mood_txt), f(q.behaviour_txt), f(q.total_capture), f(q.total_female), f(q.total_male);
			f(q.release_txt), f(q.release_time), f(q.release_total), f(q.release_name), f(q.release_mood), f(q.release_gender), form(q.release_actor);
			f(q.ransom_txt), f(q.ransom_time), f(q.ransom_total), f(q.ransom_name), f(q.ransom_mood), f(q.ransom_gender), form(q.ransom_actor);
			f(q.sex_txt), f(q.sex_total), f(q.sex_anal), f(q.sex_oral), f(q.sex_vaginal), f(q.sex_gender), f(q.sex_name), f(q.sex_mood), form(q.sex_actor);
			f(q.punish_txt), f(q.punish_time), f(q.punish_strokes), f(q.punish_gender), f(q.punish_reason), f(q.punish_type), f(q.punish_name), f(q.punish_mood),
				form(q.punish_actor);
			f(q.praise_txt), f(q.praise_time), f(q.praise_gender), f(q.praise_reason), f(q.praise_type), f(q.praise_name), f(q.praise_mood), form(q.praise_actor);
			f(q.chat_txt), f(q.chat_time), f(q.chat_gender), f(q.chat_reason), f(q.chat_type), f(q.chat_name), f(q.chat_mood), f(q.chat_status), form(q.chat_actor);
			f(q.ledgerGiven);
		}

		template <class F>
		void MemoryFields(Memory& m, F&& f)
		{
			f(m.origin_txt), f(m.description_txt), f(m.journal1_txt), f(m.journal2_txt);
			f(m.capture_time), f(m.capture_mood), f(m.capture_ntimes), f(m.capture_rtimes), f(m.capture_ftimes);
			f(m.capture_location), f(m.capture_occupation), f(m.capture_origin), f(m.capture_type), f(m.capture_txt);
		}

		template <class F>
		void EntryFields(Entry& e, F&& f)
		{
			f(e.time), f(e.cat), f(e.mood), f(e.level), f(e.ntimes), f(e.respectful), f(e.flag), f(e.loc), f(e.type), f(e.reason), f(e.txt);
		}

		RE::Actor* ActorArg(Shim::Call& a_call, std::size_t a_index)  // a DOM_Actor (alias script) or an Actor argument
		{
			if (auto* alias = a_call.Arg<RE::BGSRefAlias*>(a_index)) {
				return alias->GetActorReference();
			}
			return a_call.Arg<RE::Actor*>(a_index);
		}
	}

	// =============================================================================================== notifications

	void OnCaptured(RE::Actor* a_actor, Capture::How a_how)
	{
		if (!a_actor) {
			return;
		}
		// NotifyCapture 1404
		auto who = Find(a_actor, true);
		if (!Allowed(who)) {
			return;
		}
		auto&       q = g_ledger;
		const float now = Now();
		const int   sex = ActorSex(a_actor);
		if (q.start_time == 0.0f) {  // first captured
			q.start_txt.clear();
			q.start_time = now;
			q.start_name = Name(a_actor);
			q.start_loc = LocationName(a_actor);
			q.start_gender = sex;
			q.start_actor = a_actor->GetFormID();
			q.start_mood = -1;
		} else {
			q.last_txt.clear();
			q.last_time = now;
			q.last_name = Name(a_actor);
			q.last_loc = LocationName(a_actor);
			q.last_gender = sex;
			q.last_actor = a_actor->GetFormID();
			q.last_mood = -1;
		}
		ResetLedgerSummaries(false, true);
		q.total_capture += 1;
		(sex == 1 ? q.total_female : q.total_male) += 1;

		auto& m = *who.mem;
		if (m.capture_ntimes + m.capture_rtimes >= 1) {
			// NotifyNewCapture 1583 (an old captive enslaved again)
			if (!Toggle("SlaverDiaryToggle")) {
				return;
			}
			if (auto* book = BookOf(a_actor)) {
				SetAsMyDiary(book, a_actor, a_actor);
			}
			m.capture_ntimes += 1;
			Remember(who, 38, "capture", "capture", true);
			return;
		}
		m.capture_time = now;
		m.capture_occupation = Occupation(a_actor);
		m.capture_location = LocationName(a_actor);
		m.capture_origin = PlaceOfOrigin(a_actor);
		m.capture_type = "overwhelmed";
		m.capture_txt.clear();
		m.capture_ntimes = 1;

		// NotifyCaptureCircumstances1 1460 (last_anim) and 2 1478 (unaware, from behind, sitting, sleeping): the
		// capture's own kind says it here
		const auto circumstances2 = [&](bool a_unaware, bool a_behind, int a_sit, int a_sleep) {
			if (!m.capture_type.empty() && m.capture_type != "overwhelmed") {
				return;
			}
			if (a_sleep > 0) {
				m.capture_type = "surprised in my sleep";
			} else if (a_sit > 0) {
				m.capture_type = "surprised as I was sitting and unable to fight back";
			} else if (a_behind) {
				m.capture_type = "cowardly attacked from behind";
			} else if (a_unaware) {
				m.capture_type = "caught off guard";
			} else {
				m.capture_type = "taken against my will";
			}
		};
		const int sitting = static_cast<int>(a_actor->AsActorState()->GetSitSleepState()) != 0 ? 1 : 0;
		switch (a_how) {
		case Capture::How::Wounded:
			m.capture_type = "captured after a tough and unfair combat";  // last_anim "BleedOutStart"
			break;
		case Capture::How::Unconscious:
			m.capture_type = "taken by surprise";  // last_anim ""
			break;
		case Capture::How::Asleep:
			circumstances2(true, false, 0, 1);
			break;
		case Capture::How::FromBehind:
			circumstances2(true, true, sitting, 0);
			break;
		case Capture::How::Trusting:
			circumstances2(true, false, sitting, 0);  // DOM_Keys 10550: an abduction of a trusting NPC
			break;
		default:
			circumstances2(false, false, sitting, 0);
			break;
		}
		SetCaptureText(who);
		logger::info("diary: {} {:08X} captured ({}) - diary started: \"{}\"", Name(a_actor), a_actor->GetFormID(), m.capture_type, m.capture_txt);
	}

	void NotifyIsCaptured(RE::Actor* a_actor)  // 1505
	{
		auto who = Find(a_actor, true);
		if (!a_actor || (!Toggle("SlaveDiaryToggle") && IsSlave(who)) || !IsSlave(who)) {
			return;
		}
		auto& m = *who.mem;
		if (m.capture_ntimes + m.capture_rtimes > 1) {
			return;
		}
		if (auto* book = BookOf(a_actor)) {  // the captive's own diary, in its inventory
			SetAsMyDiary(book, a_actor, a_actor);
		}
		const int mood = MoodIndex(who);
		m.capture_mood = mood;
		m.origin_txt.clear();
		m.capture_txt.clear();
		m.capture_occupation = Occupation(a_actor);
		m.capture_origin = PlaceOfOrigin(a_actor);
		m.capture_location = LocationName(a_actor);
		SetCaptureText(who);
		auto& q = g_ledger;
		if (q.start_mood == -1) {  // first captured
			q.start_mood = mood;
			q.start_txt.clear();
		} else {
			q.last_mood = mood;
			q.last_txt.clear();
		}
		ResetLedgerSummaries(false, true);
		logger::info("diary: {} {:08X} told she is a slave: \"{}\"", Name(a_actor), a_actor->GetFormID(), m.capture_txt);
	}

	void NotifyRelease(RE::Actor* a_actor)  // 1634 (only a freed slave reaches it here)
	{
		auto who = Find(a_actor, true);
		if (!a_actor || !IsSlave(who)) {
			return;
		}
		who.mem->capture_ftimes += 1;
		if (!Toggle("PlayerDiaryToggle")) {
			return;
		}
		auto& q = g_ledger;
		q.release_total += 1;
		q.release_txt.clear();
		q.release_time = Now();
		q.release_name = Name(a_actor);
		q.release_gender = ActorSex(a_actor);
		q.release_actor = a_actor->GetFormID();
		q.release_mood = MoodIndex(who);
		ResetLedgerSummaries(true, true);
	}

	void NotifyReleaseRansom(RE::Actor* a_actor)  // 1661
	{
		auto who = Find(a_actor, true);
		if (!a_actor) {
			return;
		}
		who.mem->capture_ftimes += 1;
		if (!Toggle("PlayerDiaryToggle")) {
			return;
		}
		auto& q = g_ledger;
		q.ransom_total += 1;
		q.ransom_txt.clear();
		q.ransom_time = Now();
		q.ransom_name = Name(a_actor);
		q.ransom_gender = ActorSex(a_actor);
		q.ransom_actor = a_actor->GetFormID();
		q.ransom_mood = MoodIndex(who);
		ResetLedgerSummaries(true, false);
	}

	void OnReleased(RE::Actor* a_actor, bool a_dead)
	{
		if (!a_actor) {
			return;
		}
		CloseDiaryBook(BookOf(a_actor));  // A BeforeClear 1241 -> CloseDiary
		if (a_dead) {
			g_memories.erase(a_actor->GetFormID());
		}
		// the ledger counts the slaves again when it is read (NotifyReleaseSold 1684: summaries reset)
		ResetLedgerSummaries(true, true);
	}

	void NotifyChangeBehaviour(RE::Actor* a_actor, Registry::Behaviour a_old, Registry::Behaviour a_new)  // 995
	{
		using B = Registry::Behaviour;
		auto who = Find(a_actor, true);
		if (!a_actor || a_old == a_new || !Allowed(who)) {
			return;
		}
		g_ledger.behaviour_txt.clear();
		const auto* person = Registry::Find(a_actor);
		const std::string pose = person ? person->pose : "";
		switch (a_new) {
		case B::Pose:
			Remember(who, 16, "pose", pose, DevotedFlag(who));  // NotifyBehaviourPose 1042
			break;
		case B::Work:
			// NotifyBehaviourWork 1110: DOMWorkMode rank 1 = the mines
			Remember(who, 46, "work", Registry::Rank(a_actor, "DOMWorkMode") == 1 ? "mine" : "work", DevotedFlag(who));
			break;
		case B::Tied:
		case B::Chained:
		case B::Restrained:
		case B::Caged:
			Remember(who, 18, Registry::Name(a_new), pose, DevotedFlag(who));  // NotifyBehaviourTied 1059 (is_restrained)
			break;
		default:
			break;  // masturbate, jail and sweeping are not behaviours of this port yet
		}
	}

	void NotifyChangeMood(RE::Actor* a_actor)  // 895
	{
		auto who = Find(a_actor, true);
		if (!a_actor || !who.mind || !Allowed(who)) {
			return;
		}
		g_ledger.mood_txt.clear();
		const auto mood = who.mind->mood();
		if (who.mind->IsAshamed()) {
			Remember(who, 28, "ashamed", "", DevotedFlag(who), 6);  // NotifyMoodAshamed 914
		} else if (mood == Mind::Mood::broken) {
			if (!who.mem->HasMemory(30)) {
				Remember(who, 30, "broken", "for the first time", DevotedFlag(who), 9);  // NotifyMoodBroken 953
			}
		} else if (mood == Mind::Mood::inlove) {
			if (!who.mem->HasMemory(31)) {
				Remember(who, 31, "inlove", "for the first time", DevotedFlag(who), 14);  // NotifyMoodInLove 974
			}
		} else if (mood == Mind::Mood::shock) {
			// DoM bug, fixed: NotifyMoodShock (932) and its diary text existed but nothing called it; the first shock
			// is written now, like the first broken mood and the first love
			if (!who.mem->HasMemory(29)) {
				Remember(who, 29, "shock", "for the first time", DevotedFlag(who), 8);
			}
		}
	}

	void NotifyTrainingStatusUpdate(RE::Actor* a_actor, int a_level)  // 874
	{
		auto who = Find(a_actor, true);
		if (!a_actor || !Allowed(who)) {
			return;
		}
		g_ledger.training_txt.clear();
		Remember(who, 40, TrainingStatusName(a_level), "", DevotedFlag(who), -100, a_level);
	}

	void NotifyStrip(RE::Actor* a_actor, std::string_view a_type, bool a_success)  // 1154
	{
		auto who = Find(a_actor, true);
		if (!a_actor || !Allowed(who)) {
			return;
		}
		// is_in_city / is_in_dungeon: the location's keywords (DOM_Core.isInCity / isInDungeon)
		std::string place = "wilderness";
		if (auto* location = a_actor->GetCurrentLocation()) {
			const auto has = [&](const char* a_keyword) { return location->HasKeywordString(a_keyword); };
			if (has("LocTypeCity") || has("LocTypeTown") || has("LocTypeSettlement") || has("LocTypeHabitation")) {
				place = "city";
			} else if (has("LocTypeDungeon") || has("LocTypeCave") || has("LocTypeMine") || has("LocTypeDwarvenAutomatons")) {
				place = "dungeon";
			}
		}
		Remember(who, 49, std::string(a_type), place, a_success);
	}

	namespace
	{
		void NotifyDevice(RE::Actor* a_actor, int a_cat, const char* a_type, const char* a_reason)  // NotifyEquip* 1205-1324
		{
			auto who = Find(a_actor, true);
			if (!a_actor || !Allowed(who)) {
				return;
			}
			Remember(who, a_cat, a_type, a_reason, DevotedFlag(who));
		}
	}

	void NotifyEquipGag(RE::Actor* a_actor) { NotifyDevice(a_actor, 51, "wear", "a gag"); }
	void NotifyEquipBlindfold(RE::Actor* a_actor) { NotifyDevice(a_actor, 52, "wear", "a blindfold"); }
	void NotifyEquipCollar(RE::Actor* a_actor) { NotifyDevice(a_actor, 50, "wear", "a collar"); }
	// DoM bug, fixed: NotifyEquipPlugVaginal (1302) stored the reason "anal"
	void NotifyEquipPlug(RE::Actor* a_actor, bool a_anal) { NotifyDevice(a_actor, a_anal ? 54 : 55, "plug", a_anal ? "anal" : "vaginal"); }

	void NotifyBrand(RE::Actor* a_actor, std::string_view a_area)  // 1180
	{
		auto who = Find(a_actor, true);
		if (!a_actor || !Allowed(who)) {
			return;
		}
		std::string place = "wilderness";
		if (auto* location = a_actor->GetCurrentLocation()) {
			if (location->HasKeywordString("LocTypeCity") || location->HasKeywordString("LocTypeTown")) {
				place = "city";
			} else if (location->HasKeywordString("LocTypeDungeon")) {
				place = "dungeon";
			}
		}
		Remember(who, 53, std::string(a_area), place, DevotedFlag(who));
	}

	void NotifyChangeCombat(RE::Actor* a_actor, bool a_fight)  // 1326
	{
		auto who = Find(a_actor, true);
		if (!a_actor || !Allowed(who)) {
			return;
		}
		g_ledger.combat_txt.clear();
		const auto* person = Registry::Find(a_actor);
		Remember(who, 17, person ? Registry::Name(person->behaviour) : "", a_fight ? "fight" : "not fight", DevotedFlag(who));
	}

	namespace
	{
		void LedgerPunish(RE::Actor* a_actor, const Who& a_who, std::string_view a_type, std::string_view a_reason, int a_strokes)
		{
			auto& q = g_ledger;
			q.punish_txt.clear();
			q.punish_time = Now();
			q.punish_strokes = a_strokes;
			q.punish_reason = a_reason;
			q.punish_type = a_type;
			q.punish_name = Name(a_actor);
			q.punish_gender = ActorSex(a_actor);
			q.punish_actor = a_actor->GetFormID();
			q.punish_mood = MoodIndex(a_who);
		}

		void LedgerChat(RE::Actor* a_actor, const Who& a_who, std::string_view a_type, std::string_view a_reason, bool a_success)
		{
			auto& q = g_ledger;
			q.chat_txt.clear();
			q.chat_time = Now();
			q.chat_reason = a_reason;
			q.chat_type = a_type;
			q.chat_name = Name(a_actor);
			q.chat_gender = ActorSex(a_actor);
			q.chat_actor = a_actor->GetFormID();
			q.chat_status = a_success;
			q.chat_mood = MoodIndex(a_who);
		}

		void LedgerPraise(RE::Actor* a_actor, const Who& a_who, std::string_view a_type, std::string_view a_reason)
		{
			auto& q = g_ledger;
			q.praise_txt.clear();
			q.praise_time = Now();
			q.praise_reason = a_reason;
			q.praise_type = a_type;
			q.praise_name = Name(a_actor);
			q.praise_gender = ActorSex(a_actor);
			q.praise_actor = a_actor->GetFormID();
			q.praise_mood = MoodIndex(a_who);
		}
	}

	void NotifyEndPunishment(RE::Actor* a_actor, std::string_view a_type, std::string_view a_reason, int a_strokes)  // 1852
	{
		auto who = Find(a_actor, true);
		if (!a_actor || !Allowed(who)) {
			return;
		}
		LedgerPunish(a_actor, who, a_type, a_reason, a_strokes);
		Remember(who, 1, std::string(a_type), std::string(a_reason), DevotedFlag(who));
	}

	void NotifyEndScold(RE::Actor* a_actor, std::string_view a_reason, bool a_success)  // 1823
	{
		auto who = Find(a_actor, true);
		if (!a_actor || !Allowed(who)) {
			return;
		}
		LedgerPunish(a_actor, who, "scold", a_reason, 0);
		Remember(who, 9, "scold", std::string(a_reason), a_success);
	}

	void NotifyEndPraise(RE::Actor* a_actor, std::string_view a_type, std::string_view a_reason, bool a_gotAngry)  // 1884
	{
		auto who = Find(a_actor, true);
		if (!a_actor || !Allowed(who)) {
			return;
		}
		LedgerPraise(a_actor, who, a_type, a_reason);
		Remember(who, 2, std::string(a_type), std::string(a_reason), !a_gotAngry || !IsSlave(who));
	}

	void NotifyEndChat(RE::Actor* a_actor, std::string_view a_type, bool a_success)  // 1912
	{
		auto who = Find(a_actor, true);
		if (!a_actor || !Allowed(who)) {
			return;
		}
		// DoM bug, fixed: NotifyEndChat wrote the chat into the ledger's praise fields ("I tried to be nice to ...
		// was <praise of type 'personality'> for chat"); it goes to the ledger's chat paragraph now
		LedgerChat(a_actor, who, a_type, "talked to", a_success);
		Remember(who, 32, std::string(a_type), "chat", a_success);
	}

	void NotifyEndInsult(RE::Actor* a_actor, std::string_view a_reason, bool a_success)  // 1940
	{
		auto who = Find(a_actor, true);
		if (!a_actor || !Allowed(who)) {
			return;
		}
		LedgerChat(a_actor, who, a_reason, "insulted", a_success);
		Remember(who, 3, "insulted", std::string(a_reason), a_success);
	}

	void NotifyEndFlatter(RE::Actor* a_actor, std::string_view a_reason, bool a_success)  // 1994
	{
		auto who = Find(a_actor, true);
		if (!a_actor || !Allowed(who)) {
			return;
		}
		LedgerChat(a_actor, who, a_reason, "flattered", a_success);
		Remember(who, 4, "flattered", std::string(a_reason), a_success);
	}

	void NotifyEndComforted(RE::Actor* a_actor, std::string_view a_reason, bool a_success)  // 2023
	{
		auto who = Find(a_actor, true);
		if (!a_actor || !Allowed(who)) {
			return;
		}
		LedgerChat(a_actor, who, a_reason, "comforted", a_success);
		Remember(who, 5, "comforted", std::string(a_reason), a_success);
	}

	void NotifyStartThreat(RE::Actor* a_actor, std::string_view a_reason, bool a_success)  // 2142
	{
		auto who = Find(a_actor, true);
		if (!a_actor || !Allowed(who)) {
			return;
		}
		// DoM bug, fixed: the threat's success was not stored (the flag was IsDevoted), so the text said "I guess I
		// have to pay attention" or "Really? This bastard..." by devotion instead of by how the threat landed
		Remember(who, 8, "threat", std::string(a_reason), a_success);
	}

	void NotifyStartPromise(RE::Actor* a_actor, std::string_view a_reason)  // 2106
	{
		auto who = Find(a_actor, true);
		if (!a_actor || !Allowed(who)) {
			return;
		}
		Remember(who, 6, "promise", std::string(a_reason), DevotedFlag(who));
	}

	void NotifyKeptPromise(RE::Actor* a_actor, std::string_view a_reason)  // 2124
	{
		auto who = Find(a_actor, true);
		if (!a_actor || !Allowed(who)) {
			return;
		}
		Remember(who, 7, "promise kept", std::string(a_reason), DevotedFlag(who));
	}

	void NotifyKink(RE::Actor* a_actor, int a_stage, std::string_view a_kink)  // 2052 / 2070 / 2088
	{
		auto who = Find(a_actor, true);
		if (!a_actor || !Allowed(who)) {
			return;
		}
		static constexpr const char* kType[3] = { "discovered kink", "teasing kink", "acquired kink" };
		a_stage = std::clamp(a_stage, 0, 2);
		// DoM bug, fixed: NotifyTeasingKink / NotifyAcquiredKink stored category 41 (discovered), so their own texts
		// (SetTextSlaveTeasingKink / AcquiredKink, categories 42 / 43) never showed
		Remember(who, 41 + a_stage, kType[a_stage], std::string(a_kink), DevotedFlag(who));
	}

	void NotifyDrunk(RE::Actor* a_actor, std::string_view a_type, int a_level, bool a_passedOut)  // 2215
	{
		auto who = Find(a_actor, true);
		if (!a_actor || !Allowed(who)) {
			return;
		}
		Remember(who, 23, std::string(a_type), a_level == 5 ? "wasted" : a_level == 4 ? "smashed" : "drunk", a_passedOut);
	}

	void NotifyDrugged(RE::Actor* a_actor, std::string_view a_type, std::string_view a_reason, bool a_passedOut, bool a_addicted)  // 2296 / 2313
	{
		auto who = Find(a_actor, true);
		if (!a_actor || !Allowed(who)) {
			return;
		}
		// DoM bug, fixed: NotifyAddicted stored category 36 (drugged): the addiction text (37) never showed
		Remember(who, a_addicted ? 37 : 36, std::string(a_type), std::string(a_reason), a_passedOut);
	}

	void NotifyOrder(RE::Actor* a_actor, int a_cat, std::string_view a_type, std::string_view a_reason, bool a_on)  // 2245 / 2262 / 2279 / 2330
	{
		auto who = Find(a_actor, true);
		if (!a_actor || !Allowed(who)) {
			return;
		}
		Remember(who, a_cat, std::string(a_type), std::string(a_reason), a_on);
	}

	void NotifyEndSex(RE::Actor* a_actor, std::string_view a_type, std::string_view a_reason, bool a_oral, bool a_vaginal, bool a_anal, bool a_orgasm,
		bool a_nonConsensual)  // 1729
	{
		auto who = Find(a_actor, true);
		if (!a_actor || !Allowed(who)) {
			return;
		}
		auto& q = g_ledger;
		q.sex_txt.clear();
		q.sex_total += 1;
		q.sex_oral += a_oral ? 1 : 0;
		q.sex_vaginal += a_vaginal ? 1 : 0;
		q.sex_anal += a_anal ? 1 : 0;
		q.sex_name = Name(a_actor);
		q.sex_gender = ActorSex(a_actor);
		q.sex_actor = a_actor->GetFormID();
		q.sex_mood = MoodIndex(who);
		std::string reason(a_reason);
		if (reason == "no reason" && who.mind) {
			reason = who.mind->whipping_reason_name;
		}
		Remember(who, a_nonConsensual ? 11 : 12, std::string(a_type), reason, a_orgasm);
	}

	void NotifyOrgasm(RE::Actor* a_actor, std::string_view a_type, bool a_noOrgasmOrder, bool a_allowed, bool a_nonConsensual)  // 1775
	{
		auto who = Find(a_actor, true);
		if (!a_actor || !Allowed(who)) {
			return;
		}
		const std::string reason = !a_noOrgasmOrder ? "" : a_allowed ? "was allowed to orgasm" : "was not allowed to orgasm";
		Remember(who, 27, std::string(a_type), reason, a_nonConsensual || !IsSlave(who));
	}

	void NotifyLostVirginity(RE::Actor* a_actor, std::string_view a_type, bool a_orgasm, bool a_nonConsensual)  // 1801
	{
		auto who = Find(a_actor, true);
		if (!a_actor || !Allowed(who)) {
			return;
		}
		Remember(who, 60, std::string(a_type), a_orgasm ? "orgasm" : "", a_nonConsensual || !IsSlave(who));
	}

	void NotifyStartSalute(RE::Actor* a_actor, std::string_view a_type, bool a_group, bool a_success)  // 1969
	{
		auto who = Find(a_actor, true);
		if (!a_actor || !Allowed(who)) {
			return;
		}
		Remember(who, 0, std::string(a_type), a_group ? "group" : "", a_success);
	}

	void NotifyEndCheck(RE::Actor* a_actor, bool a_kiss, std::string_view a_type, std::string_view a_level, bool a_success)  // 2179 / 2197
	{
		auto who = Find(a_actor, true);
		if (!a_actor || !Allowed(who)) {
			return;
		}
		Remember(who, a_kiss ? 14 : 13, std::string(a_type), std::string(a_level), a_success);
	}

	void NotifyEndPricing(RE::Actor* a_actor, int a_price, bool a_shown)  // 2160
	{
		auto who = Find(a_actor, true);
		if (!a_actor || !Allowed(who)) {
			return;
		}
		Remember(who, 19, "pricing", std::to_string(a_price), a_shown);
	}

	void NotifyBathing(RE::Actor* a_actor, std::string_view a_type, float a_dirt, bool a_success)  // 1134
	{
		auto who = Find(a_actor, true);
		if (!a_actor || !Allowed(who) || !who.mind || !who.mind->should_be_naked()) {
			return;  // only a naked slave remembers its bath (1142)
		}
		Remember(who, 10, std::string(a_type), std::to_string(static_cast<int>(a_dirt)), a_success);
	}

	// D 1352 NotifyFriendship: the new friends remember each other (20); the friend one of them dropped for it remembers
	// the loss (21). a_prevFriend: a_actor's dropped friend; a_prevFriendOfFriend: a_friend's.
	void NotifyFriendship(RE::Actor* a_actor, RE::Actor* a_friend, RE::Actor* a_prevFriend, RE::Actor* a_prevFriendOfFriend)
	{
		auto who = Find(a_actor, true);
		auto other = Find(a_friend, true);
		if (!a_actor || !a_friend || !Allowed(who)) {
			return;
		}
		std::string loc = LocationName(a_actor);
		if (loc.empty() || loc == "the wilderness") {
			loc = "Skyrim";
		}
		const float now = Now();
		// the friendship type (DOM_Core.GetFriendshipType): the friendships ActorExtras creates are type 0 (friends)
		const auto store = [&](Who& a_who, int a_cat, const std::string& a_type, const std::string& a_reason, bool a_female) {
			if (!a_who.mem || !a_who.actor) {
				return;
			}
			const int idx = StoreNewMemory(*a_who.mem, a_cat, now, loc, a_type, a_reason, MoodIndex(a_who), 0, IsRespectfulWritings(a_who), a_female);
			if (idx >= 0) {
				SetEntryText(a_who, idx);
				logger::info("diary: {} {:08X} remembers #{} (category {}): {}", Name(a_who.actor), a_who.actor->GetFormID(), idx, a_cat,
					a_who.mem->entries[static_cast<std::size_t>(idx)].txt);
			}
		};
		const bool friendFemale = ActorSex(a_friend) % 2 == 1;
		const bool actorFemale = ActorSex(a_actor) % 2 == 1;
		store(who, 20, Name(a_friend), a_prevFriend ? Name(a_prevFriend) : std::string{}, friendFemale);
		store(other, 20, Name(a_actor), a_prevFriendOfFriend ? Name(a_prevFriendOfFriend) : std::string{}, actorFemale);
		if (a_prevFriend) {
			auto lost = Find(a_prevFriend, true);
			store(lost, 21, Name(a_actor), Name(a_friend), actorFemale);
		} else if (a_prevFriendOfFriend) {
			auto lost = Find(a_prevFriendOfFriend, true);
			store(lost, 21, Name(a_friend), Name(a_actor), friendFemale);
		}
	}

	// =============================================================================================== reading

	void OpenBook(RE::Actor* a_actor)
	{
		g_pending.book = true;
		g_pending.ledger = a_actor == nullptr;
		g_pending.actor = a_actor ? a_actor->GetFormID() : 0;
		g_pending.waited = 0;
	}

	void OpenPages(RE::Actor* a_actor)  // OpenDiary 421
	{
		if (g_pending.pageOpen) {
			return;
		}
		ClearLedgerCache();
		g_pending.pages = true;
		g_pending.page = 0;
		g_pending.pageLedger = a_actor == nullptr;
		g_pending.pageActor = a_actor ? a_actor->GetFormID() : 0;
	}

	void ShowTraits(RE::Actor* a_actor) { SendMessage2(TraitsVerboseMessage(a_actor)); }
	void ShowFeelings(RE::Actor* a_actor) { SendMessage2(FeelingsVerboseMessage(a_actor)); }
	void ShowMood(RE::Actor* a_actor) { SendMessage2(MoodMessage(a_actor)); }
	void ShowStatus(RE::Actor* a_actor) { SendMessage2(StatsMessage(a_actor)); }

	void Tick()
	{
		auto& p = g_pending;
		if (p.pages && !p.pageOpen) {
			ShowPage();
		}
		if (!p.book) {
			return;
		}
		auto* ui = RE::UI::GetSingleton();
		if (ui && ui->IsMenuOpen(RE::BookMenu::MENU_NAME)) {
			// the cover's own book menu closes first (DOM_DiaryBook.OnUpdateDiary tapped Escape for it)
			if (p.waited++ == 0) {
				if (auto* queue = RE::UIMessageQueue::GetSingleton()) {
					queue->AddMessage(RE::BookMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide, nullptr);
				}
			}
			if (p.waited < 30) {
				return;
			}
			logger::warn("diary: the book menu did not close in 3 s - the diary is not shown");
			p.book = false;
			return;
		}
		p.book = false;
		if (p.ledger) {
			OpenBookMenu(LedgerBookText(), g_books.readPlayer);
			logger::info("diary: the ledger is shown");
			return;
		}
		auto* actor = RE::TESForm::LookupByID<RE::Actor>(p.actor);
		if (!actor) {
			return;
		}
		const auto it = g_memories.find(actor->GetFormID());
		OpenBookMenu(SlaveBookText(actor), g_books.readSlave);
		logger::info("diary: the diary of {} {:08X} is shown ({} memories)", Name(actor), actor->GetFormID(), it == g_memories.end() ? 0 : it->second.entries.size());
	}

	// =============================================================================================== life cycle

	void OnGame()
	{
		g_pending = {};
		auto* player = RE::PlayerCharacter::GetSingleton();
		if (!player) {
			return;
		}
		// DOM_PlayerAlias.RetrieveDiaries 773: the ledger, once. The journal is the player-as-slave diary: not ported.
		auto& q = g_ledger;
		if (!q.ledgerGiven && g_books.ledger && Toggle("PlayerLedgerToggle")) {
			q.ledgerGiven = true;
			SetAsMyDiary(g_books.ledger, nullptr, player);
			logger::info("diary: the player's ledger is in the player's inventory");
		}
		// DOM_Core spells: the "Open diary" spell and power (HasDiarySpell / HasDiaryPower)
		for (const auto& [key, form] : { std::pair{ "HasDiarySpell", "DOMDiarySpell" }, std::pair{ "HasDiaryPower", "DOMDiaryPower" } }) {
			auto* spell = Forms::Get<RE::SpellItem>(form);
			if (!spell) {
				continue;
			}
			const bool want = Toggle(key);
			const bool has = player->HasSpell(spell);
			if (want && !has) {
				player->AddSpell(spell);
			} else if (!want && has) {
				player->RemoveSpell(spell);
			}
		}
	}

	void OnPostLoad()
	{
		std::size_t n = 0;
		for (auto* actor : Slaves()) {
			CheckDiary(actor);
			++n;
		}
		// NotifyLoadGame 819-871: the ledger never saw a capture but captives exist (a diary added to a running game)
		auto& q = g_ledger;
		if (q.start_time == 0.0f && n > 0) {
			const auto slaves = Slaves();
			if (q.total_capture == 0) {
				q.total_capture = static_cast<int>(slaves.size());
			}
			const bool doLast = q.last_actor == 0;
			for (std::size_t i = 0; i < slaves.size(); ++i) {
				auto*     a = slaves[i];
				auto      who = Find(a, true);
				const int sex = ActorSex(a);
				int       mood = MoodIndex(who);
				if (mood == 10) {
					mood = 3;  // neutral -> afraid
				}
				if (q.start_actor == 0) {
					q.start_txt.clear();
					q.start_time = Now();
					q.start_name = Name(a);
					q.start_loc = LocationName(a);
					q.start_gender = sex;
					q.start_actor = a->GetFormID();
					q.start_mood = mood;
				}
				if (doLast && i + 1 == slaves.size()) {
					q.last_txt.clear();
					q.last_time = Now();
					q.last_name = Name(a);
					q.last_loc = LocationName(a);
					q.last_gender = sex;
					q.last_actor = a->GetFormID();
					q.last_mood = mood;
				}
				(sex == 1 ? q.total_female : q.total_male) += 1;
			}
		}
		logger::info("diary: {} captive diaries checked, {} memories kept", n, g_memories.size());
	}

	void Save(SKSE::SerializationInterface* a_serde)
	{
		if (!a_serde->OpenRecord(kRecord, kVersion)) {
			logger::error("diary: the co-save record could not be opened - the diaries are not saved");
			return;
		}
		auto& s = a_serde;
		LedgerFields(
			g_ledger, [&](auto& v) { W(s, v); }, [&](RE::FormID& id) { W(s, id); });
		W(s, static_cast<std::uint32_t>(g_memories.size()));
		for (auto& [id, mem] : g_memories) {
			W(s, id);
			MemoryFields(mem, [&](auto& v) { W(s, v); });
			W(s, static_cast<std::uint32_t>(mem.entries.size()));
			for (auto& e : mem.entries) {
				EntryFields(e, [&](auto& v) { W(s, v); });
			}
		}
	}

	void Load(SKSE::SerializationInterface* a_serde, std::uint32_t a_version, std::uint32_t)
	{
		if (a_version != kVersion) {
			logger::warn("diary: DIAR record version {} is not readable by this build (expects {}) - diaries start empty", a_version, kVersion);
			return;
		}
		Reader r{ a_serde };
		Ledger q;
		LedgerFields(
			q, [&](auto& v) { r(v); }, [&](RE::FormID& id) { r.Form(id); });
		std::uint32_t count = 0;
		r(count);
		std::unordered_map<RE::FormID, Memory> memories;
		for (std::uint32_t i = 0; r.ok && i < count; ++i) {
			RE::FormID id = 0;
			r.Form(id);
			Memory mem;
			MemoryFields(mem, [&](auto& v) { r(v); });
			std::uint32_t n = 0;
			r(n);
			for (std::uint32_t k = 0; r.ok && k < n && k < static_cast<std::uint32_t>(kMaxEntries); ++k) {
				Entry e;
				EntryFields(e, [&](auto& v) { r(v); });
				if (e.cat >= 0 && e.cat < kMaxEntries) {
					mem.ncat[static_cast<std::size_t>(e.cat)] += 1;
				}
				mem.entries.push_back(std::move(e));
			}
			if (r.ok && id) {
				memories[id] = std::move(mem);
			}
		}
		if (!r.ok) {
			logger::error("diary: the DIAR record is damaged - {} diaries read", memories.size());
		}
		g_ledger = std::move(q);
		g_memories = std::move(memories);
		logger::info("diary: {} diaries loaded, ledger: {} captures", g_memories.size(), g_ledger.total_capture);
	}

	void Revert()
	{
		g_memories.clear();
		g_ledger = {};
		g_pending = {};
	}

	// =============================================================================================== shim handlers

	void Define()
	{
		using C = Shim::Call;
		const auto D = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Diary", a_fn, std::move(a_handler)); };

		// the notification API (other scripts called DOM01.DOM04.Notify*): the same code as the C++ callers
		D("NotifyCapture", [](C& c) { OnCaptured(ActorArg(c, 0), Capture::How::ByForce); });
		D("NotifyIsCaptured", [](C& c) { NotifyIsCaptured(ActorArg(c, 0)); });
		D("NotifyRelease", [](C& c) { NotifyRelease(ActorArg(c, 0)); });
		D("NotifyReleaseRansom", [](C& c) { NotifyReleaseRansom(ActorArg(c, 0)); });
		D("NotifyChangeMood", [](C& c) { NotifyChangeMood(ActorArg(c, 0)); });
		D("NotifyTrainingStatusUpdate", [](C& c) { NotifyTrainingStatusUpdate(ActorArg(c, 0), c.Arg<std::int32_t>(1)); });
		D("NotifyStrip", [](C& c) { NotifyStrip(ActorArg(c, 0), c.Arg<std::string>(1), c.Arg<bool>(2)); });
		D("NotifyEquipGag", [](C& c) { NotifyEquipGag(ActorArg(c, 0)); });
		D("NotifyEquipBlindfold", [](C& c) { NotifyEquipBlindfold(ActorArg(c, 0)); });
		D("NotifyEquipCollar", [](C& c) { NotifyEquipCollar(ActorArg(c, 0)); });
		D("NotifyEquipPlugAnal", [](C& c) { NotifyEquipPlug(ActorArg(c, 0), true); });
		D("NotifyEquipPlugVaginal", [](C& c) { NotifyEquipPlug(ActorArg(c, 0), false); });
		D("NotifyBrand", [](C& c) { NotifyBrand(ActorArg(c, 0), c.Arg<std::string>(1)); });
		D("NotifyEndPunishment", [](C& c) { NotifyEndPunishment(ActorArg(c, 0), c.Arg<std::string>(1), c.Arg<std::string>(2), c.Arg<std::int32_t>(3)); });
		D("NotifyEndScold", [](C& c) { NotifyEndScold(ActorArg(c, 0), c.Arg<std::string>(1), c.Arg<bool>(2)); });
		D("NotifyEndPraise", [](C& c) { NotifyEndPraise(ActorArg(c, 0), c.Arg<std::string>(1), c.Arg<std::string>(2), c.Arg<bool>(3)); });
		D("NotifyEndChat", [](C& c) { NotifyEndChat(ActorArg(c, 0), c.Arg<std::string>(1), c.Arg<bool>(2)); });
		D("NotifyEndInsult", [](C& c) { NotifyEndInsult(ActorArg(c, 0), c.Arg<std::string>(1), c.Arg<bool>(2)); });
		D("NotifyEndFlatter", [](C& c) { NotifyEndFlatter(ActorArg(c, 0), c.Arg<std::string>(1), c.Arg<bool>(2)); });
		D("NotifyEndComforted", [](C& c) { NotifyEndComforted(ActorArg(c, 0), c.Arg<std::string>(1), c.Arg<bool>(2)); });
		D("NotifyStartThreat", [](C& c) { NotifyStartThreat(ActorArg(c, 0), c.Arg<std::string>(1), c.Arg<bool>(2)); });
		D("NotifyStartPromise", [](C& c) { NotifyStartPromise(ActorArg(c, 0), c.Arg<std::string>(1)); });
		D("NotifyKeptPromise", [](C& c) { NotifyKeptPromise(ActorArg(c, 0), c.Arg<std::string>(1)); });
		D("NotifyDiscoverKink", [](C& c) { NotifyKink(ActorArg(c, 0), 0, c.Arg<std::string>(1)); });
		D("NotifyTeasingKink", [](C& c) { NotifyKink(ActorArg(c, 0), 1, c.Arg<std::string>(1)); });
		D("NotifyAcquiredKink", [](C& c) { NotifyKink(ActorArg(c, 0), 2, c.Arg<std::string>(1)); });
		D("NotifyDrunk", [](C& c) { NotifyDrunk(ActorArg(c, 0), c.Arg<std::string>(1), c.Arg<std::int32_t>(2), c.Arg<bool>(3)); });
		D("NotifyDrugged", [](C& c) { NotifyDrugged(ActorArg(c, 0), c.Arg<std::string>(1), c.Arg<std::string>(2), c.Arg<bool>(3), false); });
		D("NotifyAddicted", [](C& c) { NotifyDrugged(ActorArg(c, 0), c.Arg<std::string>(1), c.Arg<std::string>(2), c.Arg<bool>(3), true); });
		D("NotifySilent", [](C& c) { NotifyOrder(ActorArg(c, 0), 24, c.Arg<std::string>(1), c.Arg<std::string>(2), c.Arg<bool>(3)); });
		D("NotifyRespect", [](C& c) { NotifyOrder(ActorArg(c, 0), 25, c.Arg<std::string>(1), c.Arg<std::string>(2), c.Arg<bool>(3)); });
		D("NotifyWalkOnFour", [](C& c) { NotifyOrder(ActorArg(c, 0), 33, c.Arg<std::string>(1), c.Arg<std::string>(2), c.Arg<bool>(3)); });
		D("NotifyOrgasmControl", [](C& c) { NotifyOrder(ActorArg(c, 0), 26, c.Arg<std::string>(1), c.Arg<std::string>(2), c.Arg<bool>(3)); });
		D("NotifyEndSex", [](C& c) {
			NotifyEndSex(ActorArg(c, 0), c.Arg<std::string>(1), c.Arg<std::string>(2), c.Arg<bool>(3), c.Arg<bool>(4), c.Arg<bool>(5), c.Arg<bool>(6), c.Arg<bool>(7));
		});
		D("NotifyOrgasm", [](C& c) { NotifyOrgasm(ActorArg(c, 0), c.Arg<std::string>(1), c.Arg<bool>(2), c.Arg<bool>(3), c.Arg<bool>(4)); });
		D("NotifyLostVirginity", [](C& c) { NotifyLostVirginity(ActorArg(c, 0), c.Arg<std::string>(1), c.Arg<bool>(2), c.Arg<bool>(3)); });
		D("NotifyStartSalute", [](C& c) { NotifyStartSalute(ActorArg(c, 0), c.Arg<std::string>(1), c.Arg<bool>(2), c.Arg<bool>(3)); });
		D("NotifyEndCheck", [](C& c) { NotifyEndCheck(ActorArg(c, 0), false, c.Arg<std::string>(1), c.Arg<std::string>(2), c.Arg<bool>(3)); });
		D("NotifyEndKiss", [](C& c) { NotifyEndCheck(ActorArg(c, 0), true, c.Arg<std::string>(1), c.Arg<std::string>(2), c.Arg<bool>(3)); });
		D("NotifyEndPricing", [](C& c) { NotifyEndPricing(ActorArg(c, 0), c.Arg<std::int32_t>(1), c.Arg<bool>(2)); });
		// DOM_Actor.dirty_level is not ported: a bath is remembered as of a clean slave
		D("NotifyBathing", [](C& c) { NotifyBathing(ActorArg(c, 0), c.Arg<std::string>(1), 0.0f, c.Arg<bool>(2)); });
		D("NotifyChangeBehaviour", [](C& c) {
			auto*       actor = ActorArg(c, 0);
			const auto* person = Registry::Find(actor);
			NotifyChangeBehaviour(actor, Registry::Behaviour::None, person ? person->behaviour : Registry::Behaviour::None);
		});
		D("NotifyChangeCombat", [](C& c) {
			auto* actor = ActorArg(c, 0);
			auto* mind = Mind::Find(actor);
			NotifyChangeCombat(actor, mind && mind->should_fight_for_player());
		});
		D("NotifyLoadGame", [](C&) { OnPostLoad(); });
		D("CheckDiaryByIndex", [](C& c) { CheckDiary(ActorArg(c, 1)); });
		D("CloseDiary", [](C& c) { CloseDiaryBook(BookOf(ActorArg(c, 0))); });
		D("OpenDiary", [](C& c) { OpenPages(c.Arg<bool>(1) ? nullptr : ActorArg(c, 0)); });
		D("UpdatePlayerText", [](C&) { ClearLedgerCache(); });
		D("ThisIsInteresting", [](C& c) { c.Return(ThisIsInteresting()); });
		D("GetOccupationOfOriginName", [](C& c) { c.Return(Occupation(c.Arg<RE::Actor*>(0))); });
		D("GetElapsedTimeString", [](C& c) { c.Return(ElapsedTimeString(c.Arg<float>(0))); });
		D("GetDifferenceTimeString", [](C& c) { c.Return(DifferenceTimeString(c.Arg<float>(0), c.Arg<float>(1))); });
		D("GetTimeIndex", [](C& c) { c.Return(static_cast<std::int32_t>(TimeIndex(c.Arg<float>(0), c.Arg<float>(1)))); });
		D("TextSlaveMood", [](C& c) { c.Return(MoodMessage(ActorArg(c, 0))); });
		D("TextSlaveStats", [](C& c) { c.Return(StatsMessage(ActorArg(c, 0))); });
		D("TextSlaveFeelings", [](C& c) { c.Return(FeelingsVerboseMessage(ActorArg(c, 0))); });
		D("TextSlaveTraits", [](C& c) { c.Return(TraitsVerboseMessage(ActorArg(c, 0))); });
		// the rest of DOM_Diary is the composition the functions above do natively (internal calls of the script) or
		// the slaver / player-slave diaries this mod does not have: no Papyrus reaches them
		for (const char* name : { "OnInit", "Initialize", "CheckAliases", "CheckDiaryXByIndex", "ClearPlayerMemory", "ClearSlaveMemory", "GetDiary", "GetDiaryX",
				 "GetNextParagraphIndexPlayer", "GetNextParagraphIndexSlave", "GetNextParagraphTextPlayer", "GetNextParagraphTextSlave", "UpdateSlaveText",
				 "LogInfo", "LogTrace", "NotifyIsRecruited", "NotifyNewRecruit", "NotifyNewCapture", "NotifyReleaseSold", "NotifyReleasetoHSH",
				 "NotifyReleasetoPAH", "NotifyCaptureCircumstances1", "NotifyCaptureCircumstances2", "NotifyMoodAshamed", "NotifyMoodShock",
				 "NotifyMoodBroken", "NotifyMoodInLove", "NotifyBehaviourMasturbate", "NotifyBehaviourPose", "NotifyBehaviourTied", "NotifyBehaviourJail",
				 "NotifyBehaviourSweep", "NotifyBehaviourWork" }) {
			Shim::Quiet("DOM_Diary", name);
		}

		// DOM_Mind's memory_abuse_* property getters (M 2867-2990): a view over the memory store, as DoM's 128-entry
		// arrays (copies). A captive with neither a memory nor a mind answers None. The bool[] getters stay unhandled.
		const auto Column = [](auto a_get) -> Shim::Handler {
			return [a_get](C& c) {
				auto*       actor = c.SelfActor();
				const auto* mem = actor ? MemoryOf(actor->GetFormID(), false) : nullptr;
				if (!mem && !Mind::Find(actor)) {
					return;
				}
				using T = std::decay_t<decltype(a_get(std::declval<const Entry&>()))>;
				std::vector<T> out(static_cast<std::size_t>(kMaxEntries));
				for (std::size_t i = 0; mem && i < mem->entries.size() && i < out.size(); ++i) {
					out[i] = a_get(mem->entries[i]);
				}
				c.Return(std::move(out));
			};
		};
		Shim::On("DOM_Mind", "get:memory_abuse_time", Column([](const Entry& e) { return e.time; }));
		Shim::On("DOM_Mind", "get:memory_abuse_category", Column([](const Entry& e) { return static_cast<std::int32_t>(e.cat); }));
		Shim::On("DOM_Mind", "get:memory_abuse_mood", Column([](const Entry& e) { return static_cast<std::int32_t>(e.mood); }));
		Shim::On("DOM_Mind", "get:memory_abuse_level", Column([](const Entry& e) { return static_cast<std::int32_t>(e.level); }));
		Shim::On("DOM_Mind", "get:memory_abuse_ntimes", Column([](const Entry& e) { return static_cast<std::int32_t>(e.ntimes); }));
		Shim::On("DOM_Mind", "get:memory_abuse_location", Column([](const Entry& e) { return e.loc; }));
		Shim::On("DOM_Mind", "get:memory_abuse_type", Column([](const Entry& e) { return e.type; }));
		Shim::On("DOM_Mind", "get:memory_abuse_reason", Column([](const Entry& e) { return e.reason; }));
		Shim::On("DOM_Mind", "get:memory_abuse_txt", Column([](const Entry& e) { return e.txt; }));
		Shim::On("DOM_Mind", "get:memory_abuse_ncat", [](C& c) {
			auto*       actor = c.SelfActor();
			const auto* mem = actor ? MemoryOf(actor->GetFormID(), false) : nullptr;
			if (!mem && !Mind::Find(actor)) {
				return;
			}
			std::vector<std::int32_t> out(static_cast<std::size_t>(kMaxEntries));
			if (mem) {
				std::ranges::copy(mem->ncat, out.begin());
			}
			c.Return(std::move(out));
		});

		// DOM_DiaryBook: reading a diary (OnRead 15) shows the composed book; OpenRead (55) the message-box pages
		Shim::On("DOM_DiaryBook", "OnRead", [](C& c) {
			if (std::chrono::steady_clock::now() < g_ownBookUntil) {
				return;  // our own book menu
			}
			auto* book = c.Self<RE::TESObjectREFR*>();
			if (!book) {
				return;
			}
			if (book == g_books.ledger || book == g_books.journal) {
				OpenBook(nullptr);
				return;
			}
			if (auto* actor = OwnerOfBook(book)) {
				OpenBook(actor);
			} else {
				logger::info("diary: a diary without an owner was read - nothing to show");
			}
		});
		Shim::On("DOM_DiaryBook", "OpenRead", [](C& c) {
			auto* book = c.Self<RE::TESObjectREFR*>();
			OpenPages(book == g_books.ledger || book == g_books.journal ? nullptr : OwnerOfBook(book));
		});
		Shim::On("DOM_DiaryBook", "SetAsMyDiary", [](C& c) {
			SetAsMyDiary(c.Self<RE::TESObjectREFR*>(), ActorArg(c, 0), c.Arg<RE::TESObjectREFR*>(1));
		});
		for (const char* name : { "OnUpdateDiary", "UpdateText", "SendUpdateDiaryEvent", "RegisterForUpdateDiaryEvent", "UnRegisterForUpdateDiaryEvent",
				 "LogTrace", "HudNotification" }) {
			Shim::Quiet("DOM_DiaryBook", name);
		}
		// DOM_DiaryReadableBook: the phantom books are never shown now; one taken anyway goes back (OnContainerChanged 7)
		Shim::On("DOM_DiaryReadableBook", "OnContainerChanged", [](C& c) {
			auto* self = c.Self<RE::TESObjectREFR*>();
			auto* to = c.Arg<RE::TESObjectREFR*>(0);
			if (self && to && to->IsPlayerRef() && g_books.marker) {
				Vm::CallNative(self, "MoveTo", Vm::Callback{}, g_books.marker, 0.0f, 0.0f, 0.0f, true);
			}
		});
		for (const char* name : { "OnUpdateDiary", "SendUpdateDiaryEvent", "RegisterForUpdateDiaryEvent", "UnRegisterForUpdateDiaryEvent", "LogTrace" }) {
			Shim::Quiet("DOM_DiaryReadableBook", name);
		}

		// DOM_Core: opening a diary (3756-3794), the info lines (5676-6740) and the dialogue / wheel wrappers (4569-4655)
		const auto K = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Core", a_fn, std::move(a_handler)); };
		K("DOMOpenDiary", [](C& c) {
			auto* target = c.Arg<RE::Actor*>(0);
			if (!target) {
				OpenPages(nullptr);
			} else if (Registry::IsCaptive(target)) {
				OpenPages(target);
			} else {
				SendMessage2(Personality::ActorJournal(target, false));  // DOMOpenNPCDiary 3777
			}
		});
		K("DOMOpenNPCDiary", [](C& c) {
			if (auto* target = c.Arg<RE::Actor*>(0)) {
				SendMessage2(Personality::ActorJournal(target, false));
			}
		});
		K("DOMOpenPlayerDiary", [](C&) { OpenPages(nullptr); });
		for (const char* name : { "DOMMoodMessage", "NPCMoodMessage" }) {
			Shim::On("DOM_Core", name, [](C& c) { c.Return(MoodMessage(c.Arg<RE::Actor*>(0))); });
		}
		for (const char* name : { "DOMStatsMessage", "NPCStatsMessage" }) {
			Shim::On("DOM_Core", name, [](C& c) { c.Return(StatsMessage(c.Arg<RE::Actor*>(0))); });
		}
		// Deviation: the short (non-verbose) personality and feelings messages were not ported; their callers get the
		// verbose ones (DialoguesUseVerboseMessage / WheelsUseVerboseMessage no longer choose)
		for (const char* name : { "DOMFeelingsVerboseMessage", "NPCFeelingsVerboseMessage", "DOMFeelingsMessage", "NPCFeelingsMessage" }) {
			Shim::On("DOM_Core", name, [](C& c) { c.Return(FeelingsVerboseMessage(c.Arg<RE::Actor*>(0))); });
		}
		for (const char* name : { "DOMTraitsVerboseMessage", "NPCTraitsVerboseMessage", "DOMTraitsMessage", "NPCTraitsMessage" }) {
			Shim::On("DOM_Core", name, [](C& c) { c.Return(TraitsVerboseMessage(c.Arg<RE::Actor*>(0))); });
		}
		for (const char* name : { "DOMDialogueFeelings", "NPCDialogueFeelings", "DOMWheelFeelings", "NPCWheelFeelings" }) {
			Shim::On("DOM_Core", name, [](C& c) { ShowFeelings(c.Arg<RE::Actor*>(0)); });
		}
		for (const char* name : { "DOMDialogueTraits", "NPCDialogueTraits", "DOMWheelTraits", "NPCWheelTraits" }) {
			Shim::On("DOM_Core", name, [](C& c) { ShowTraits(c.Arg<RE::Actor*>(0)); });
		}

		// DOM_Keys: the status menu's mood and status lines (DOMDOMood 6410, DOMDoStatus 6401), "open diary" (6614)
		Shim::On("DOM_Keys", "DOMDOMood", [](C& c) { ShowMood(c.Arg<RE::Actor*>(0)); });
		Shim::On("DOM_Keys", "DOMDoStatus", [](C& c) { ShowStatus(c.Arg<RE::Actor*>(0)); });
		Shim::On("DOM_Keys", "DOMDoOpenDiary", [](C& c) {
			auto* target = c.Arg<RE::Actor*>(0);
			OpenPages(target && Registry::IsCaptive(target) ? target : nullptr);
		});

		// DOM_Util: the message boxes the info dialogue fragments print with (SendMessage 506, SendMessage2 510)
		Shim::On("DOM_Util", "SendMessage", [](C& c) {
			const auto text = c.Arg<std::string>(0);
			if (!text.empty()) {
				Vm::CallStatic("Debug", "MessageBox", Vm::Callback{}, text);
			}
		});
		Shim::On("DOM_Util", "SendMessage2", [](C& c) { SendMessage2(c.Arg<std::string>(0)); });
		Shim::On("DOM_Util", "FindSplitPoint", [](C& c) { c.Return(static_cast<std::int32_t>(FindSplitPoint(c.Arg<std::string>(0)))); });

		// DOM_PlayerAlias: the ledger (RetrieveDiaries 773, MoveLedger 811) - done in OnGame; the journal is the
		// player-as-slave diary (not part of this mod)
		Shim::On("DOM_PlayerAlias", "RetrieveDiaries", [](C&) { OnGame(); });
		Shim::On("DOM_PlayerAlias", "MoveLedger", [](C&) {
			if (g_books.ledger && Toggle("PlayerLedgerToggle")) {
				SetAsMyDiary(g_books.ledger, nullptr, RE::PlayerCharacter::GetSingleton());
			} else {
				CloseDiaryBook(g_books.ledger);
			}
		});
		Shim::Quiet("DOM_PlayerAlias", "MoveJournal");
	}

	void Install()
	{
		LoadTables();
		const auto ref = [](const char* a_prop) { return Forms::PropAs<RE::TESObjectREFR>(kDiary, a_prop); };
		g_books = {};
		for (auto* form : Forms::PropList(kDiary, "diaryArray")) {
			g_books.slave.push_back(form ? form->As<RE::TESObjectREFR>() : nullptr);
		}
		g_books.ledger = ref("DiaryLedgerPlayer");
		g_books.journal = ref("DiaryJournalPlayer");
		g_books.readPlayer = ref("DiaryReadPlayer");
		g_books.readSlave = ref("DiaryReadSlave");
		g_books.readSlaver = ref("DiaryReadSlaver");
		g_books.marker = ref("DOMJeremyMarker");
		g_books.messageText = ref("DiaryMessageText");
		g_books.pageMessage = Forms::PropAs<RE::BGSMessage>(kDiary, "DOMDiaryPageMessage");
		g_books.slotAliases = Forms::PropAliasIDs("DOM_SlaveManager", "actorAliases");
		const auto& t = g_tables;
		logger::info("diary: {} slave diaries for {} slots, ledger {}, page message {}; tables: {} moods, {} training levels, {} behaviours, {} punishment / {} praise types",
			std::ranges::count_if(g_books.slave, [](auto* r) { return r != nullptr; }), g_books.slotAliases.size(), g_books.ledger ? "bound" : "MISSING",
			g_books.pageMessage ? "bound" : "MISSING", t.moodStatus.size(), t.trainingStatus.size(), t.behaviourStatus.size(), t.punishTypes.size(), t.praiseTypes.size());
	}
}
