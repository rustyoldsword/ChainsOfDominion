#include "ActorInternal.h"
#include "RestInternal.h"

#include "DiaryState.h"
#include "Personality.h"
#include "PersonalityData.h"
#include "Settings.h"
#include "Vm.h"

// DOM_Generator's personality files and memories (G <line>): WriteActorJSON / WriteJSON (5728 / 5937), ReadActorJSON /
// ReadJSON (5826 / 6099), SetMemories (6124), GetJournal1 / GetJournal2 (5896 / 5914), Restore_Persona of an NPC (9085),
// and DOM_Actor.hsh_home_cell (A 1916, the Home Sweet Home portable cell a captive was given). The files are DoM's own
// per-NPC JSON files, Data\SKSE\Plugins\StorageUtilData\Diary Of Mine\<player>\<id>_<name>.json, written through the
// game's file system (so a mod manager's virtual file system puts them where it puts PapyrusUtil's) and read
// type-tolerantly (a value of the wrong type is the default; nothing throws).
namespace CoD::Rest::Detail
{
	namespace
	{
		namespace pd = CoD::Personality::Data;
		namespace dd = CoD::Diary::detail;

		std::string Name(RE::Actor* a_actor)  // GetDisplayName, the base's name when it is ""
		{
			if (!a_actor) {
				return {};
			}
			std::string name = a_actor->GetDisplayFullName() ? a_actor->GetDisplayFullName() : "";
			if (name.empty()) {
				if (auto* base = a_actor->GetActorBase(); base && base->GetName()) {
					name = base->GetName();
				}
			}
			return name;
		}

		std::string Hex(std::int32_t a_value) { return std::format("{:08x}", static_cast<std::uint32_t>(a_value)); }  // DOM_Util.ConvertIDToHex

		std::string PluginOf(const RE::TESForm* a_form)  // DOM_Generator.GetPluginName
		{
			const auto* file = a_form ? a_form->GetFile(0) : nullptr;
			return file ? std::string(file->GetFilename()) : std::string{};
		}

		// G 5745-5755 / 5953-5963: the file this port writes (DoM's own naming, the player's folder)
		std::string FileFor(RE::Actor* a_actor, bool a_npc)
		{
			auto*       base = a_actor->GetActorBase();
			const char* player = Player() ? Player()->GetDisplayFullName() : nullptr;
			const auto  id = Hex(Personality::GetLocalFormID(base));
			if (player && *player) {
				return std::string("Diary Of Mine/") + player + "/" + id + "_" + Name(a_actor) + ".json";
			}
			return std::string(a_npc ? "Diary Of Mine/NPC/" : "Diary Of Mine/") + id + "_" + Name(a_actor) + ".json";
		}

		std::string Trimmed(std::string a_text)
		{
			const auto b = a_text.find_first_not_of(' ');
			const auto e = a_text.find_last_not_of(' ');
			return b == std::string::npos ? std::string{} : a_text.substr(b, e - b + 1);
		}

		// G 5866 GetDescription / 5877 GetJournal of a captive: the memory's texts, from the file (or DoM's default) once
		std::string Description(dd::Who& a_who)
		{
			if (!a_who.mem) {
				return Personality::ActorJournal(a_who.actor, true);
			}
			if (a_who.mem->description_txt.empty()) {
				a_who.mem->description_txt = Personality::ActorJournal(a_who.actor, true);
			}
			return a_who.mem->description_txt;
		}

		std::string Journal(dd::Who& a_who)
		{
			if (!a_who.mem) {
				return Personality::ActorJournal(a_who.actor, false);
			}
			const auto one = dd::Journal1(a_who);
			const auto two = Trimmed(dd::Journal2(a_who));
			return two.empty() ? one : one.empty() ? two : one + " " + two;
		}

		int VirginRank(RE::Actor* a_actor, int a_index)  // DOMListVirginFactions order: vaginal, gangbang, anal, oral, same
		{
			static constexpr const char* factions[] = { "DOMVirginVaginal", "DOMVirginGangbang", "DOMVirginAnal", "DOMVirginOral", "DOMVirginSame" };
			return a_index >= 0 && a_index < 5 ? std::max(0, Registry::Rank(a_actor, factions[a_index])) : 0;
		}

