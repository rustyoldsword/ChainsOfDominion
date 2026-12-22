#include "Mind.h"

#include "ActorAlias.h"
#include "MindState.h"

#include "Animations.h"
#include "Animator.h"
#include "Bathing.h"
#include "Captivity.h"
#include "Clothes.h"
#include "CoreFamily.h"
#include "Devices.h"
#include "Forms.h"
#include "PersonalityData.h"
#include "Rest.h"
#include "Settings.h"
#include "Sex.h"
#include "Vm.h"
#include "legacy/Tears.h"

#include <nlohmann/json.hpp>
#include <random>

// The mind module: storage of one Mind per captive, its co-save record, the clock that drives DOM_Mind.OnUpdate /
// OnUpdateGameTime, the public API (Mind.h) and the native helpers every part uses (factions, settings, the DOM_Core /
// DOM_Generator / DOM_PlayerAlias / DOM_Actor facades). The ported DoM functions of the core part are in
// MindCore.cpp; the moods, chances and training parts in MindMoods.cpp / MindChances.cpp / MindTraining.cpp.
// Contract: docs-mind-contract.md. Main thread only.
namespace CoD::Mind
{
	namespace
	{
		std::unordered_map<RE::FormID, std::unique_ptr<Mind>> g_minds;

		// game-time clock of DOM_Actor.OnUpdateGameTime (A 1745) and the real-time one of OnUpdate (A 1711), per
		// captive; not saved (a load starts both again)
		struct Clock
		{
			float                                 nextGameTime{ 0.0f };  // days
			std::chrono::steady_clock::time_point nextUpdate{};
		};
		std::unordered_map<RE::FormID, Clock> g_clock;

		std::mt19937& Engine()
		{
			static std::mt19937 engine{ std::random_device{}() };
			return engine;
		}

		// --- tables read once at data load -------------------------------------------------------------------------
		struct Reason
		{
			std::string              key, female, male, check, modifier;
			std::vector<std::string> modifiers;  // KinkReasons.json: "modifier" is a list
			std::vector<float>       values;
			std::vector<std::string> stats;
		};
		struct Tables
		{
			// Descriptions.json stringList (DOM_Generator.ReadDescriptionsFile 3928-3950)
			std::vector<std::string> moodStatus, moodDescs, trainingStatus, slaverStatus, personalityDescs, difficultyDescs, proficiencyDescs;
			std::vector<Reason>      punish, praise, kinks;
			std::unordered_map<std::string, std::string> memberKey;  // DOM_Core property (lower case) -> Settings key
		} g_t;

		// DOM_Generator.Fill*FactionsList order (Personality.cpp BindForms keeps the same lists)
		std::array<RE::TESFaction*, 12> g_hexaco{};
		std::array<RE::TESFaction*, 28> g_training{};
		std::array<RE::TESFaction*, 35> g_counter{};
		std::array<RE::TESFaction*, 5>  g_virgin{};

		std::filesystem::path StorageFile(std::string_view a_name)
		{
			return std::filesystem::current_path() / L"Data" / L"SKSE" / L"Plugins" / L"StorageUtilData" / L"Diary Of Mine" / std::filesystem::path(a_name);
		}

		nlohmann::json ReadJson(const std::filesystem::path& a_path)
		{
			std::ifstream in(a_path);
			if (!in) {
				return {};
			}
			try {
				return nlohmann::json::parse(in, nullptr, true, true);
			} catch (const std::exception& e) {
				logger::warn("mind: {} could not be read ({})", a_path.filename().string(), e.what());
				return {};
			}
		}

		std::vector<std::string> Strings(const nlohmann::json& a_list)
		{
			std::vector<std::string> out;
			if (a_list.is_array()) {
				for (const auto& v : a_list) {
					out.push_back(v.is_string() ? v.get<std::string>() : std::string{});
				}
			} else if (a_list.is_string()) {
				out.push_back(a_list.get<std::string>());
			}
			return out;
		}

		// one text field of a reason entry, whatever type the file gives it: a string, or the first string of a list
		// (PraisingReasons.json writes "check": ["resignation"]); anything else is "" with a warning - a data file can
		// never throw out of the loader
		std::string Text(const nlohmann::json& a_entry, const char* a_field, std::string_view a_file, std::string_view a_key)
		{
			const auto it = a_entry.find(a_field);
			if (it == a_entry.end() || it->is_null()) {
				return {};
			}
			if (it->is_string()) {
				return it->get<std::string>();
			}
			if (it->is_array()) {
				const auto list = Strings(*it);
				return list.empty() ? std::string{} : list.front();
			}
			logger::warn("mind: {} {}.{} is neither a text nor a list - ignored", a_file, a_key, a_field);
			return {};
		}

		std::vector<Reason> ReadReasons(std::string_view a_file, std::string_view a_list)
		{
			std::vector<Reason> out;
			const auto doc = ReadJson(StorageFile(a_file));
			const auto it = doc.is_object() ? doc.find(std::string(a_list)) : doc.end();
			if (!doc.is_object() || it == doc.end() || !it->is_object()) {
				logger::warn("mind: {} has no {} - the reason table is empty", a_file, a_list);
				return out;
			}
			for (const auto& [key, entry] : it->items()) {  // JsonUtil.PathMembers: the members in key order
				if (!entry.is_object()) {
					logger::warn("mind: {} {}.{} is not an object - skipped", a_file, a_list, key);
					continue;
				}
				Reason r;
				r.key = key;
				r.female = Text(entry, "reason", a_file, key);
				r.male = Text(entry, "reason_male", a_file, key);
				if (r.male.empty()) {
					r.male = r.female;
				}
				// DoM bug, fixed: DoM read "check" with GetPathStringValue, which gives "" for the list form used by 26
				// praise reasons, so their training check never applied; here the list's first stat is the check
				r.check = Text(entry, "check", a_file, key);
				if (const auto m = entry.find("modifier"); m != entry.end()) {
					r.modifiers = Strings(*m);
					r.modifier = r.modifiers.empty() ? std::string{} : r.modifiers.front();
				}
				if (const auto v = entry.find("values"); v != entry.end() && v->is_array()) {
					for (const auto& x : *v) {
						r.values.push_back(x.is_number() ? x.get<float>() : 0.0f);
					}
				}
				if (const auto s = entry.find("stats"); s != entry.end()) {
					r.stats = Strings(*s);
				}
				out.push_back(std::move(r));
			}
			return out;
		}

		void LoadTables()
		{
			const auto desc = ReadJson(StorageFile("Descriptions.json"));
			const auto found = desc.is_object() ? desc.find("stringList") : desc.end();
			const auto lists = found != desc.end() && found->is_object() ? *found : nlohmann::json::object();
			const auto list = [&](const char* a_key) {
				const auto it = lists.find(a_key);
				return it != lists.end() ? Strings(*it) : std::vector<std::string>{};
			};
			g_t.moodStatus = list("moodstatus");
			g_t.moodDescs = list("mooddescs");
			g_t.trainingStatus = list("trainingstatus");
			g_t.slaverStatus = list("slaverstatus");
			g_t.personalityDescs = list("personalitydescs");
			g_t.difficultyDescs = list("difficultydescs");
			g_t.proficiencyDescs = list("proficiencydescs");
			g_t.punish = ReadReasons("PunishmentReasons.json", "punishmentsList");
			g_t.praise = ReadReasons("PraisingReasons.json", "praisesList");
			g_t.kinks = ReadReasons("KinkReasons.json", "kinksList");

			// DOM01.<property> -> the setting that carries it (settings-schema.json "member")
			const auto schema = ReadJson(DataFile("settings-schema.json"));
			const auto settings = schema.is_object() ? schema.find("settings") : schema.end();
			for (const auto& e : settings != schema.end() && settings->is_array() ? *settings : nlohmann::json::array()) {
				if (!e.is_object()) {
					continue;
				}
				const auto member = Text(e, "member", "settings-schema.json", "settings");
				const auto key = Text(e, "key", "settings-schema.json", "settings");
				if (!member.empty() && !key.empty()) {
					g_t.memberKey.emplace(Lower(member), key);
				}
			}

			const auto gen = [](const char* a_name) { return Forms::PropAs<RE::TESFaction>("DOM_Generator", a_name); };
			static constexpr std::array<const char*, 12> hexaco{ "DOMTraitHonesty", "DOMTraitEmotionality", "DOMTraitExtraversion", "DOMTraitAgreeableness",
				"DOMTraitConscientiousness", "DOMTraitOpenness", "DOMFacetWilfulness", "DOMFacetToughness", "DOMFacetSensuality", "DOMFacetSubmissivity",
				"DOMFacetBoldness", "DOMFacetSmartness" };
			static constexpr std::array<const char*, 28> training{ "DOMTrainSubmission", "DOMTrainFear", "DOMTrainHumiliation", "DOMTrainAnger",
				"DOMTrainResignation", "DOMTrainRespect", "DOMLoveDesire", "DOMLoyalWorship", "DOMLoveFascination", "DOMLoyalAbsolution", "DOMLoyalDevotion",
				"DOMLoveAdmiration", "DOMSkillEnforcer", "DOMSkillPersuader", "DOMSkillDepraver", "DOMSkillPredator", "DOMSkillSlaver", "DOMSkillDeceiver",
				"DOMTrainVaginal", "DOMTrainSex", "DOMTrainAnal", "DOMTrainOral", "DOMTrainPose", "DOMTrainHouse", "DOMTrainWorking", "DOMTrainCombat",
				"DOMTraumaInDays", "DOMEnslavedInDays" };
			static constexpr std::array<const char*, 35> counters{ "DOMNbPain", "DOMNbToldoff", "DOMNbPraise", "DOMNbComfort", "DOMNbInsult", "DOMNbFlatter",
				"DOMNbThreat", "DOMNbPromise", "DOMNbBondage", "DOMNbShame", "DOMNbDrug", "DOMNbRape", "DOMNbSex", "DOMNbSexForMoney", "DOMNbSexWithOthers",
				"DOMNbOrgasm", "DOMNbSexualExperiences", "DOMNbKinkTrigger", "DOMNbChatFeelings", "DOMNbChatPersonality", "DOMNbShock", "DOMNbBroken",
				"DOMNbBrainWashed", "DOMNbTrainee", "DOMNbTrainer", "DOMNbRecruitedSlavers", "DOMNbWhoredSlaves", "DOMNbRansomedSlaves", "DOMNbCapturedSlaves",
				"DOMNbBrokenSlaves", "DOMNbRapedSlaves", "DOMNbSoldSlaves", "DOMNbPlayerFling", "DOMNbPlayerChat", "DOMNbBoughtSlaves" };
			static constexpr std::array<const char*, 5> virgin{ "DOMVirginVaginal", "DOMVirginGangbang", "DOMVirginAnal", "DOMVirginOral", "DOMVirginSame" };
			for (std::size_t i = 0; i < hexaco.size(); ++i) {
				g_hexaco[i] = gen(hexaco[i]);
			}
			for (std::size_t i = 0; i < training.size(); ++i) {
				g_training[i] = gen(training[i]);
			}
			for (std::size_t i = 0; i < counters.size(); ++i) {
				g_counter[i] = gen(counters[i]);
			}
			for (std::size_t i = 0; i < virgin.size(); ++i) {
				g_virgin[i] = gen(virgin[i]);
			}
			const auto missing = [](const auto& a_list) { return std::ranges::count(a_list, nullptr); };
			logger::info("mind: tables - {} mood names, {} training status names, {} punishment / {} praise / {} kink reasons, {} settings by member; "
						 "faction lists missing {} HEXACO, {} training, {} counter, {} virgin",
				g_t.moodStatus.size(), g_t.trainingStatus.size(), g_t.punish.size(), g_t.praise.size(), g_t.kinks.size(), g_t.memberKey.size(), missing(g_hexaco),
				missing(g_training), missing(g_counter), missing(g_virgin));
		}