		// G 5691 SetJSONDateValueFromFaction
		void DateFromFactions(pd::Writer& w, RE::Actor* a_actor, const char* a_key, const char* a_days, const char* a_months, const char* a_years)
		{
			if (!Registry::In(a_actor, a_days)) {
				return;
			}
			// DoM bug, fixed: the months and the years were added as days (G 5697-5700); they count 30 and 360 days, the
			// units the mind reads them in (DOM_Util.GetFactionRankDate, MindCore.cpp)
			float days = static_cast<float>(Registry::Rank(a_actor, a_days));
			if (Registry::In(a_actor, a_months)) {
				days += static_cast<float>(Registry::Rank(a_actor, a_months)) * 30.0f;
			}
			if (Registry::In(a_actor, a_years)) {
				days += static_cast<float>(Registry::Rank(a_actor, a_years)) * 360.0f;
			}
			w.Float(a_key, days);
		}

		void Identity(pd::Writer& w, RE::Actor* a_actor, const std::string& a_fullname)
		{
			auto* base = a_actor->GetActorBase();
			w.String("fullname", a_fullname);
			w.String("basename", base && base->GetName() ? base->GetName() : "");
			w.String("id", "0x" + Hex(Personality::GetLocalFormID(base)));
			w.String("pluginname", PluginOf(base));
			w.Int("gender", base ? static_cast<std::int32_t>(base->GetSex()) : 0);
		}

		// G 5728 WriteActorJSON for an actor that is not a captive: what the factions hold
		void WriteNpc(RE::Actor* a_actor)
		{
			const auto  file = FileFor(a_actor, true);
			const auto& t = pd::Get();
			pd::Writer  w(file);
			Identity(w, a_actor, Name(a_actor));
			w.String("description", Personality::ActorJournal(a_actor, true));
			w.String("journal", Personality::ActorJournal(a_actor, false));
			const auto traits = Personality::Ensure(a_actor);  // GetNPCTraits
			for (std::size_t i = 0; i < t.traitNames.size() && i < traits.size(); ++i) {
				w.Float(t.traitNames[i], traits[i]);
			}
			w.Int("playerrelationship", RelationshipRank(a_actor, Player()));
			const int m = static_cast<int>(t.trainingNames.size()) - 2;
			for (int i = 0; i < m && i < 28; ++i) {
				const char* faction = TrainingFactionName(i);
				if (Registry::In(a_actor, faction)) {  // SetJSONFloatValueFromFaction: only a faction she is in
					w.Float(t.trainingNames[static_cast<std::size_t>(i)], static_cast<float>(Registry::Rank(a_actor, faction)));
				}
			}
			DateFromFactions(w, a_actor, "trauma", "DOMTraumaInDays", "DOMTraumaInMonths", "DOMTraumaInYears");
			DateFromFactions(w, a_actor, "enslaved", "DOMEnslavedInDays", "DOMEnslavedInMonths", "DOMEnslavedInYears");
			for (std::size_t i = 0; i < t.virginNames.size() && i < t.virginStatus.size() && i < 5; ++i) {
				const int v = VirginRank(a_actor, static_cast<int>(i));
				w.Int(t.virginNames[i], v == 4 ? 0 : 1);
				w.Int(t.virginStatus[i], v);
			}
			static constexpr const char* counters[] = { "DOMNbPain", "DOMNbToldoff", "DOMNbPraise", "DOMNbComfort", "DOMNbInsult", "DOMNbFlatter", "DOMNbThreat",
				"DOMNbPromise", "DOMNbBondage", "DOMNbShame", "DOMNbDrug", "DOMNbRape", "DOMNbSex", "DOMNbSexForMoney", "DOMNbSexWithOthers", "DOMNbOrgasm",
				"DOMNbSexualExperiences", "DOMNbKinkTrigger", "DOMNbChatFeelings", "DOMNbChatPersonality", "DOMNbShock", "DOMNbBroken", "DOMNbBrainwashed",
				"DOMNbTrainee", "DOMNbTrainer", "DOMNbRecruitedSlavers", "DOMNbWhoredSlaves", "DOMNbRansomedSlaves", "DOMNbCapturedSlaves", "DOMNbBrokenSlaves",
				"DOMNbRapedSlaves", "DOMNbSoldSlaves", "DOMNbPlayerFling", "DOMNbPlayerChat", "DOMNbBoughtSlaves" };
			for (std::size_t i = 0; i < t.counterNames.size() && i < std::size(counters); ++i) {
				if (Registry::In(a_actor, counters[i])) {  // SetJSONIntValueFromFaction
					w.Int(t.counterNames[i], Registry::Rank(a_actor, counters[i]));
				}
			}
			const bool ok = w.Save();
			logger::info("persona: {} {:08X} (not a captive) {} {}", Name(a_actor), a_actor->GetFormID(), ok ? "written to" : "could NOT be written to", file);
		}

		// G 5937 WriteJSON: a captive's mind, kinks and memories
		void WriteCaptive(RE::Actor* a_actor, Mind::Mind& m)
		{
			const auto  file = FileFor(a_actor, false);
			const auto& t = pd::Get();
			auto        who = dd::Find(a_actor, true);
			pd::Writer  w(file);
			Identity(w, a_actor, m.getName());
			w.String("fulltitle", m.getTitle());
			w.String("fullgender", m.actorSex == 0 ? "male" : m.actorSex == 1 ? "female" : m.actorSex == 2 ? "futa" : "male");  // GetGenderByString
			for (std::size_t i = 0; i < t.traitNames.size() && i < m.HEXACO_Traits.size(); ++i) {
				w.Float(t.traitNames[i], m.HEXACO_Traits[i]);
				w.Float("base_" + t.traitNames[i], m.HEXACO_Base[i]);
			}
			for (std::size_t i = 0; i < m.hidden_kinks_slot.size(); ++i) {
				if (m.hidden_kinks_slot[i] > 0) {
					w.String("hiddenkink" + std::to_string(i), pd::KinkNameByIndex(m.hidden_kinks_slot[i], m.actorSex));
				}
			}
			for (std::size_t i = 0; i < m.known_kinks_slot.size(); ++i) {
				if (m.known_kinks_slot[i] > 0) {
					w.String("knownkink" + std::to_string(i), pd::KinkNameByIndex(m.known_kinks_slot[i], m.actorSex));
				}
			}
			w.Int("playerrelationship", RelationshipRank(a_actor, Player()));
			const std::size_t n = t.trainingNames.size() >= 2 ? t.trainingNames.size() - 2 : 0;
			for (std::size_t i = 0; i < n && i < m.TRAINING_Stats.size(); ++i) {
				w.Float(t.trainingNames[i], m.TRAINING_Stats[i]);
			}
			w.Float("trauma", m.timer_for_broken());
			w.Float("enslaved", m.timer_for_enslaved());
			for (std::size_t i = 0; i < t.virginNames.size() && i < t.virginStatus.size() && i < m.TRAINING_Virginity.size(); ++i) {
				w.Int(t.virginNames[i], m.TRAINING_Virginity[i] == 4 ? 0 : 1);
				w.Int(t.virginStatus[i], m.TRAINING_Virginity[i]);
			}
			for (std::size_t i = 0; i < t.counterNames.size() && i < m.TRAINING_Counter.size(); ++i) {
				w.Int(t.counterNames[i], m.TRAINING_Counter[i]);
			}
			w.String("description", Description(who));
			w.String("journal", Journal(who));
			int written = 0;
			if (auto* mem = who.mem) {
				w.String("memory_origin_txt", mem->origin_txt);
				w.Float("memory_capture_time", mem->capture_time);
				w.Int("memory_capture_mood", mem->capture_mood);
				w.Int("memory_capture_ntimes", mem->capture_ntimes);
				w.Int("memory_capture_rtimes", mem->capture_rtimes);
				w.Int("memory_capture_ftimes", mem->capture_ftimes);
				w.String("memory_capture_location", mem->capture_location);
				w.String("memory_capture_occupation", mem->capture_occupation);
				w.String("memory_capture_origin", mem->capture_origin);
				w.String("memory_capture_type", mem->capture_type);
				w.String("memory_capture_txt", mem->capture_txt);
				for (std::size_t i = 0; i < mem->entries.size() && i < dd::kMaxEntries; ++i) {
					const auto text = dd::EntryText(who, static_cast<int>(i));  // composed now when it was not yet
					const auto& e = mem->entries[i];
					const auto  k = std::to_string(i);
					w.Float("memory_abuse_time" + k, e.time);
					w.Int("memory_abuse_category" + k, e.cat);
					w.Int("memory_abuse_mood" + k, e.mood);
					w.Int("memory_abuse_level" + k, e.level);
					w.Int("memory_abuse_ntimes" + k, e.ntimes);
					w.Int("memory_abuse_respectful" + k, e.respectful ? 1 : 0);
					w.Int("memory_abuse_flag" + k, e.flag ? 1 : 0);
					w.String("memory_abuse_location" + k, e.loc);
					w.String("memory_abuse_type" + k, e.type);
					w.String("memory_abuse_reason" + k, e.reason);
					w.String("memory_abuse_txt" + k, text);
					++written;
				}
			}
			const bool ok = w.Save();
			logger::info("persona: {} {:08X} {} {} ({} memories)", Name(a_actor), a_actor->GetFormID(), ok ? "written to" : "could NOT be written to", file, written);
		}