		const Reason* ReasonAt(const std::vector<Reason>& a_table, int a_index)  // the ...ByIndex lookups fall back on entry 0
		{
			if (a_table.empty()) {
				return nullptr;
			}
			if (a_index < 0 || static_cast<std::size_t>(a_index) >= a_table.size()) {
				return &a_table.front();
			}
			return &a_table[static_cast<std::size_t>(a_index)];
		}

		std::string ListAt(const std::vector<std::string>& a_list, int a_index, std::string_view a_none, bool a_wrapToZero)
		{
			if (a_wrapToZero && a_index >= static_cast<int>(a_list.size())) {
				a_index = 0;
			}
			if (a_index >= 0 && a_index < static_cast<int>(a_list.size())) {
				return a_list[static_cast<std::size_t>(a_index)];
			}
			return std::string(a_none);
		}

		template <class Pred>
		bool HasInInventory(RE::Actor* a_actor, Pred a_pred)
		{
			if (!a_actor) {
				return false;
			}
			const auto counts = a_actor->GetInventoryCounts([&](RE::TESBoundObject& a_item) { return a_pred(a_item); });
			for (const auto& [item, count] : counts) {
				if (count > 0) {
					return true;
				}
			}
			return false;
		}

		bool LocationHas(RE::Actor* a_actor, std::string_view a_keyword)
		{
			auto* loc = a_actor ? a_actor->GetCurrentLocation() : nullptr;
			auto* kw = Forms::Get<RE::BGSKeyword>(a_keyword);
			return loc && kw && loc->HasKeyword(kw);
		}

		template <class... Args>
		void Pap(RE::Actor* a_actor, const char* a_function, Args... a_args)
		{
			if (a_actor) {
				Vm::CallNative(a_actor, a_function, Vm::Callback{}, std::move(a_args)...);
			}
		}

		// akRef.PlayIdle(DOM01.<idle>) through the one send (R7, 19.12): this copy skipped the Acheron and amputee vetoes
		void PlayIdle(RE::Actor* a_actor, std::string_view a_property)
		{
			Animations::PlayIdle(a_actor, Forms::PropAs<RE::TESIdleForm>("DOM_Core", a_property), a_property);
		}
	}

	// =================================================================================================== free helpers
	const char* MoodName(Mood a_mood)
	{
		static constexpr std::array<const char*, 22> names{ "empty_minded", "just_captured", "angry", "afraid", "terrified", "scared", "ashamed", "sad",
			"shock", "broken", "neutral", "fine", "happy", "loyal", "inlove", "depressed", "insecure", "jealous", "defiant", "crushed", "proud", "charmed" };
		const auto i = static_cast<int>(a_mood);
		return i >= 0 && i < static_cast<int>(names.size()) ? names[static_cast<std::size_t>(i)] : "";
	}

	Mood MoodFromName(std::string_view a_name)
	{
		for (int i = 0; i <= static_cast<int>(Mood::charmed); ++i) {
			if (Personality::Data::Same(MoodName(static_cast<Mood>(i)), a_name)) {
				return static_cast<Mood>(i);
			}
		}
		return Mood::unknown;
	}

	float RandomFloat(float a_min, float a_max)
	{
		if (a_max <= a_min) {
			return a_min;
		}
		return std::uniform_real_distribution<float>(a_min, a_max)(Engine());
	}

	int RandomInt(int a_min, int a_max)
	{
		if (a_max <= a_min) {
			return a_min;
		}
		return std::uniform_int_distribution<int>(a_min, a_max)(Engine());
	}

	float GetCurrentGameTime()
	{
		auto* calendar = RE::Calendar::GetSingleton();
		return calendar ? calendar->GetCurrentGameTime() : 0.0f;
	}