		bool ReadsFor(RE::Actor* a_actor)  // readJSONForUniques / readJSONForSpawned
		{
			auto*      base = a_actor ? a_actor->GetActorBase() : nullptr;
			const bool unique = base && base->IsUnique();
			// DoM bug, fixed: SetMemories tested "is_unique && !readJSONForSpawned" for the second case (G 6135), so the
			// spawned setting was never read and a unique NPC was refused by it; the spawned (not unique) ones are meant
			return unique ? Settings::Bool("ReadJSONForUniques") : Settings::Bool("ReadJSONForSpawned");
		}

		// G 6124 SetMemories: the memories of the actor's file go into her memory (the diary's store)
		void SetMemories(RE::Actor* a_actor, bool a_captive)
		{
			if (!a_actor || !(a_captive || Mind::Find(a_actor)) || !Settings::Bool("ReadJSONMemoriesToggle") || !ReadsFor(a_actor)) {
				return;
			}
			const auto file = Personality::ActorJsonFile(a_actor);
			const auto doc = file.empty() ? nullptr : pd::Open(file);
			if (!doc) {
				return;
			}
			auto who = dd::Find(a_actor, true);
			if (!who.mem) {
				return;
			}
			auto& mem = *who.mem;
			Description(who);
			dd::Journal1(who);
			dd::Journal2(who);
			if (const float time = pd::AnyFloat(doc, "memory_capture_time", 0.0f); time != 0.0f) {
				mem.capture_time = time;
				mem.capture_mood = pd::AnyInt(doc, "memory_capture_mood", 0);
				mem.capture_ntimes = pd::AnyInt(doc, "memory_capture_ntimes", 1);
				mem.capture_rtimes = pd::AnyInt(doc, "memory_capture_rtimes", 0);
				mem.capture_ftimes = pd::AnyInt(doc, "memory_capture_ftimes", 0);
				mem.capture_location = pd::String(doc, "memory_capture_location", "");
				mem.capture_occupation = pd::String(doc, "memory_capture_occupation", "");
				mem.capture_origin = pd::String(doc, "memory_capture_origin", "");
				mem.capture_type = pd::String(doc, "memory_capture_type", "");
				mem.capture_txt = pd::String(doc, "memory_capture_txt", "");
				mem.origin_txt = pd::String(doc, "memory_origin_txt", "");
			}
			std::vector<dd::Entry> entries;
			for (int i = 0; i < dd::kMaxEntries; ++i) {
				const auto  k = std::to_string(i);
				const float time = pd::AnyFloat(doc, "memory_abuse_time" + k, 0.0f);
				if (time == 0.0f) {
					continue;
				}
				dd::Entry e;
				e.time = time;
				e.cat = std::clamp(pd::AnyInt(doc, "memory_abuse_category" + k, 1), 0, dd::kMaxEntries - 1);
				e.mood = pd::AnyInt(doc, "memory_abuse_mood" + k, 0);
				e.level = pd::AnyInt(doc, "memory_abuse_level" + k, 0);
				e.ntimes = pd::AnyInt(doc, "memory_abuse_ntimes" + k, 1);
				e.respectful = pd::AnyInt(doc, "memory_abuse_respectful" + k, 0) > 0;
				e.flag = pd::AnyInt(doc, "memory_abuse_flag" + k, 0) > 0;
				e.loc = pd::String(doc, "memory_abuse_location" + k, "");
				e.type = pd::String(doc, "memory_abuse_type" + k, "");
				e.reason = pd::String(doc, "memory_abuse_reason" + k, "");
				e.txt = pd::String(doc, "memory_abuse_txt" + k, "");
				entries.push_back(std::move(e));
			}
			if (!entries.empty()) {  // memory_entries = ktot (G 6185): the file's memories replace hers
				mem.entries = std::move(entries);
				mem.ncat.fill(0);
				for (const auto& e : mem.entries) {
					mem.ncat[static_cast<std::size_t>(e.cat)] += 1;
				}
			}
			logger::info("persona: {} {:08X} memories read from {} ({} memories)", Name(a_actor), a_actor->GetFormID(), file, mem.entries.size());
		}

		// G 6099 ReadJSON: a captive takes the file's personality, training, virginity, kinks and memories again
		void ReadCaptive(RE::Actor* a_actor, Mind::Mind& m)
		{
			m.RestorePersonality();
			// GetTrainingStatsForcedRead (6771): the file's values (the larger of faction and file, as GetTrainingFloat) go
			// to the factions, the mind takes them from there
			Personality::ReadTrainingFromJson(a_actor);
			m.LoadTrainingFromFactions();
			m.RestoreVirginity();
			m.RestoreHiddenKinks();
			SetMemories(a_actor, true);
			m.CheckMood();
			m.CheckFactions();
			logger::info("persona: {} {:08X} read again from {}", Name(a_actor), a_actor->GetFormID(), Personality::ActorJsonFile(a_actor));
		}

		void WriteAny(RE::Actor* a_actor)  // G 5728 WriteActorJSON
		{
			if (!a_actor) {
				return;
			}
			if (auto* m = Mind::Find(a_actor)) {
				WriteCaptive(a_actor, *m);
			} else {
				WriteNpc(a_actor);
			}
		}

		void ReadAny(RE::Actor* a_actor)  // G 5826 ReadActorJSON
		{
			if (!a_actor) {
				return;
			}
			if (auto* m = Mind::Find(a_actor)) {
				ReadCaptive(a_actor, *m);
				return;
			}
			Personality::ReadPersonalityFromFile(a_actor);
			logger::info("persona: {} {:08X} (not a captive) read from {}", Name(a_actor), a_actor->GetFormID(), Personality::ActorJsonFile(a_actor));
		}

		// --- DOM_Actor.hsh_home_cell (A 1916): the ReferenceAlias of Home Sweet Home's portable cell ----------------------
		struct Home
		{
			RE::FormID    quest{ 0 };
			std::uint32_t alias{ 0 };
		};
		std::unordered_map<RE::FormID, Home> g_home;

		RE::BGSRefAlias* AliasOf(const Home& a_home)
		{
			auto* quest = RE::TESForm::LookupByID<RE::TESQuest>(a_home.quest);
			if (!quest) {
				return nullptr;
			}
			for (auto* base : quest->aliases) {
				if (base && base->aliasID == a_home.alias && base->GetVMTypeID() == RE::BGSRefAlias::VMTYPEID) {
					return static_cast<RE::BGSRefAlias*>(base);
				}
			}
			return nullptr;
		}

		bool IsScript(const RE::BSTSmartPointer<RE::BSScript::Object>& a_object, std::string_view a_class)
		{
			for (auto* type = a_object ? a_object->GetTypeInfo() : nullptr; type; type = type->GetParent()) {
				if (pd::Same(type->GetName(), a_class)) {
					return true;
				}
			}
			return false;
		}

		bool HasFunction(const RE::BSTSmartPointer<RE::BSScript::Object>& a_object, const char* a_fn)
		{
			for (auto* type = a_object ? a_object->GetTypeInfo() : nullptr; type; type = type->GetParent()) {
				auto* it = type->GetMemberFuncIter();
				for (std::uint32_t i = 0; it && i < type->GetNumMemberFuncs(); ++i) {
					if (it[i].func && _stricmp(it[i].func->GetName().c_str(), a_fn) == 0) {
						return true;
					}
				}
			}
			return false;
		}