	std::string AddIndefiniteArticle(std::string_view a_text)  // DOM_Util 931
	{
		if (a_text.empty()) {
			return {};
		}
		const char c = static_cast<char>(std::tolower(static_cast<unsigned char>(a_text.front())));
		return (c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u' ? "an " : "a ") + std::string(a_text);
	}

	Mind* Find(RE::Actor* a_actor)
	{
		if (!a_actor) {
			return nullptr;
		}
		const auto it = g_minds.find(a_actor->GetFormID());
		if (it == g_minds.end()) {
			return nullptr;
		}
		it->second->akRef = a_actor;
		return it->second.get();
	}

	// =================================================================================================== Mind helpers
	int Mind::Rank(std::string_view a_faction) const { return Registry::Rank(akRef, a_faction); }
	int Mind::Rank(RE::TESFaction* a_faction) const { return a_faction ? Registry::Rank(akRef, a_faction) : Registry::kNotMember; }
	bool Mind::InFaction(std::string_view a_faction) const { return Registry::In(akRef, a_faction); }
	bool Mind::InFaction(RE::TESFaction* a_faction) const { return a_faction && Registry::In(akRef, a_faction); }
	void Mind::SetRank(std::string_view a_faction, int a_rank) { Registry::SetRank(akRef, a_faction, a_rank); }
	void Mind::SetRank(RE::TESFaction* a_faction, int a_rank)
	{
		if (a_faction) {
			Registry::SetRank(akRef, a_faction, a_rank);
		}
	}
	void Mind::RemoveFaction(std::string_view a_faction)
	{
		if (Registry::In(akRef, a_faction)) {
			Registry::Remove(akRef, a_faction);
		}
	}
	void Mind::RemoveFaction(RE::TESFaction* a_faction)
	{
		if (a_faction && Registry::In(akRef, a_faction)) {
			Registry::Remove(akRef, a_faction);
		}
	}
	void Mind::AddToFaction(std::string_view a_faction)
	{
		if (!Registry::In(akRef, a_faction)) {
			Registry::SetRank(akRef, a_faction, 0);
		}
	}
	void Mind::SetBoolFaction(std::string_view a_faction, bool a_value)  // DOM_Util 481
	{
		if (a_value) {
			Registry::SetRank(akRef, a_faction, 1);
		} else if (Registry::In(akRef, a_faction)) {
			Registry::Remove(akRef, a_faction);
		}
	}

	RE::TESFaction* Mind::core_GetHEXACOFactionByIndex(int a_index) const
	{
		return a_index >= 0 && a_index < static_cast<int>(g_hexaco.size()) ? g_hexaco[static_cast<std::size_t>(a_index)] : nullptr;
	}
	RE::TESFaction* Mind::core_GetTrainingFactionByIndex(int a_index) const
	{
		return a_index >= 0 && a_index < static_cast<int>(g_training.size()) ? g_training[static_cast<std::size_t>(a_index)] : nullptr;
	}
	RE::TESFaction* Mind::core_GetCounterFactionByIndex(int a_index) const
	{
		return a_index >= 0 && a_index < static_cast<int>(g_counter.size()) ? g_counter[static_cast<std::size_t>(a_index)] : nullptr;
	}
	RE::TESFaction* Mind::core_GetVirginFactionByIndex(int a_index) const
	{
		return a_index >= 0 && a_index < static_cast<int>(g_virgin.size()) ? g_virgin[static_cast<std::size_t>(a_index)] : nullptr;
	}

	// Actor.GetRelationshipRank(PlayerRef): 4 lover .. -4 archnemesis, 0 without a relationship. A rank the mind wrote
	// itself is returned until the next load (the Papyrus write below is queued and lands a frame later).
	int Mind::GetRelationshipRankPlayer()
	{
		if (relationship_known_) {
			return relationship_;
		}
		auto* a = akRef ? akRef->GetActorBase() : nullptr;
		auto* player = RE::PlayerCharacter::GetSingleton();
		auto* b = player ? player->GetActorBase() : nullptr;
		if (!a || !b) {
			return 0;
		}
		auto* rel = RE::BGSRelationship::GetRelationship(a, b);
		return rel ? 4 - static_cast<int>(rel->level.get()) : 0;
	}

	// DoM bug, fixed (owner 18.12: nothing may take a captive to -3): the angry mood (M 1813) and the resentment of
	// punishments (DegradeRelationship, M 22253) take the rank down to -3/-4, and Enemy (-3) and Archnemesis (-4) make
	// the engine treat the captive as hostile whatever its factions say - no talking to it with E, and hitting it only
	// lowers the rank further (Bandits 18.12). A captive's rank to the player never goes below -2 (Foe), in the engine
	// and in the mind alike; no DoM dialogue condition tells -3 from -2 (the lowest test is "< -1").
	static int CaptiveRelationshipRank(RE::Actor* a_actor, int a_rank)
	{
		return Registry::IsCaptive(a_actor) ? std::max(a_rank, -2) : a_rank;
	}

	// Deviation: Actor.SetRelationshipRank writes the relationship of the two actor BASES. For a base shared with other
	// NPCs (Registry::kSharedBase) nothing is written (owner rule): the mind keeps the rank for its own reads, the
	// dialogue's GetRelationshipRank conditions keep the old one.
	void Mind::SetRelationshipRankPlayer(int a_rank)
	{
		a_rank = CaptiveRelationshipRank(akRef, std::clamp(a_rank, -4, 4));
		relationship_known_ = true;
		relationship_ = a_rank;
		const auto* person = Registry::Find(akRef);
		if (!akRef || (person && person->Is(Registry::kSharedBase))) {
			return;
		}
		RE::Actor* player = RE::PlayerCharacter::GetSingleton();
		Pap(akRef, "SetRelationshipRank", std::move(player), static_cast<std::int32_t>(a_rank));
	}

	RE::Actor* Mind::PlayerRef() const { return RE::PlayerCharacter::GetSingleton(); }

	float Mind::GetBaseActorValue(RE::ActorValue a_av) const
	{
		auto* av = akRef ? akRef->AsActorValueOwner() : nullptr;
		return av ? av->GetBaseActorValue(a_av) : 0.0f;
	}

	void Mind::SetActorValue(RE::ActorValue a_av, float a_value)
	{
		if (auto* av = akRef ? akRef->AsActorValueOwner() : nullptr) {
			av->SetActorValue(a_av, a_value);
		}
	}

	bool Mind::Is3DLoaded() const { return akRef && akRef->Is3DLoaded(); }
	int  Mind::GetLevel() const { return akRef ? static_cast<int>(akRef->GetLevel()) : 1; }

	// DOM01 settings by DOM_Core property name. Sliders DoM's MCM stores divided by 100 (DOM_MCM: value/100.0) are
	// divided here; everything else is the stored value. Properties with no setting keep DOM_Core's default.
	bool Mind::core_bool(std::string_view a_member)
	{
		const auto it = g_t.memberKey.find(Lower(a_member));
		if (it != g_t.memberKey.end()) {
			return Settings::Bool(it->second);
		}
		static std::unordered_set<std::string> warned;
		if (warned.insert(std::string(a_member)).second) {
			logger::warn("mind: DOM_Core.{} has no setting - false", a_member);
		}
		return false;
	}

	float Mind::core_num(std::string_view a_member)
	{
		const auto lower = Lower(a_member);
		if (lower == "abusereactionthreshold") {
			return 0.5f;  // DOM_Core 383, not in the MCM
		}
		const auto it = g_t.memberKey.find(lower);
		if (it == g_t.memberKey.end()) {
			static std::unordered_set<std::string> warned;
			if (warned.insert(lower).second) {
				logger::warn("mind: DOM_Core.{} has no setting - 0", a_member);
			}
			return 0.0f;
		}
		const auto value = static_cast<float>(Settings::Num(it->second));
		static const std::unordered_set<std::string> percent{ "train_speed_love", "train_speed_kink", "train_speed_arousal", "train_speed_orgasm",
			"train_speed_npc", "train_speed_player", "arousal_speed_kink", "orgasm_speed_kink", "anim_speed_sec", "friend_threshold" };
		return percent.contains(lower) ? value / 100.0f : value;
	}

	int Mind::core_GetActorType() const  // DOM_Core 1573
	{
		if (!akRef) {
			return 2;
		}
		const auto has = [&](const char* a_kw) {
			auto* kw = Forms::PropAs<RE::BGSKeyword>("DOM_Core", a_kw);
			return kw && akRef->HasKeyword(kw);
		};
		if (has("ActorTypeCreature")) {
			return 2;
		}
		if (has("ActorTypeAnimal")) {
			return 1;
		}
		if (has("ActorTypeNPC")) {
			return 0;
		}
		return 2;
	}

	// DOM_Core 1638. Deviation: DOMSexlab.GetGender (SexLab's gender override) is not asked; the base's sex is used.
	int Mind::core_GetActorGender(int a_actorType)
	{
		if (InFaction("DOMActorGender")) {
			return Rank("DOMActorGender");
		}
		const auto* base = akRef ? akRef->GetActorBase() : nullptr;
		int         sex = base && base->GetSex() == RE::SEX::kFemale ? 1 : 0;
		if (a_actorType != 0) {
			sex += 2;
		}
		SetRank("DOMActorGender", sex);
		return sex;
	}

	int Mind::core_GetActorGenderByString(std::string_view a_gender, int a_actorType) const  // DOM_Core 1654
	{
		const auto* base = akRef ? akRef->GetActorBase() : nullptr;
		const int   own = base && base->GetSex() == RE::SEX::kFemale ? 1 : 0;
		int         sex;
		if (Personality::Data::Same(a_gender, "male")) {
			sex = 0;
		} else if (Personality::Data::Same(a_gender, "female")) {
			sex = 1;
		} else if (Personality::Data::Same(a_gender, "treat as male")) {
			sex = 4;
		} else if (Personality::Data::Same(a_gender, "treat as female")) {
			sex = 5;
		} else if (Personality::Data::Same(a_gender, "other")) {
			sex = 6 + own;
		} else {
			sex = own;
		}
		if (a_actorType != 0 && sex < 6) {
			sex += 2;
		}
		return sex;
	}

	void Mind::core_TrainSkillDeceiver(RE::Actor* a_abuser, float a_amount) { core_TrainSkill(a_abuser, 17, a_amount); }  // DOM_Core 939

	// DOM_Core 824-962 TrainSkill<skill>(akAbuser, amount): the player through DOM_PlayerAlias (x skills_difficulty),
	// another captive through its mind, any other NPC one rank of its skill faction per whole point
	void Mind::core_TrainSkill(RE::Actor* a_abuser, int a_skill, float a_amount)
	{
		static constexpr std::array<const char*, 6> factions{ "DOMSkillEnforcer", "DOMSkillPersuader", "DOMSkillDepraver", "DOMSkillPredator",
			"DOMSkillSlaver", "DOMSkillDeceiver" };
		a_skill = std::clamp(a_skill, 12, 17);
		if (!a_abuser || a_abuser->IsPlayerRef()) {
			player_TrainSkill(a_skill, a_amount);
			return;
		}
		auto* self = akRef;
		if (auto* other = a_abuser != akRef ? Find(a_abuser) : this) {
			switch (a_skill) {
			case 12:
				other->TrainSkillEnforcer(a_amount);
				break;
			case 13:
				other->TrainSkillPersuader(a_amount);
				break;
			case 14:
				other->TrainSkillDepraver(a_amount);
				break;
			case 15:
				other->TrainSkillPredator(a_amount);
				break;
			case 16:
				other->TrainSkillSlaver(a_amount);
				break;
			default:
				other->TrainSkillDeceiver(a_amount);
				break;
			}
			Find(self);
			return;
		}
		if (a_amount < 1.0f) {
			return;
		}
		const char* faction = factions[static_cast<std::size_t>(a_skill - 12)];
		int         rank = Registry::Rank(a_abuser, faction);
		if (rank < 100) {
			rank = rank < 0 ? 0 : rank + 1;
			Registry::SetRank(a_abuser, faction, rank);
		}
	}

	namespace
	{
		float NpcSkillModifier(RE::Actor* a_abuser, int a_skill)  // DOM_Core 963-1028
		{
			static constexpr std::array<const char*, 6> factions{ "DOMSkillEnforcer", "DOMSkillPersuader", "DOMSkillDepraver", "DOMSkillPredator",
				"DOMSkillSlaver", "DOMSkillDeceiver" };
			a_skill = std::clamp(a_skill, 12, 17);
			if (!a_abuser || a_abuser->IsPlayerRef()) {
				return Mind::player_GetModifier(a_skill);
			}
			if (auto* other = Find(a_abuser)) {
				return 0.5f + other->TRAINING_Stats[static_cast<std::size_t>(a_skill)] / 100.0f;
			}
			// a non-member answers -2 as in Papyrus (0.48)
			return 0.5f + static_cast<float>(Registry::Rank(a_abuser, factions[static_cast<std::size_t>(a_skill - 12)])) / 100.0f;
		}
	}

	// DOM_Core 963-1028: the player's skills (DOM_PlayerAlias), another captive's mind, or an NPC's skill faction
	float Mind::core_GetEnforcerModifier(RE::Actor* a_abuser) { return NpcSkillModifier(a_abuser, 12); }
	float Mind::core_GetPredatorModifier(RE::Actor* a_abuser) { return NpcSkillModifier(a_abuser, 15); }
	float Mind::core_GetPersuaderModifier(RE::Actor* a_abuser) { return NpcSkillModifier(a_abuser, 13); }
	float Mind::core_GetDepraverModifier(RE::Actor* a_abuser) { return NpcSkillModifier(a_abuser, 14); }
	float Mind::core_GetSlaverModifier(RE::Actor* a_abuser) { return NpcSkillModifier(a_abuser, 16); }
	float Mind::core_GetDeceiverModifier(RE::Actor* a_abuser) { return NpcSkillModifier(a_abuser, 17); }
	float Mind::core_GetTrainingSpeed(RE::Actor* a_abuser)  // DOM_Core 1030
	{
		return core_num(a_abuser && a_abuser->IsPlayerRef() ? "train_speed_player" : "train_speed_npc");
	}

	std::string Mind::core_text(std::string_view a_member)
	{
		const auto it = g_t.memberKey.find(Lower(a_member));
		return it != g_t.memberKey.end() ? Settings::Text(it->second) : std::string{};
	}

	float SkillModifier(RE::Actor* a_abuser, int a_skill) { return NpcSkillModifier(a_abuser, a_skill); }

	void TrainSkill(RE::Actor* a_abuser, int a_skill, float a_amount)
	{
		if (!a_abuser || a_abuser->IsPlayerRef()) {
			Mind::player_TrainSkill(std::clamp(a_skill, 12, 17), a_amount);
			return;
		}
		Mind helper;  // DOM_Core.TrainSkill* has no self: an empty mind routes it (it trains nothing of its own)
		helper.akRef = nullptr;
		helper.core_TrainSkill(a_abuser, a_skill, a_amount);
	}

	std::string Mind::core_GetPersonalityType(int a_index) const { return ListAt(g_t.personalityDescs, a_index, "uninterested", false); }

	namespace
	{
		int DifficultyLevel(float a_sum)  // DOM_Core 4806
		{
			const float level = a_sum * 100.0f / 6.0f;
			if (level < 8.0f) {
				return 0;
			} else if (level < 16.0f) {
				return 1;
			} else if (level < 30.0f) {
				return 2;
			} else if (level < 40.0f) {
				return 3;
			} else if (level < 50.0f) {
				return 4;
			} else if (level < 60.0f) {
				return 5;
			} else if (level < 70.0f) {
				return 6;
			} else if (level <= 100.0f) {
				return 7;
			} else if (level <= 200.0f) {
				return 8;
			}
			return 9;
		}

		// DOM_Core.SetDateInDaysToFactions 6171 (DOM_Util.SetFactionRank for each part)
		void DateToFactions(Mind& m, std::string_view a_days, std::string_view a_months, std::string_view a_years, float a_value)
		{
			const auto util = [&](std::string_view a_faction, int a_rank) {
				if (a_rank > 127) {
					m.SetRank(a_faction, 127);
				} else if (a_rank > 0) {
					m.SetRank(a_faction, a_rank);
				} else {
					m.RemoveFaction(a_faction);
				}
			};
			int ndays = static_cast<int>(a_value);
			if (ndays < 0) {
				return;
			}
			if (ndays < 31) {
				util(a_days, ndays);
				m.RemoveFaction(a_months);
				m.RemoveFaction(a_years);
				return;
			}
			int nmonths = ndays / 30;
			ndays = ndays - nmonths * 30;
			if (nmonths <= 12) {
				util(a_days, ndays);
				util(a_months, nmonths);
				m.RemoveFaction(a_years);
				return;
			}
			int nyears = nmonths / 12;
			if (nyears > 127) {
				nyears = 127;
			}
			nmonths = nmonths - nyears * 12;
			if (nmonths > 127) {
				nmonths = 127;
			}
			// DoM bug, fixed: DoM subtracted the months and years from the days a second time here, though ndays is
			// already the remainder below one month
			if (ndays > 127) {
				ndays = 127;
			}
			util(a_days, ndays);
			util(a_months, nmonths);
			util(a_years, nyears);
		}
	}

	std::string Mind::core_GetTrainingDifficulty(float a_sum) const { return ListAt(g_t.difficultyDescs, DifficultyLevel(a_sum), "whatever", false); }
	std::string Mind::core_GetSlaverProficiency(float a_sum) const { return ListAt(g_t.proficiencyDescs, DifficultyLevel(a_sum), "unapologetic", false); }
	void        Mind::core_SetFactionsTraumaInDays(float a_value) { DateToFactions(*this, "DOMTraumaInDays", "DOMTraumaInMonths", "DOMTraumaInYears", a_value); }
	void Mind::core_SetFactionsEnslavedInDays(float a_value) { DateToFactions(*this, "DOMEnslavedInDays", "DOMEnslavedInMonths", "DOMEnslavedInYears", a_value); }
	void Mind::core_NPCCheckForceGreet() { CoreFamily::CheckForceGreet(); }  // DOM_Core 8676 (CoreFamily.cpp)

	// for DOM_Core's by-key getters (CoreLib.cpp): the index of a JSON key in PunishmentReasons.json (0),
	// PraisingReasons.json (1) or KinkReasons.json (2); -1 when the key is not there
	int ReasonIndexByKey(int a_table, std::string_view a_key)
	{
		const auto& list = a_table == 0 ? g_t.punish : a_table == 1 ? g_t.praise : g_t.kinks;
		for (std::size_t i = 0; i < list.size(); ++i) {
			if (Personality::Data::Same(list[i].key, a_key)) {
				return static_cast<int>(i);
			}
		}
		return -1;
	}

	int  Mind::core_GetJSONNumberOfPunishmentReasons() { return static_cast<int>(g_t.punish.size()); }
	std::string Mind::core_GetJSONPunishmentReasonNameByIndex(int a_index, int a_sex)  // DOM_Core 2350
	{
		const auto* r = ReasonAt(g_t.punish, a_index);
		return r ? ((a_sex % 2) == 1 ? r->female : r->male) : std::string{};
	}
	std::string Mind::core_GetJSONPunishmentTrainingCheckByIndex(int a_index)
	{
		const auto* r = ReasonAt(g_t.punish, a_index);
		return r ? r->check : std::string{};
	}
	std::string Mind::core_GetJSONPunishmentArousalModifierByIndex(int a_index)
	{
		const auto* r = ReasonAt(g_t.punish, a_index);
		return r ? r->modifier : std::string{};
	}
	std::vector<float> Mind::core_GetJSONPunishmentTrainingValuesByIndex(int a_index)
	{
		const auto* r = ReasonAt(g_t.punish, a_index);
		return r ? r->values : std::vector<float>{};
	}
	std::vector<std::string> Mind::core_GetJSONPunishmentTrainingStatsByIndex(int a_index)
	{
		const auto* r = ReasonAt(g_t.punish, a_index);
		return r ? r->stats : std::vector<std::string>{};
	}
	std::string Mind::core_GetJSONPraisingReasonNameByIndex(int a_index, int a_sex)
	{
		const auto* r = ReasonAt(g_t.praise, a_index);
		return r ? ((a_sex % 2) == 1 ? r->female : r->male) : std::string{};
	}
	// DOM_Core 2331 / 2503: the female names first, then the male ones; 0 ("no reason") when unknown
	int Mind::core_GetJSONPunishmentReasonIndexByName(std::string_view a_reason)
	{
		for (int pass = 0; pass < 2; ++pass) {
			for (std::size_t i = 0; i < g_t.punish.size(); ++i) {
				if (Personality::Data::Same(pass == 0 ? g_t.punish[i].female : g_t.punish[i].male, a_reason)) {
					return static_cast<int>(i);
				}
			}
		}
		logger::info("mind: no punishment reason '{}'", a_reason);
		return 0;
	}
	int Mind::core_GetJSONPraisingReasonIndexByName(std::string_view a_reason)
	{
		for (int pass = 0; pass < 2; ++pass) {
			for (std::size_t i = 0; i < g_t.praise.size(); ++i) {
				if (Personality::Data::Same(pass == 0 ? g_t.praise[i].female : g_t.praise[i].male, a_reason)) {
					return static_cast<int>(i);
				}
			}
		}
		logger::info("mind: no praising reason '{}'", a_reason);
		return 0;
	}
	int         Mind::core_GetJSONNumberOfPraisingReasons() { return static_cast<int>(g_t.praise.size()); }
	std::string Mind::core_GetJSONPraisingTrainingCheckByIndex(int a_index)
	{
		const auto* r = ReasonAt(g_t.praise, a_index);
		return r ? r->check : std::string{};
	}
	std::string Mind::core_GetJSONPraisingArousalModifierByIndex(int a_index)
	{
		const auto* r = ReasonAt(g_t.praise, a_index);
		return r ? r->modifier : std::string{};
	}
	std::vector<float> Mind::core_GetJSONPraisingTrainingValuesByIndex(int a_index)
	{
		const auto* r = ReasonAt(g_t.praise, a_index);
		return r ? r->values : std::vector<float>{};
	}
	std::vector<std::string> Mind::core_GetJSONPraisingTrainingStatsByIndex(int a_index)
	{
		const auto* r = ReasonAt(g_t.praise, a_index);
		return r ? r->stats : std::vector<std::string>{};
	}
	int         Mind::core_GetJSONNumberOfKinkReasons() { return static_cast<int>(g_t.kinks.size()); }
	std::string Mind::core_GetJSONKinkReasonNameByIndex(int a_index, int a_sex)
	{
		const auto* r = ReasonAt(g_t.kinks, a_index);
		return r ? ((a_sex % 2) == 1 ? r->female : r->male) : std::string{};
	}
	std::string Mind::core_GetJSONKinkArousalModifierByIndex(int a_index)
	{
		const auto* r = ReasonAt(g_t.kinks, a_index);
		return r ? r->modifier : std::string{};
	}
	std::vector<float> Mind::core_GetJSONKinkTrainingValuesByIndex(int a_index)
	{
		const auto* r = ReasonAt(g_t.kinks, a_index);
		return r ? r->values : std::vector<float>{};
	}
	std::vector<std::string> Mind::core_GetJSONKinkTrainingStatsByIndex(int a_index)
	{
		const auto* r = ReasonAt(g_t.kinks, a_index);
		return r ? r->stats : std::vector<std::string>{};
	}

	// DOM01.DOMNPCTrainingRandom (DOM_Core 4286): a captive's mind trains itself; Deviation: an NPC without a mind
	// (vampire feeding on a stranger) is not trained, -1
	int Mind::core_DOMNPCTrainingRandom(RE::Actor* akVictim, float amount)
	{
		auto* self = akRef;
		if (auto* other = Find(akVictim)) {
			const int i = other->TrainRandom(amount);
			Find(self);
			return i;
		}
		logger::info("mind: DOMNPCTrainingRandom on an NPC without a mind is not ported");
		return -1;
	}

	// --- DOM_Generator -------------------------------------------------------------------------------------------------
	float Mind::gen_GetReactionChance(float a_facet, float a_training, float a_strength) { return a_facet * (1.0f - a_training) * a_strength; }  // 8038
	std::string Mind::gen_GetTrainingStatusNameByIndex(int a_index) { return ListAt(g_t.trainingStatus, a_index, "Unknown status", true); }
	std::string Mind::gen_GetSlaverStatusNameByIndex(int a_index) { return ListAt(g_t.slaverStatus, a_index, "Unknown status", true); }
	std::string Mind::gen_GetMoodStatusByIndex(int a_index) { return ListAt(g_t.moodStatus, a_index, "unknown mood", true); }
	std::string Mind::gen_GetMoodDescByIndex(int a_index) { return ListAt(g_t.moodDescs, a_index, "an unknown mood", true); }

	bool Mind::gen_IsFacetDependsOn(int a_facet, int a_trait)  // DOM_Generator 583
	{
		if (a_trait < 0) {
			return true;
		}
		++a_trait;
		const auto& t = Personality::Data::Get();
		const auto  at = [&](const std::vector<std::int32_t>& a_list) {
			return a_facet >= 0 && a_facet < static_cast<int>(a_list.size()) ? std::abs(a_list[static_cast<std::size_t>(a_facet)]) : 0;
		};
		return at(t.facetMod1) == a_trait || at(t.facetMod2) == a_trait || at(t.facetMod3) == a_trait;
	}

	float Mind::gen_GetFacetByIndex(int a_facet, const std::array<float, 12>& a_traits)
	{
		return Personality::GetFacetByIndex(a_facet, std::vector<float>(a_traits.begin(), a_traits.end()));
	}

	float Mind::gen_GetInverseFacetByIndex(int a_facet, const std::array<float, 12>& a_traits)
	{
		return Personality::GetInverseFacetByIndex(a_facet, std::vector<float>(a_traits.begin(), a_traits.end()));
	}

	std::string Mind::gen_GetFacetNameByIndex(int a_facet) { return ListAt(Personality::Data::Get().facetNames, a_facet, "", false); }
	std::string Mind::gen_GetInverseFacetNameByIndex(int a_facet) { return ListAt(Personality::Data::Get().facetInverse, a_facet, "", false); }
	std::string Mind::gen_GetTrainingNameByIndex(int a_index) { return ListAt(Personality::Data::Get().trainingNames, a_index, "", false); }

	int Mind::gen_GetFacetIndexByName(std::string_view a_name)
	{
		const auto& names = Personality::Data::Get().facetNames;
		for (std::size_t i = 0; i < names.size(); ++i) {
			if (Personality::Data::Same(names[i], a_name)) {
				return static_cast<int>(i);
			}
		}
		return -1;
	}

	int Mind::gen_GetInverseFacetIndexByName(std::string_view a_name)
	{
		const auto& names = Personality::Data::Get().facetInverse;
		for (std::size_t i = 0; i < names.size(); ++i) {
			if (Personality::Data::Same(names[i], a_name)) {
				return static_cast<int>(i);
			}
		}
		return -1;
	}

	// --- DOM_PlayerAlias: the player as a slaver; its skill system is not ported ---------------------------------------
	int Mind::player_GetPlayerSex()
	{
		auto* player = RE::PlayerCharacter::GetSingleton();
		auto* base = player ? player->GetActorBase() : nullptr;
		return base && base->GetSex() == RE::SEX::kFemale ? 1 : 0;
	}
	std::string Mind::player_GetPlayerTitle() { return player_GetPlayerSex() == 1 ? "Mistress" : "Master"; }
	std::string Mind::player_GetPlayerObjective() { return player_GetPlayerSex() == 1 ? "her" : "him"; }
	std::string Mind::player_GetPlayerPossessive() { return player_GetPlayerSex() == 1 ? "her" : "his"; }
	std::string Mind::player_GetPlayerPronoun() { return player_GetPlayerSex() == 1 ? "she" : "he"; }
	// the player's slaver skills: the player's own Mind (MindLife.cpp PlayerMind), as DOM_PlayerAlias.actor_mind
	float       Mind::player_GetDeceiverModifier() { return player_GetModifier(17); }
	float       Mind::player_GetEnforcerModifier() { return player_GetModifier(12); }
	float       Mind::player_GetPredatorModifier() { return player_GetModifier(15); }
	bool        Mind::player_HasBroken() { return false; }  // DOM_PlayerAlias.HasBroken is a function with an actor (OnBroken below)
	RE::Actor*  Mind::player_playerCombatTarget() { return nullptr; }
	bool        Mind::player_playerSkillsMessageToggle() { return Settings::Bool("PlayerSkillsMessageToggle"); }
	bool        Mind::player_playerTrainingMessageDisplay() { return false; }

	// DOM_Sexlab.IsAnimating (SexLab / OStim factions) or DoM's own mark of a scene it set up (the timed scene too)
	bool Mind::sexlab_IsAnimating() const { return Sex::IsAnimating(akRef) || Rank("DOMAnimatingFaction") == 2; }

	// --- DOM_Actor (the same alias) ------------------------------------------------------------------------------------
	namespace
	{
		Registry::Behaviour BehaviourOf(RE::Actor* a_actor)
		{
			const auto* person = Registry::Find(a_actor);
			return person ? person->behaviour : Registry::Behaviour::None;
		}

		bool Held(RE::Actor* a_actor)
		{
			using B = Registry::Behaviour;
			const auto b = BehaviourOf(a_actor);
			return b == B::Tied || b == B::Chained || b == B::Restrained || b == B::Fleeing || b == B::Caged || b == B::Bagged;
		}
	}

	// DOM_Actor.canIdle (A 246-306), the shared getter: this read only DOMIdleNotAllowed and the SexLab scene, so poses
	// went to slaves who walked, sat, fought, held a weapon or wore cuffs (R1, 19.12)
	bool Mind::aa_canIdle() const { return ActorAlias::CanIdle(akRef); }
	bool Mind::aa_canMove() const { return akRef && !Held(akRef) && ActorAlias::CanMove(akRef); }
	bool Mind::aa_canRunAway() const { return ActorAlias::CanRunAway(akRef); }
	bool Mind::aa_is_moving() const
	{
		const auto* state = akRef ? akRef->AsActorState() : nullptr;
		return state && (state->IsRunning() || state->IsSprinting() || state->IsWalking());
	}
	// A 4571: restrained, cuffed, an arm device - the shared getter (this copy missed the DD / ZaZ arm devices and worn
	// restraints DoM counts through has_arms_device and wornRestraints)
	bool Mind::aa_is_bounded() const { return ActorAlias::IsBounded(akRef); }
	bool Mind::aa_is_restrained() const { return ActorAlias::IsRestrained(akRef); }
	bool Mind::aa_is_leashed() const { return InFaction("DOMIsLeashed"); }
	bool Mind::aa_is_naked() const { return InFaction("DOMIsNaked"); }
	bool Mind::aa_is_running_away() const { return ActorAlias::IsRunningAway(akRef); }
	bool Mind::aa_is_shamed() const { return Marks::IsShamed(akRef); }  // DOM_Actor.is_shamed (A 4017 / 4660, ActorMarks.cpp)
	bool Mind::aa_is_trainer() const { return ActorAlias::IsTrainer(akRef); }
	bool Mind::aa_is_in_city() const { return LocationHas(akRef, "LocTypeCity") || LocationHas(akRef, "LocTypeTown"); }
	bool Mind::aa_is_in_dungeon() const { return LocationHas(akRef, "LocTypeDungeon"); }
	bool Mind::aa_is_bathing() const { return Bathing::IsBathing(akRef); }
	bool Mind::aa_is_initializing() const { return false; }
	bool Mind::aa_has_armor() const { return Rank("DOMHasArmor") > 0; }
	bool Mind::aa_has_weapon() const { return Rank("DOMHasWeapon") > 0; }
	bool Mind::aa_has_jewelry() const { return Rank("DOMHasJewelry") > 0; }
	float Mind::aa_has_weapon_value() const { return static_cast<float>(std::max(0, Rank("DOMHasWeapon"))); }
	float Mind::aa_has_armor_value() const { return static_cast<float>(std::max(0, Rank("DOMHasArmor"))); }
	float Mind::aa_has_jewelry_value() const { return static_cast<float>(std::max(0, Rank("DOMHasJewelry"))); }
	float Mind::aa_has_gold_value() const { return akRef ? static_cast<float>(std::max(0, akRef->GetGoldAmount())) : 0.0f; }
	bool  Mind::aa_has_gold() const { return aa_has_gold_value() > 0.0f; }
	bool  Mind::aa_has_armor_in_inventory() const
	{
		return HasInInventory(akRef, [](RE::TESBoundObject& a_item) {
			auto* armor = a_item.As<RE::TESObjectARMO>();
			return armor && armor->GetArmorRating() > 0.0f && !armor->IsShield();
		});
	}
	bool Mind::aa_has_weapon_in_inventory() const
	{
		return HasInInventory(akRef, [](RE::TESBoundObject& a_item) { return a_item.IsWeapon(); });
	}
	bool Mind::aa_has_shield_in_inventory() const
	{
		return HasInInventory(akRef, [](RE::TESBoundObject& a_item) {
			auto* armor = a_item.As<RE::TESObjectARMO>();
			return armor && armor->IsShield();
		});
	}
	// the device flags of DOM_Actor.SetBondageDeviceStatus (A 4687): Devices.cpp holds every device keyword list
	bool Mind::aa_has_collar() const { return Devices::WornCollar(akRef); }
	bool Mind::aa_has_device() const { return Devices::WornDevice(akRef); }
	bool Mind::aa_has_leash() const { return Devices::WornLeash(akRef) || aa_is_leashed(); }
	bool Mind::aa_has_mouth_gag() const { return InFaction("DOMHasMouthGag"); }
	bool Mind::aa_has_blindfold() const { return InFaction("DOMHasBlindfold"); }
	bool Mind::aa_has_cuffs_back() const { return InFaction("DOMHasCuffsBack"); }
	bool Mind::aa_has_cuffs_front() const { return InFaction("DOMHasCuffsFront"); }
	bool Mind::aa_has_cuffs_crossed() const { return InFaction("DOMHasCuffsCrossed"); }
	bool Mind::aa_has_cuffs_boxtied() const { return InFaction("DOMHasCuffsBoxTied"); }
	bool Mind::aa_has_armbinder() const { return Devices::WornArmbinder(akRef); }
	bool Mind::aa_has_yoke() const { return Devices::WornYoke(akRef); }
	bool Mind::aa_has_petsuit() const { return Devices::WornDDPetSuit(akRef); }
	bool Mind::aa_has_straitjacket() const { return Devices::WornDDStraitJacket(akRef); }
	bool Mind::aa_has_disablekick() const { return Devices::WornDDDisableKick(akRef); }
	bool Mind::aa_has_dwarven_device() const { return Devices::WornDwarvenDevice(akRef); }
	bool Mind::aa_has_plug_anal() const { return InFaction("DOMHasAnalPlug"); }
	bool Mind::aa_has_plug_vaginal() const { return InFaction("DOMHasVaginalPlug"); }
	bool Mind::aa_hasTears() const { return akRef && DOMFW::Tears::Level(akRef) > 0; }
	// A 12143: dialogue blocking and DOM_Dialogue are not ported; no comment while the player talks to her
	bool Mind::aa_CanTalk() const { return akRef && Is3DLoaded() && !InDialogue(akRef) && !aa_has_mouth_gag(); }
	bool Mind::aa_IsFollowingPlayer() const { return InFaction("DOMActionFollowing"); }
	bool Mind::aa_IsStruggling() const { return ActorAlias::IsStruggling(akRef); }
	bool Mind::aa_is_behaviour_pose() const { return ActorAlias::IsPosing(akRef); }
	bool Mind::aa_IsTied() const { return InFaction("DOMActionTied"); }
	RE::Actor* Mind::aa_GetCurrentTrainer() const { return ActorAlias::Trainer(akRef); }
	RE::Actor* Mind::aa_GetMyRival() const { return ActorAlias::MyRival(akRef); }
	bool       Mind::zaz_wornMagicLeash() const { return aa_has_leash(); }  // DOM_ZAZ 1068 (DD / PAH leash keywords)

	// DOM_Actor.Anim_* (A 8713-8990): the idles DoM plays when canIdle. The pose pickers of DOM_Animator (cover self,
	// shamed, shocked) and the cuffed "please stop" offsets are not ported: those only log.
	void Mind::aa_Anim_AggressiveGesture()
	{
		if (aa_canIdle()) {
			PlayIdle(akRef, "IdleCivilWarCheer");
		}
	}
	// A 8788 Anim_CoverSelf / 8805 Anim_Shamed / 8822 Anim_Shocked: DOM_Animator.GetCoveringPose / GetShamedPose /
	// GetShockedPose 1487-1510, the pose of the list by the personality index
	bool Mind::aa_Anim_CoverSelf()
	{
		// bound arms cover nothing (18.12): no pose, and no default state for an OAR modesty set either
		if (!aa_canIdle() || !IsShamable() || !akRef || Devices::ArmsBound(akRef)) {
			return false;
		}
		// DoM's cover poses are fixed full-body idles: a slave who then follows the player slid along with her legs still
		// (owner, 04.12; a man too, 08.12). Where an OAR modesty set covers the slave's sex standing and walking (women:
		// ours or Dynamic Feminine Female Modesty; men: ours, naked_male), the idle is cleared so the set plays
		if (Animator::ModestyCovers(akRef)) {
			aa_IdleEvent("IdleForceDefaultState");
			return true;
		}
		const bool male = (actorSex % 2) == 0;
		const auto pose = Animator::PoseFromList(male ? "DOMIdleMaleCovering" : "DOMIdleFemaleCovering", GetPersonalityIndex(), male ? "DOMZaZCoverSelfM" : "DOMZaZCoverSelfF");
		aa_IdleEvent(pose);
		return true;
	}
	void Mind::aa_Anim_Cower()
	{
		if (aa_canIdle()) {
			PlayIdle(akRef, "IdleCoweringLoose");
		}
	}
	void Mind::aa_Anim_Cries()
	{
		aa_TryApplyTears();
		if (aa_canIdle()) {
			PlayIdle(akRef, "IdleChildCryingStart");
		}
	}
	void Mind::aa_Anim_CrossArms()
	{
		if (aa_canIdle()) {
			PlayIdle(akRef, "IdleOffsetArmsCrossedStart");
		}
	}
	void Mind::aa_Anim_IdleReset() { ActorAlias::ResetPose(akRef); }
	void Mind::aa_Anim_LookDown() { aa_Anim_Salute(); }  // A 8916: SendAnimationEvent(salutePose), as Anim_Salute
	void Mind::aa_Anim_Nervous()
	{
		if (aa_canIdle()) {
			PlayIdle(akRef, "IdleNervous");
		}
	}
	void Mind::aa_Anim_PleaseStop() { ActorAlias::PleaseStop(akRef); }
	void Mind::aa_Anim_Salute()  // A 8878: Debug.SendAnimationEvent(akRef, DOM01.salutePose) - DOM_Core 420 default, no setting
	{
		if (aa_canIdle()) {
			Animations::Send(akRef, "IdleHandsBehindBack");
		}
	}
	bool Mind::aa_Anim_Shamed()
	{
		if (!aa_canIdle() || !IsShamable() || !akRef || Devices::ArmsBound(akRef)) {  // as aa_Anim_CoverSelf
			return false;
		}
		// DoM's shamed list is its cover list again (DOMZaZAPCSHF A1/A2/E3, DOMZaZCoverSelfF): the same still full-body idles
		// that slid a following slave along with her legs frozen (owner, 05.12, Arcadia). Covered by Dynamic Feminine Female
		// Modesty exactly as aa_Anim_CoverSelf
		if (Animator::ModestyCovers(akRef)) {
			aa_IdleEvent("IdleForceDefaultState");
			return true;
		}
		const bool male = (actorSex % 2) == 0;
		aa_IdleEvent(Animator::PoseFromList(male ? "DOMIdleMaleShamed" : "DOMIdleFemaleShamed", GetPersonalityIndex(), male ? "DOMZaZCoverSelfM" : "DOMZaZCoverSelfF"));
		return true;
	}
	bool Mind::aa_Anim_Shocked()
	{
		if (!aa_canIdle() || !IsShamable() || !akRef || Devices::ArmsBound(akRef)) {  // every shocked pose uses the hands
			return false;
		}
		const bool male = (actorSex % 2) == 0;
		aa_IdleEvent(Animator::PoseFromList(male ? "DOMIdleMaleShocked" : "DOMIdleFemaleShocked", GetPersonalityIndex(),
			male ? "DOMEstrusExhaustedBack" : "DOMEstrusExhaustedFront"));
		return true;
	}

	void Mind::aa_PlayIdle(std::string_view a_property) { PlayIdle(akRef, a_property); }

	void Mind::aa_IdleEvent(std::string_view a_event)  // A 7864 Anim_IdleByString: Debug.SendAnimationEvent when canIdle
	{
		if (aa_canIdle()) {
			Animations::Send(akRef, a_event);
		}
	}

	void Mind::aa_PushMeAway(float amount)  // A 9054
	{
		if (akRef && akRef->Is3DLoaded()) {
			RE::Actor* self = akRef;
			Pap(akRef, "PushActorAway", std::move(self), amount);
		}
	}

	void Mind::aa_SetUnconscious(bool a_on)
	{
		if (akRef) {
			Pap(akRef, "SetUnconscious", a_on);
		}
	}

	void Mind::aa_TripAndFall(float amount)  // A 9074 (the 1 s wait before the push is not kept)
	{
		if (!akRef || !aa_canMove()) {
			return;
		}
		const auto* state = akRef->AsActorState();
		if (state && (state->IsRunning() || state->IsSprinting())) {
			SendNotificationEmotion(name + " trips and falls");
			aa_PushMeAway(MOD_Panic() * amount);
			SetNextPunishmentReasonSilent(31);  // "being too slow"
		} else if (state && !state->IsSwimming() && !state->IsFlying() && !akRef->IsOnMount()) {
			SendNotificationEmotion(name + " " + actorBeVerb + " loosing balance");
			ActorAlias::AnimLocal(akRef, "DOMBaboDefeatKnockOutStart");  // A 9084 Anim_LocalByString (not canIdle: she stumbles cuffed or walking)
			aa_PushMeAway(0.0f);
		}
	}

	// A 755 SetCombatPackageOverride (on) / 770 UnSetCombatPackageOverride (off): the alias package's combat branch
	// reads DOMActionFighting; a slave that may not fight is a prisoner and not a teammate
	void Mind::aa_SetCombatPackageOverride(bool a_on)
	{
		if (!akRef || is_player_actor()) {
			return;
		}
		auto* prisoner = Forms::Get<RE::TESFaction>("dunPrisonerFaction");
		if (a_on) {
			RemoveFaction("DOMActionFighting");
			if (is_slave() && prisoner) {
				Forms::SetFaction(akRef, prisoner, 0);
			}
			if (akRef->IsPlayerTeammate()) {
				akRef->GetActorRuntimeData().boolBits.reset(RE::Actor::BOOL_BITS::kPlayerTeammate);
				Forms::StopCombatAlarm(akRef);
			}
		} else {
			SetRank("DOMActionFighting", 1);
			if (prisoner) {
				Forms::RemoveFaction(akRef, prisoner);
			}
			if (InFaction("DOMActionFollowing")) {
				akRef->GetActorRuntimeData().boolBits.set(RE::Actor::BOOL_BITS::kPlayerTeammate);
			}
		}
		akRef->EvaluatePackage();
	}
	bool Mind::aa_Anim_WarmArms()
	{
		if (!aa_canIdle()) {
			return false;
		}
		PlayIdle(akRef, "IdleWarmArms");
		return true;
	}

	// DOM_Actor.TryApplyTears (A 15726) through the Tears module, as Bridges.cpp does it for the shim native
	void Mind::aa_TryApplyTears()
	{
		if (!akRef || !DOMFW::Tears::Available() || actorType != 0) {
			return;
		}
		const bool female = (actorSex % 2) == 1;
		const bool tears = Settings::Bool(female ? "TearsFToggle" : "TearsMToggle");
		const bool mascara = Settings::Bool(female ? "MascaraFToggle" : "MascaraMToggle");
		if (!tears && !mascara) {
			return;
		}
		const auto level = DOMFW::Tears::Level(akRef);
		if (level < 2 && !tears) {
			return;
		}
		if (DOMFW::Tears::Raise(akRef, level == 2 && mascara)) {
			SetRank("DOMTobeComfortedFaction", 0);
		}
	}
	void Mind::aa_TryRemoveTears(int a_amount)
	{
		if (akRef) {
			DOMFW::Tears::Lower(akRef, a_amount);
		}
	}
	void Mind::aa_TryCallForHelp() { ActorAlias::TryCallForHelp(akRef, false); }
	bool Mind::aa_TryRunAway() { return ActorAlias::TryRunAway(akRef, false); }
	bool Mind::aa_TryRunAwayGang() { return ActorAlias::TryRunAway(akRef, true); }
	void Mind::aa_TurnOffCrimeFaction() { ActorAlias::TurnOffCrime(akRef); }  // A 9455
	void Mind::aa_UnregisterPose() { ActorAlias::UnregisterPose(akRef); }
	void Mind::aa_SetTatsGlowColor() {}  // SlaveTats glow by training status: not ported
	void Mind::aa_CheckAndSetOutfit() {}  // Clothes owns the outfit
	void Mind::aa_EquipOutfit() {}
	// Deviation: not while AfterAssign runs (the capture holds its own pose; Clothes sets a new slave up itself) and not
	// for a captive whose 3D is not loaded (no equip pass on an unloaded actor; the next 3D load re-applies the rules)
	void Mind::aa_TryWearClothes(bool a_anim)
	{
		if (akRef && !is_initializing && akRef->Is3DLoaded()) {
			Clothes::TryWearClothes(akRef, a_anim);
		}
	}
	void Mind::aa_ChooseComment(std::string_view a_which) { ActorAlias::Comment(akRef, a_which, RE::PlayerCharacter::GetSingleton()); }
	void Mind::aa_ChooseAnswer(std::string_view a_which) { ActorAlias::Answer(akRef, a_which, RE::PlayerCharacter::GetSingleton()); }


	// =================================================================================================== co-save
	namespace
	{
		constexpr std::uint32_t kVersion = 4;  // v3: the memories moved to the diary's record 'DIAR' (one store); v4: arousal (MindSex)

		// every saved field, in one order for save and load ('MIND' v1 layout; a_version only skips what v1 / v2 had)
		template <class F>
		void Fields(Mind& m, F&& f, std::uint32_t a_version)
		{
			f(m.name), f(m.title), f(m.actorSex), f(m.actorType), f(m.actorPossessive), f(m.actorObjective), f(m.actorPronoun), f(m.actorBeVerb),
				f(m.actorHaveVerb), f(m.actorLevel);
			f(m.mood_swing_ticks), f(m.mood_swing_max), f(m.canChangeMood), f(m.mood_), f(m.state_);
			f(m.default_aggression), f(m.default_confidence), f(m.default_assistance), f(m.default_morality);
			f(m.enslaved_time), f(m.broken_time);
			if (a_version < 3) {
				float memory_capture_time = 0.0f;  // v1 / v2 only: now the diary's capture_time
				f(memory_capture_time);
			}
			f(m.chance_runaway_), f(m.chance_runaway_gang_), f(m.chance_happy_), f(m.chance_fine_), f(m.chance_neutral_), f(m.chance_angry_),
				f(m.chance_angry_for_unfairness_), f(m.chance_angry_for_injustice_), f(m.chance_defiant_), f(m.chance_afraid_), f(m.chance_afraid_spontaneous_),
				f(m.chance_scared_), f(m.chance_terrified_), f(m.chance_crushed_), f(m.chance_sad_), f(m.chance_sad_for_unfairness_),
				f(m.chance_sad_for_injustice_), f(m.chance_proud_), f(m.chance_ashamed_), f(m.chance_ashamed_spontaneous_), f(m.chance_shock_), f(m.chance_broken_),
				f(m.chance_loyal_), f(m.chance_charmed_), f(m.chance_inlove_), f(m.chance_jealous_), f(m.chance_depressed_), f(m.chance_insecure_),
				f(m.chance_recover_from_angry_), f(m.chance_recover_from_afraid_), f(m.chance_recover_from_sad_), f(m.chance_recover_from_ashamed_),
				f(m.chance_recover_from_shock_), f(m.chance_recover_from_broken_), f(m.chance_recover_from_depressed_), f(m.chance_recover_from_insecure_),
				f(m.chance_recover_from_jealous_), f(m.chance_respectful_), f(m.chance_fighting_), f(m.chance_punished_multiplier_),
				f(m.chance_recently_punished_inverted_), f(m.chance_recently_punished_), f(m.registered_updates1), f(m.registered_updates2);
			f(m.is_freed_slave_), f(m.is_slave_), f(m.is_slaver_), f(m.is_player_actor_), f(m.actor_owner_sex_), f(m.is_player_slave_), f(m.is_love_interest_),
				f(m.actor_owner), f(m.actor_owner_title), f(m.actor_owner_objective), f(m.actor_owner_possessive), f(m.actor_owner_pronoun),
				f(m.actor_owner_opronoun);
			f(m.HEXACO_Traits), f(m.HEXACO_Base), f(m.HEXACO_Facets), f(m.HEXACO_InverseFacets), f(m.TRAINING_Stats), f(m.TRAINING_Virginity),
				f(m.TRAINING_Counter), f(m.MOD_SumAll_), f(m.MOD_SkillAll_), f(m.total_training_), f(m.total_love_feelings_), f(m.total_loyal_feelings_);
			f(m.was_fighting), f(m.was_fighting_for_player_), f(m.was_silent), f(m.was_allowed_toorgasm), f(m.bHasFought);
			f(m.timer_obedient), f(m.training_status), f(m.training_status_name), f(m.slaver_status), f(m.slaver_status_name);
			f(m.promiseTimer), f(m.promiseOath), f(m.promise_kept_);
			f(m.ticks_since_last_hit), f(m.time_last_abused), f(m.time_last_resilience), f(m.end_punishment_on_next_tick), f(m.ticks_since_last_punished_);
			f(m.personality_index), f(m.Sum_HEXACO), f(m.Sum_PRISM);
			f(m.next_punishment_reason_slot_), f(m.next_punishment_reason_nb), f(m.last_punishment_reason), f(m.last_toldoff_reason_),
				f(m.last_punishment_reason_name), f(m.warn_punishment_reason_), f(m.warn_punishment_reason_name), f(m.last_toldoff_reason_name), f(m.abuse_type),
				f(m.force_crying_as_punishment_reason), f(m.timer_warned), f(m.reason_warned), f(m.next_praise_reason_slot_), f(m.next_praise_reason_nb),
				f(m.last_praise_reason), f(m.last_praise_reason_name);
			f(m.anger_factor);
		}

		// the memory arrays a v2 record carried after the kinks (read and dropped: the diary's store is the one kept)
		struct MemoriesV2
		{
			std::string                  origin_txt, description_txt, journal1_txt, journal2_txt;
			int                          capture_mood{ -1 }, capture_ntimes{ 0 }, capture_rtimes{ 0 }, capture_ftimes{ 0 };
			std::string                  capture_location, capture_occupation, capture_origin, capture_type, capture_txt;
			int                          entries{ 0 };
			std::array<float, 128>       time{};
			std::array<int, 128>         category{}, mood{}, level{}, ntimes{}, ncat{};
			std::array<bool, 128>        respectful{}, flag{};
			std::array<std::string, 128> location{}, type{}, reason{}, txt{};
		};

		// 'MIND' v2 / v3: the fields of part 2 (MindInteract.inl / MindLife.inl), after the v1 fields of the same mind
		template <class F>
		void FieldsV2(Mind& m, F&& f, std::uint32_t a_version)
		{
			f(m.whipping_active), f(m.whipping_by_trainer), f(m.whipping_reason), f(m.whipping_reason_name), f(m.whipping_pain_damage), f(m.cane_pain_damage),
				f(m.slap_pain_damage), f(m.whip_pain_damage), f(m.whipping_type), f(m.current_punishment_type), f(m.current_punishment_reason),
				f(m.current_punishment_reason_name), f(m.correct_cover_self);
			f(m.drunk_passedout), f(m.drugged_passedout), f(m.drunk_level_), f(m.drunk_traits_save01), f(m.drunk_traits_save02), f(m.drunk_traits_save06),
				f(m.drunk_traits_save07), f(m.drunk_traits_save08), f(m.drunk_traits_save10), f(m.intake_alcohol), f(m.blood_alcohol), f(m.intake_alcohol_time),
				f(m.intake_alcohol_last_time), f(m.intake_alcohol_start_level), f(m.blood_alcohol_time), f(m.blood_alcohol_last_time),
				f(m.blood_alcohol_start_level);
			f(m.was_should_be_naked_), f(m.was_should_hold_weapons_), f(m.was_should_wear_armor_);
			f(m.effect_kinks_slot), f(m.effect_kinks_nb), f(m.effect_kinks_max), f(m.effect_kinks_idx), f(m.hidden_kinks_slot), f(m.hidden_kinks_nb),
				f(m.known_kinks_slot), f(m.known_kinks_nb);
			if (a_version == 2) {
				MemoriesV2 v;
				f(v.origin_txt), f(v.description_txt), f(v.journal1_txt), f(v.journal2_txt), f(v.capture_mood), f(v.capture_ntimes), f(v.capture_rtimes),
					f(v.capture_ftimes), f(v.capture_location), f(v.capture_occupation), f(v.capture_origin), f(v.capture_type), f(v.capture_txt), f(v.entries);
				f(v.time), f(v.category), f(v.mood), f(v.level), f(v.ntimes), f(v.ncat), f(v.respectful), f(v.flag), f(v.location), f(v.type), f(v.reason), f(v.txt);
			}
		}

		// 'MIND' v4: the arousal state of MindSex (after the v2 fields of the same mind; older records leave the defaults)
		template <class F>
		void FieldsV4(Mind& m, F&& f)
		{
			f(m.arousal_factor_), f(m.is_aroused_for_), f(m.is_enraptured_for_), f(m.block_orgasm), f(m.block_orgasm_player);
		}

		struct Writer
		{
			SKSE::SerializationInterface* s;
			bool                          ok{ true };
			template <class T>
			void operator()(const T& a_value)
			{
				if constexpr (std::is_same_v<T, std::string>) {
					const auto n = static_cast<std::uint32_t>(a_value.size());
					ok = ok && s->WriteRecordData(n) && (n == 0 || s->WriteRecordData(a_value.data(), n));
				} else if constexpr (std::is_same_v<T, Mood>) {
					const auto v = static_cast<std::int8_t>(a_value);
					ok = ok && s->WriteRecordData(v);
				} else if constexpr (requires { std::tuple_size<T>::value; }) {
					for (const auto& x : a_value) {
						(*this)(x);
					}
				} else {
					ok = ok && s->WriteRecordData(a_value);
				}
			}
		};

		struct Reader
		{
			SKSE::SerializationInterface* s;
			bool                          ok{ true };
			template <class T>
			void operator()(T& a_value)
			{
				if (!ok) {
					return;
				}
				if constexpr (std::is_same_v<T, std::string>) {
					std::uint32_t n = 0;
					ok = s->ReadRecordData(n) == sizeof(n) && n < 65536;
					if (ok) {
						a_value.resize(n);
						ok = n == 0 || s->ReadRecordData(a_value.data(), n) == n;
					}
				} else if constexpr (std::is_same_v<T, Mood>) {
					std::int8_t v = 0;
					ok = s->ReadRecordData(v) == sizeof(v);
					a_value = static_cast<Mood>(v);
				} else if constexpr (requires { std::tuple_size<T>::value; }) {
					for (auto& x : a_value) {
						(*this)(x);
					}
				} else {
					ok = s->ReadRecordData(a_value) == sizeof(T);
				}
			}
		};
	}

	void Save(SKSE::SerializationInterface* a_serde)
	{
		if (!a_serde->OpenRecord('MIND', kVersion)) {
			logger::error("mind: could not open the co-save record");
			return;
		}
		const auto count = static_cast<std::uint32_t>(g_minds.size());
		a_serde->WriteRecordData(count);
		Writer w{ a_serde };
		for (auto& [id, mind] : g_minds) {
			w(id);
			Fields(*mind, w, kVersion);
			FieldsV2(*mind, w, kVersion);
			FieldsV4(*mind, w);
		}
		w(Mind::player_GetSkills());  // v2+: the player's slaver skills (DOM_PlayerAlias.actor_mind)
		if (!w.ok) {
			logger::error("mind: the co-save record could not be written completely");
		}
	}

	void Load(SKSE::SerializationInterface* a_serde, std::uint32_t a_version, std::uint32_t)
	{
		g_minds.clear();
		g_clock.clear();
		if (a_version < 1 || a_version > kVersion) {
			logger::warn("mind: co-save record version {} is unknown - skipped", a_version);
			return;
		}
		std::uint32_t count = 0;
		if (a_serde->ReadRecordData(count) != sizeof(count)) {
			return;
		}
		Reader r{ a_serde };
		for (std::uint32_t i = 0; i < count && r.ok; ++i) {
			RE::FormID id = 0;
			r(id);
			auto mind = std::make_unique<Mind>();
			Fields(*mind, r, a_version);
			if (a_version >= 2) {
				FieldsV2(*mind, r, a_version);
			}
			if (a_version >= 4) {
				FieldsV4(*mind, r);
			}
			RE::FormID resolved = 0;
			RE::FormID owner = 0;
			if (!r.ok) {
				break;
			}
			if (!a_serde->ResolveFormID(id, resolved)) {
				continue;  // the NPC is gone (its plugin was removed)
			}
			if (mind->actor_owner && !a_serde->ResolveFormID(mind->actor_owner, owner)) {
				owner = 0;
			}
			mind->actor_owner = owner;
			mind->ref = resolved;
			g_minds[resolved] = std::move(mind);
		}
		if (a_version >= 2 && r.ok) {
			std::array<float, 6> skills{};
			r(skills);
			if (r.ok) {
				Mind::player_SetSkills(skills);
			}
		}
		if (!r.ok) {
			logger::error("mind: the co-save record is damaged - {} mind(s) read", g_minds.size());
		}
		const auto skills = Mind::player_GetSkills();
		logger::info("mind: {} mind(s) loaded (record v{}); player skills enforcer {:.1f} persuader {:.1f} depraver {:.1f} predator {:.1f} slaver {:.1f} "
					 "deceiver {:.1f}",
			g_minds.size(), a_version, skills[0], skills[1], skills[2], skills[3], skills[4], skills[5]);
	}

	void Revert()
	{
		g_minds.clear();
		g_clock.clear();
		Mind::player_Reset();
	}

	// =================================================================================================== clock
	void OnGame() { g_clock.clear(); }

	void OnPostLoad()
	{
		for (auto& [id, mind] : g_minds) {
			if (auto* actor = RE::TESForm::LookupByID<RE::Actor>(id)) {
				mind->akRef = actor;
				mind->relationship_known_ = false;
				// a save made before the hostility fix: lift a captive at -3/-4 to -2
				if (const int rank = mind->GetRelationshipRankPlayer(), floor = CaptiveRelationshipRank(actor, rank); floor != rank) {
					mind->SetRelationshipRankPlayer(floor);
					logger::info("mind: {} {:08X} relationship to the player {} -> {} (a captive is never hostile)", actor->GetName(), id, rank, floor);
				}
				mind->CheckMoodFactions();  // the mood factions as the state says (the Registry re-projects the rest)
			}
		}
	}

	// DOM_Mind.OnUpdate (M 9251) every DOM01.actorUpdateTimer seconds - the alias's own update, which DOM_Actor
	// re-registers (A 1711) - and OnUpdateGameTime (M 9280) every 0.04-0.1 game hours + modesty (A 1745). Driven from
	// the main ticker; nothing re-queues itself.
	void Tick()
	{
		const auto now = std::chrono::steady_clock::now();
		const float gameNow = GetCurrentGameTime();
		std::vector<RE::FormID> gone;
		for (auto& [id, mindPtr] : g_minds) {
			auto* actor = RE::TESForm::LookupByID<RE::Actor>(id);
			// a captive's mind and a recruited slaver's (DOM_Mind sits on DOM01's slaver slots too, M 9251 / 9280; the
			// slave-only parts gate on is_slave inside, as in DoM)
			if (!actor || !(Registry::IsCaptive(actor) || Registry::IsSlaver(actor))) {
				continue;
			}
			if (Forms::IsDeadState(actor)) {
				continue;
			}
			auto& m = *mindPtr;
			m.akRef = actor;
			auto& clock = g_clock[id];
			if (clock.nextUpdate.time_since_epoch().count() == 0 || now >= clock.nextUpdate) {
				const double timer = std::max(1.0, Settings::Num("ActorUpdateTimer"));
				clock.nextUpdate = now + std::chrono::milliseconds(static_cast<long long>(timer * 1000.0));
				m.OnUpdate();
			}
			if (Find(actor) != &m) {
				continue;  // the mind was dropped by its own update
			}
			if (clock.nextGameTime <= 0.0f) {
				clock.nextGameTime = gameNow + (RandomFloat(0.04f, 0.1f) + m.MOD_Modesty() * 0.01f) / 24.0f;
			} else if (gameNow >= clock.nextGameTime) {
				clock.nextGameTime = gameNow + (RandomFloat(0.04f, 0.1f) + m.MOD_Modesty() * 0.01f) / 24.0f;
				m.OnUpdateGameTime();
			}
		}
	}

	// =================================================================================================== public API
	void Install()
	{
		// the tables come from data files other mods may replace: a malformed one must cost its table, not the game
		try {
			LoadTables();
		} catch (const std::exception& e) {
			logger::error("mind: the tables could not be read ({}) - moods and reasons stay empty", e.what());
		}
	}

	void OnCaptured(RE::Actor* a_actor, bool a_newActor, const Personality::Profile& a_profile)
	{
		if (!a_actor || a_actor->IsPlayerRef()) {
			return;  // the player as a slave is not part of this mod
		}
		auto& slot = g_minds[a_actor->GetFormID()];
		slot = std::make_unique<Mind>();
		auto& m = *slot;
		m.ref = a_actor->GetFormID();
		m.akRef = a_actor;
		m.SetDisplayName(a_actor->GetDisplayFullName());
		// the generated part of SetPersonality (Personality::OnCaptured) is handed over as DoM's arrays
		m.AfterAssignProfile(a_profile);
		m.AfterAssign(true, a_newActor, true);
		m.AdoptKinks(a_profile);  // SetPersonality's SetKinks(0): Personality generated the slots and wrote the factions
		g_clock.erase(m.ref);
		// DOM_PlayerAlias.HasCaptured (P 933): the player's predator skill, the slave's kink "being enslaved"
		// (TrainSlavers / TrainSlaves of the others nearby are not ported)
		if (a_newActor) {
			Mind::player_TrainSkill(15, 0.5f);
			auto& player = Mind::PlayerMind();
			player.set_number_of_capturedslaves(player.number_of_capturedslaves() + 1);
			Find(a_actor);
			m.CheckAndRegisterKink(97, 2.0f);
		}
		logger::info("mind: {} {:08X} has a mind - mood {}, training status '{}', MOD_SumAll {:.2f}, submission {:.1f} fear {:.1f} humiliation {:.1f} anger {:.1f} "
					 "resignation {:.1f} respect {:.1f}",
			m.name, m.ref, MoodName(m.mood_), m.training_status_name, m.MOD_SumAll(), m.submission(), m.fear_training(), m.humiliation(), m.anger_training(),
			m.resignation(), m.respect_training());
	}

	void OnInformed(RE::Actor* a_actor)  // DOM_Actor.InformIsCaptured (A 1484), the mind's part
	{
		auto* m = Find(a_actor);
		if (!m) {
			return;
		}
		m->SetObedientTimer(3);
		m->ResetMood();
		const int history = m->Rank("DOMHistoryFaction");
		if (history != 1 && history != 3) {  // never been the player's slave
			m->ApplyPredatorBonusAtCapture();
		}
		logger::info("mind: {} {:08X} informed - mood {}", m->name, m->ref, MoodName(m->mood_));
	}

	void OnReleased(RE::Actor* a_actor, bool a_freed)
	{
		auto* m = Find(a_actor);
		if (!m) {
			return;
		}
		if (!Forms::IsDeadState(a_actor)) {
			m->SetMoodReleased(a_freed);
		}
		m->BeforeClear();
		logger::info("mind: {} {:08X} released ({}) - mood {}, relationship {}", m->name, m->ref, a_freed ? "freed" : "not freed", MoodName(m->mood_),
			m->GetRelationshipRankPlayer());
		g_minds.erase(a_actor->GetFormID());
		g_clock.erase(a_actor->GetFormID());
	}

	void OnRecruited(RE::Actor* a_actor, bool a_newActor, const Personality::Profile& a_profile)
	{
		if (!a_actor || a_actor->IsPlayerRef()) {
			return;
		}
		auto& slot = g_minds[a_actor->GetFormID()];
		slot = std::make_unique<Mind>();
		auto& m = *slot;
		m.ref = a_actor->GetFormID();
		m.akRef = a_actor;
		m.SetDisplayName(a_actor->GetDisplayFullName());  // SM 389 akMind.SetDisplayName
		m.AfterAssignProfile(a_profile);
		m.AfterAssign(false, a_newActor, true);  // SM 390: slave = no, the player's = yes
		m.AdoptKinks(a_profile);                 // SetPersonality's SetKinks(0)
		g_clock.erase(m.ref);
		// DOM_PlayerAlias.HasCaptured (the predator skill) belongs to a capture, not a recruit (SM 323 HasRecruited)
		logger::info("mind: {} {:08X} has a slaver's mind - mood {}, slaver status '{}', personality {}, should fight for the player {}", m.name, m.ref,
			MoodName(m.mood_), m.slaver_status_name, m.GetPersonalityType(), m.should_fight_for_player());
	}

	void OnSlaverReleased(RE::Actor* a_actor, bool a_moodReleased)
	{
		auto* m = Find(a_actor);
		if (!m) {
			return;
		}
		if (Forms::IsDeadState(a_actor)) {
			Forget(a_actor);  // as a dead captive's (Captivity::Release): the body keeps its game state
			return;
		}
		if (a_moodReleased) {
			// A 1308-1336: the mood a dismissed slaver leaves with (relationship to the player by mood).
			// DoM bug, fixed: ReleaseOrDelete passes is_freed = true by default, so DOMThugRelease marked a dismissed slaver
			// a freed slave (is_freed_slave) and BeforeClear wrote DOMHistoryFaction 2 / DOMActorFamilyHistory 5 ("freed
			// by the player") instead of the slaver's 3 / 4 (M 1266). A slaver is no freed slave here.
			m->SetMoodReleased(false);
		}
		m->BeforeClear();  // M 1234 (DoClear, SM 441)
		logger::info("mind: {} {:08X} is no longer a slaver - mood {}, relationship {}, DOMHistoryFaction {}", m->name, m->ref, MoodName(m->mood_),
			m->GetRelationshipRankPlayer(), m->Rank("DOMHistoryFaction"));
		g_minds.erase(a_actor->GetFormID());
		g_clock.erase(a_actor->GetFormID());
	}

	void Forget(RE::Actor* a_actor)
	{
		if (a_actor && g_minds.erase(a_actor->GetFormID()) > 0) {
			g_clock.erase(a_actor->GetFormID());
			logger::info("mind: {:08X} died - its mind is dropped", a_actor->GetFormID());
		}
	}

	bool Has(RE::Actor* a_actor) { return Find(a_actor) != nullptr; }

	bool WillObey(RE::Actor* a_actor, int a_reason, int a_ifacet, int a_itraining, float a_strength, bool a_doMsg, bool a_chooseNot)
	{
		auto* m = Find(a_actor);
		if (!m) {
			return true;  // not a captive with a mind: nobody to refuse
		}
		const bool obeys = m->WillObey(a_reason, a_ifacet, a_itraining, a_strength, a_doMsg, a_chooseNot);
		logger::info("mind: {} {:08X} WillObey(reason {}, facet {}, training {}, strength {:.2f}) in mood {} -> {}", m->name, m->ref, a_reason, a_ifacet,
			a_itraining, a_strength, MoodName(m->mood_), obeys ? "obeys" : "refuses");
		return obeys;
	}

	bool AcceptsNakedOrder(RE::Actor* a_actor)  // A 17967-17976
	{
		auto* m = Find(a_actor);
		if (!m) {
			return true;
		}
		bool broken;
		if (m->WillObey(2, -15, 2, 1.0f, false)) {  // no message
			broken = true;
		} else if (RandomFloat() < m->MOD_Naivety() || RandomFloat() * 100.0f < m->humiliation()) {
			broken = true;
		} else {
			broken = false;
		}
		logger::info("mind: {} {:08X} naked order in mood {} -> {}", m->name, m->ref, MoodName(m->mood_), broken ? "obeys" : "refuses");
		return broken;
	}

	void RefusesNakedOrder(RE::Actor* a_actor, bool a_wasNaked)  // A 17979-17990 (ChooseAnswerNo is dialogue-side)
	{
		auto* m = Find(a_actor);
		if (!m) {
			return;
		}
		if (!a_wasNaked) {
			m->SetNextPunishmentReasonForceMessage(2, " does not want to go around naked");  // "covering self"
		} else {
			m->SetNextPunishmentReasonForceMessage(17, " " + m->actorBeVerb + " already naked and doesn't like it");  // "didnt listen"
		}
		m->MakeAngryFor(10.0f);
	}

	bool StartUndressing(RE::Actor* a_actor, RE::Actor* a_abuser)
	{
		auto* m = Find(a_actor);
		return !m || m->StartUndressingImpl(a_abuser);
	}

	void StartUndressingForced(RE::Actor* a_actor, RE::Actor* a_abuser)
	{
		if (auto* m = Find(a_actor)) {
			m->StartUndressingForcedImpl(a_abuser);
		}
	}

	bool TryWearClothes(RE::Actor* a_actor)
	{
		auto* m = Find(a_actor);
		return m && m->TryWearClothes();
	}

	void SetNextPunishmentReasonForceMessage(RE::Actor* a_actor, int a_reason, const std::string& a_message)
	{
		if (auto* m = Find(a_actor)) {
			m->SetNextPunishmentReasonForceMessage(a_reason, a_message);
		}
	}

	std::string MoodName(RE::Actor* a_actor)
	{
		auto* m = Find(a_actor);
		return m ? MoodName(m->mood_) : std::string{};
	}

	std::string TrainingStatusName(RE::Actor* a_actor)
	{
		auto* m = Find(a_actor);
		return m ? m->GetTrainingStatusName() : std::string{};
	}
}