		// A 1926-1934: "<name> home was <cell>" / "camp was" through the HSH script on the alias (soft: only when it is one)
		void TellHome(RE::Actor* a_actor, RE::BSTSmartPointer<RE::BSScript::Object> a_cell)
		{
			auto* vm = Vm::Get();
			if (!vm || !IsScript(a_cell, "phhshPortableCellScript")) {
				return;
			}
			// Deviation: Home Sweet Home NG's phhshPortableCellScript (HSH 1.33b) has no GetNameCellRef / IsInDoorCell;
			// DoM's call was a Papyrus error there. No line is shown then (the alias and DOMActorHasHSHCell are kept).
			if (!HasFunction(a_cell, "GetNameCellRef") || !HasFunction(a_cell, "IsInDoorCell")) {
				logger::info("persona: {:08X} - her HSH cell script has no GetNameCellRef / IsInDoorCell: no \"home was\" line", a_actor->GetFormID());
				return;
			}
			const auto id = a_actor->GetFormID();
			auto       then = Vm::OnResult([id, a_cell](RE::BSScript::Variable a_name) {
                const std::string name = a_name.IsString() ? std::string(a_name.GetString()) : std::string{};
                auto*             vm2 = Vm::Get();
                if (!vm2) {
                    return;
                }
                auto cell = a_cell;
                auto door = Vm::OnResult([id, name](RE::BSScript::Variable a_door) {
                    const bool inDoor = a_door.IsBool() && a_door.GetBool();
                    SKSE::GetTaskInterface()->AddTask([id, name, inDoor] {  // the answer arrives on the VM thread
                        auto* a = RE::TESForm::LookupByID<RE::Actor>(id);
                        if (a && g_home.contains(id)) {
                            ActorAlias::Notify(a, ActorAlias::ActorName(a) + (inDoor ? " home was " : " camp was ") + name);
                        }
                    });
                });
                vm2->DispatchMethodCall(cell, "IsInDoorCell", RE::MakeFunctionArguments(), door);
			});
			vm->DispatchMethodCall(a_cell, "GetNameCellRef", RE::MakeFunctionArguments(), then);
		}

		constexpr std::uint32_t kHomeRecord = 'RHSH';
		constexpr std::uint32_t kHomeVersion = 1;
	}

	void OnGamePersona() {}

	void SaveHome(SKSE::SerializationInterface* a_serde)
	{
		std::erase_if(g_home, [](const auto& a_entry) { return !ActorAlias::IsCaptive(RE::TESForm::LookupByID<RE::Actor>(a_entry.first)); });
		if (!a_serde->OpenRecord(kHomeRecord, kHomeVersion)) {
			logger::error("persona: co-save record RHSH could not be opened");
			return;
		}
		const auto n = static_cast<std::uint32_t>(g_home.size());
		a_serde->WriteRecordData(n);
		for (const auto& [actor, home] : g_home) {
			a_serde->WriteRecordData(actor);
			a_serde->WriteRecordData(home.quest);
			a_serde->WriteRecordData(home.alias);
		}
	}

	void LoadHome(SKSE::SerializationInterface* a_serde, std::uint32_t a_version)
	{
		g_home.clear();
		if (a_version != kHomeVersion) {
			logger::warn("persona: co-save record RHSH version {} unknown (this build writes {}) - skipped", a_version, kHomeVersion);
			return;
		}
		std::uint32_t n = 0;
		if (!a_serde->ReadRecordData(n) || n > 4096) {
			return;
		}
		for (std::uint32_t i = 0; i < n; ++i) {
			RE::FormID    actor = 0, quest = 0;
			std::uint32_t alias = 0;
			if (!a_serde->ReadRecordData(actor) || !a_serde->ReadRecordData(quest) || !a_serde->ReadRecordData(alias)) {
				logger::warn("persona: co-save record RHSH truncated");
				return;
			}
			RE::FormID nowActor = 0, nowQuest = 0;
			if (a_serde->ResolveFormID(actor, nowActor) && a_serde->ResolveFormID(quest, nowQuest)) {
				g_home[nowActor] = { nowQuest, alias };
			}
		}
	}

	void RevertHome() { g_home.clear(); }

	void DefinePersona()
	{
		const auto G = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Generator", a_fn, std::move(a_handler)); };
		G("WriteActorJSON", [](C& c) { WriteAny(c.Arg<RE::Actor*>(0)); });  // DOMMagicPersonaWrite
		G("ReadActorJSON", [](C& c) { ReadAny(c.Arg<RE::Actor*>(0)); });    // DOMMagicPersonaRead, the MCM
		G("WriteJSON", [](C& c) {
			auto* a = ScriptActor(c, 0);
			if (auto* m = Mind::Find(a)) {
				WriteCaptive(a, *m);
			}
		});
		G("ReadJSON", [](C& c) {
			auto* a = ScriptActor(c, 0);
			if (auto* m = Mind::Find(a)) {
				ReadCaptive(a, *m);
			}
		});
		G("SetMemories", [](C& c) { SetMemories(ScriptActor(c, 0), false); });  // the DOM_Mind argument: its captive
		for (auto [fn, second] : { std::pair{ "GetJournal1", false }, std::pair{ "GetJournal2", true } }) {
			G(fn, [second](C& c) {
				auto* a = ScriptActor(c, 0);
				if (!a) {
					c.Return(std::string{});
					return;
				}
				// DoM bug, fixed: GetJournal1 / 2 read akMind.akRef after testing akMind != None (G 5902 / 5920): a None mind
				// stopped the script; an actor without a memory gets her file's (or DoM's default) journal split here
				auto who = dd::Find(a, Mind::Find(a) != nullptr);
				if (!who.mem) {
					c.Return(second ? std::string(" ") : Personality::ActorJournal(a, false));
					return;
				}
				c.Return(second ? dd::Journal2(who) : dd::Journal1(who));
			});
		}
		G("Restore_Persona", [](C& c) {  // G 9085 (DOMMagicPersonaRestore: a captive has her mind restored, A 17675)
			auto* a = c.Arg<RE::Actor*>(0);
			if (!a) {
				return;
			}
			if (auto* m = Mind::Find(a)) {
				m->RestorePersonality();
				m->SendNotificationAbuse(ActorAlias::ActorName(a) + "'s eyes blink for a short while");
				return;
			}
			Personality::RestorePersonaNpc(a);
			CoD::Notify(Name(a) + "'s eyes blink for a short while");
		});

		Shim::On("DOM_Actor", "get:hsh_home_cell", [](C& c) {
			auto*      a = c.SelfActor();
			const auto it = a ? g_home.find(a->GetFormID()) : g_home.end();
			c.Return(it != g_home.end() && ActorAlias::IsCaptive(a) ? AliasOf(it->second) : static_cast<RE::BGSRefAlias*>(nullptr));
		});
		Shim::On("DOM_Actor", "set:hsh_home_cell", [](C& c) {
			auto* a = c.SelfActor();
			if (!a || !ActorAlias::IsCaptive(a)) {
				return;
			}
			auto* alias = c.Arg<RE::BGSRefAlias*>(0);
			auto* quest = alias ? alias->owningQuest : nullptr;
			if (!alias || !quest) {
				g_home.erase(a->GetFormID());
				Registry::Remove(a, "DOMActorHasHSHCell");
				return;
			}
			g_home[a->GetFormID()] = { quest->GetFormID(), alias->aliasID };
			Registry::SetRank(a, "DOMActorHasHSHCell", 1);
			logger::info("persona: {} {:08X} has a Home Sweet Home cell (alias {} of {:08X})", Name(a), a->GetFormID(), alias->aliasID, quest->GetFormID());
			TellHome(a, c.ArgVar(0).GetObject());
		});
	}
}

namespace CoD::Rest
{
	void ReadMemories(RE::Actor* a_actor) { Detail::SetMemories(a_actor, true); }
	void LoadHome(SKSE::SerializationInterface* a_serde, std::uint32_t a_version, std::uint32_t) { Detail::LoadHome(a_serde, a_version); }
	void ForgetHome(RE::Actor* a_actor)
	{
		if (a_actor) {
			Detail::g_home.erase(a_actor->GetFormID());
		}
	}
}
