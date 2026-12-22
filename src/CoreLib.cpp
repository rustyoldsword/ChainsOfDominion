#include "CoreLib.h"
#include "CoreLibDetail.h"

#include "ActorInternal.h"
#include "Captivity.h"
#include "Forms.h"
#include "Interactions.h"
#include "MindState.h"
#include "Pah.h"
#include "Personality.h"
#include "PersonalityData.h"
#include "Registry.h"
#include "Settings.h"
#include "Sex.h"
#include "Vm.h"

#include <nlohmann/json.hpp>

// Diary of Mine 8.5.6f DOM_Core.psc, the functions that start before line 7555 (C <line> in every comment), minus the
// family checks (CoreFamily.cpp) and the info / message builders (CoreInfo.cpp). DoM's own bugs are fixed where found
// ("DoM bug, fixed"); every other difference is a "Deviation". Main thread only.
namespace CoD::Mind
{
	int ReasonIndexByKey(int a_table, std::string_view a_key);  // Mind.cpp: PunishmentReasons 0 / PraisingReasons 1 / KinkReasons 2
}

namespace CoD::CoreLib
{
	using MindT = Mind::Mind;

	// ===================================================================================================== detail
	namespace detail
	{
		RE::Actor* Player() { return RE::PlayerCharacter::GetSingleton(); }

		RE::TESFaction* Fac(std::string_view a_editorID) { return Forms::Get<RE::TESFaction>(a_editorID); }

		bool Loaded(std::string_view a_plugin)
		{
			auto* data = RE::TESDataHandler::GetSingleton();
			return data && data->LookupModByName(a_plugin) != nullptr;
		}

		RE::TESForm* FromFile(RE::FormID a_local, std::string_view a_plugin)
		{
			auto* data = RE::TESDataHandler::GetSingleton();
			return data && Loaded(a_plugin) ? data->LookupForm(a_local, a_plugin) : nullptr;
		}

		RE::Actor* ScriptActor(C& a_call, std::size_t a_index)
		{
			auto& var = a_call.ArgVar(a_index);
			if (!var.IsObject()) {
				return nullptr;
			}
			auto  object = var.GetObject();
			auto* policy = a_call.vm.GetObjectHandlePolicy();
			if (!object || !policy) {
				return nullptr;
			}
			auto* alias = static_cast<RE::BGSRefAlias*>(policy->GetObjectForHandle(RE::BGSRefAlias::VMTYPEID, object->GetHandle()));
			return alias ? alias->GetActorReference() : nullptr;
		}

		Mind::Mind* MindOf(RE::Actor* a_actor) { return a_actor && Registry::IsCaptive(a_actor) ? Mind::Find(a_actor) : nullptr; }

		int ActorSex(RE::Actor* a_actor)
		{
			if (auto* m = MindOf(a_actor)) {
				return m->actorSex;
			}
			const auto* base = a_actor ? a_actor->GetActorBase() : nullptr;
			return base && base->GetSex() == RE::SEX::kFemale ? 1 : 0;
		}

		std::string Name(RE::Actor* a_actor)
		{
			const char* name = a_actor ? a_actor->GetDisplayFullName() : nullptr;
			return name ? name : "";
		}

		bool HasKw(RE::Actor* a_actor, std::string_view a_property)
		{
			auto* kw = Prop<RE::BGSKeyword>(a_property);
			return a_actor && kw && a_actor->HasKeyword(kw);
		}

		// --- other mods' slave factions, looked up softly as DoM did (Initialize / OnPlayerLoadInit) -------------
		struct Soft
		{
			RE::TESFaction* pahSlave{ nullptr };
			RE::TESFaction* pahSlaver{ nullptr };
			RE::TESFaction* zazSlave{ nullptr };
			RE::TESFaction* zazSlaver{ nullptr };
			RE::TESFaction* hshHouseSlave{ nullptr };
			RE::TESFaction* hshNpcSlave{ nullptr };
			RE::TESFaction* hshKnockedOut{ nullptr };  // C 1484 PHHSHKnockedOutFaction
			RE::TESFaction* aygasSlaveType{ nullptr };
			RE::TESQuest*   hshFlexi{ nullptr };    // PHHSHFlexiStorage
			RE::TESQuest*   hshStorage{ nullptr };  // PHHSHStorageFunctions
			RE::TESQuest*   paho{ nullptr };        // PAHOCore
			RE::TESQuest*   slaveCart{ nullptr };   // pahscCoreScript
			bool            read{ false };
		} g_soft;

		template <class T>
		T* As(RE::TESForm* a_form)
		{
			return a_form ? a_form->As<T>() : nullptr;
		}

		const Soft& SoftForms()
		{
			if (!g_soft.read) {
				g_soft.read = true;
				g_soft.pahSlave = As<RE::TESFaction>(FromFile(0x00581B, "paradise_halls.esm"));
				g_soft.pahSlaver = As<RE::TESFaction>(FromFile(0x005D7E, "paradise_halls.esm"));
				g_soft.zazSlave = As<RE::TESFaction>(FromFile(0x0096AE, "ZaZAnimationPack.esm"));
				g_soft.zazSlaver = As<RE::TESFaction>(FromFile(0x0096B0, "ZaZAnimationPack.esm"));
				g_soft.hshHouseSlave = As<RE::TESFaction>(FromFile(0x008972, "PAH_HomeSweetHome.esp"));
				g_soft.hshNpcSlave = As<RE::TESFaction>(FromFile(0x01E6D7, "PAH_HomeSweetHome.esp"));
				g_soft.hshKnockedOut = As<RE::TESFaction>(FromFile(0x12DBF9, "PAH_HomeSweetHome.esp"));
				g_soft.hshFlexi = As<RE::TESQuest>(FromFile(0x059A2A, "PAH_HomeSweetHome.esp"));
				g_soft.hshStorage = As<RE::TESQuest>(FromFile(0x008402, "PAH_HomeSweetHome.esp"));
				g_soft.paho = As<RE::TESQuest>(FromFile(0x003900, "PAH_HomeSweetHome.esp"));
				g_soft.aygasSlaveType = As<RE::TESFaction>(FromFile(0x0048E2, "PAH_AndYouGetASlave.esp"));
				// DoM bug, fixed: DoM looked for "PAHSlaveCart.esmp" (C 1478), so the slave cart was never found
				g_soft.slaveCart = As<RE::TESQuest>(FromFile(0x000D62, "PAHSlaveCart.esp"));
			}
			return g_soft;
		}

		bool InRaw(RE::Actor* a_actor, RE::TESFaction* a_faction) { return a_actor && a_faction && Forms::InFaction(a_actor, a_faction); }

		bool IsAnActor(RE::Actor* a_actor) { return a_actor && Registry::In(a_actor, "DOMActorFaction"); }
		bool IsPahSlave(RE::Actor* a_actor) { return InRaw(a_actor, SoftForms().pahSlave) || Pah::IsPlayerSlave(a_actor); }  // P 336
		bool IsPahSlaver(RE::Actor* a_actor) { return InRaw(a_actor, SoftForms().pahSlaver); }
		bool IsZazSlave(RE::Actor* a_actor) { return InRaw(a_actor, SoftForms().zazSlave); }
		bool IsZazSlaver(RE::Actor* a_actor) { return InRaw(a_actor, SoftForms().zazSlaver); }
		bool IsAHouseSlave(RE::Actor* a_actor) { return InRaw(a_actor, SoftForms().hshHouseSlave); }  // C 3570
		bool IsHshNpcSlave(RE::Actor* a_actor) { return InRaw(a_actor, SoftForms().hshNpcSlave); }
		bool IsAygasSlave(RE::Actor* a_actor) { return InRaw(a_actor, SoftForms().aygasSlaveType); }
		bool IsAnActorOrASlave(RE::Actor* a_actor) { return IsAnActor(a_actor) || IsASlave(a_actor); }  // C 3602
		bool IsFleeing(RE::Actor* a_actor)  // C 3582
		{
			return a_actor && (Registry::In(a_actor, "DOMActionFleeing") || Registry::In(a_actor, "DOMMoodJustCaptured"));
		}

		// --- Descriptions.json stringList -----------------------------------------------------------------------
		std::unordered_map<std::string, std::vector<std::string>> g_desc;

		void ReadDescriptions()
		{
			g_desc.clear();
			try {
				std::ifstream in(std::filesystem::current_path() / L"Data" / L"SKSE" / L"Plugins" / L"StorageUtilData" / L"Diary Of Mine" / L"Descriptions.json");
				if (!in) {
					logger::warn("core: Descriptions.json is missing - DOM_Core's names fall back to DoM's defaults");
					return;
				}
				const auto doc = nlohmann::json::parse(in, nullptr, false, true);
				const auto it = doc.is_object() ? doc.find("stringList") : doc.end();
				if (!doc.is_object() || it == doc.end() || !it->is_object()) {
					return;
				}
				for (const auto& [key, list] : it->items()) {
					auto& out = g_desc[Lower(key)];
					if (list.is_array()) {
						for (const auto& v : list) {
							out.push_back(v.is_string() ? v.get<std::string>() : std::string{});
						}
					} else if (list.is_string()) {
						out.push_back(list.get<std::string>());
					}
				}
			} catch (const std::exception& e) {
				logger::error("core: Descriptions.json could not be read ({})", e.what());
			}
		}

		std::string DescAt(std::string_view a_list, int a_index, std::string_view a_fallback)
		{
			const auto it = g_desc.find(Lower(a_list));
			if (it == g_desc.end() || a_index < 0 || static_cast<std::size_t>(a_index) >= it->second.size()) {
				return std::string(a_fallback);
			}
			return it->second[static_cast<std::size_t>(a_index)];
		}

		std::size_t DescCount(std::string_view a_list)
		{
			const auto it = g_desc.find(Lower(a_list));
			return it == g_desc.end() ? 0 : it->second.size();
		}

		std::array<int, 35> TrainingCounters(RE::Actor* a_actor)  // DOM_Generator.GetNPCTrainingCounters 6988
		{
			std::array<int, 35> out{};
			if (!a_actor) {
				return out;
			}
			if (auto* m = MindOf(a_actor)) {
				return m->TRAINING_Counter;
			}
			if (!Registry::In(a_actor, "DOMTrainSubmission")) {
				Personality::ReadTrainingFromJson(a_actor);
			}
			auto* list = Forms::Get<RE::BGSListForm>("DOMListCounterFactions");
			if (!list) {
				return out;
			}
			for (std::size_t i = 0; i < list->forms.size() && i < 34; ++i) {
				auto* faction = list->forms[static_cast<std::uint32_t>(i)] ? list->forms[static_cast<std::uint32_t>(i)]->As<RE::TESFaction>() : nullptr;
				const int rank = faction ? Registry::Rank(a_actor, faction) : 0;
				out[i] = std::max(rank, 0);
			}
			return out;
		}

		int DateInDays(RE::Actor* a_actor, const char* a_days, const char* a_months, const char* a_years)  // C 6149
		{
			if (!a_actor || !Registry::In(a_actor, a_days)) {
				return -1;
			}
			int ndays = Registry::Rank(a_actor, a_days);
			if (Registry::In(a_actor, a_months)) {
				ndays += Registry::Rank(a_actor, a_months) * 30;
			}
			if (Registry::In(a_actor, a_years)) {
				ndays += Registry::Rank(a_actor, a_years) * 12 * 30;
			}
			return ndays;
		}

		void Hud(const std::string& a_text) { Notify(a_text); }

		// SendNotification* (C 7109-7185). Deviation: there is no HUD message widget in this plugin (DOM_MessageWidget
		// is not drawn): with "Message widget" on or off the line goes to the HUD notification, gated by its level.
		void Notification(int a_level, const std::string& a_msg, bool)
		{
			static constexpr std::array<const char*, 6> keys{ "MessageLevel0", "MessageLevel1", "MessageLevel2", "MessageLevel3", "MessageLevel4", "MessageLevel5" };
			const auto level = static_cast<std::size_t>(std::clamp(a_level, 0, 5));
			if (!a_msg.empty() && Settings::Bool(keys[level])) {
				Notify(a_msg);
			}
		}
	}

	using namespace detail;

	namespace
	{
		std::mt19937& Rng()
		{
			static std::mt19937 rng{ std::random_device{}() };
			return rng;
		}
		float RandomFloat() { return std::uniform_real_distribution<float>(0.0f, 1.0f)(Rng()); }
		int   RandomInt(int a_min, int a_max) { return std::uniform_int_distribution<int>(a_min, a_max)(Rng()); }

		// --- aliases and their script objects ------------------------------------------------------------------
		RE::BGSRefAlias* AliasOf(RE::TESQuest* a_quest, std::int32_t a_id)
		{
			if (!a_quest || a_id < 0) {
				return nullptr;
			}
			for (auto* alias : a_quest->aliases) {
				if (alias && static_cast<std::int32_t>(alias->aliasID) == a_id) {
					return skyrim_cast<RE::BGSRefAlias*>(alias);
				}
			}
			return nullptr;
		}

		RE::VMHandle HandleOf(RE::BGSRefAlias* a_alias)
		{
			auto* vm = Vm::Get();
			auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
			return policy && a_alias ? policy->GetHandleForObject(RE::BGSRefAlias::VMTYPEID, a_alias) : RE::VMHandle{};
		}

		RE::BSTSmartPointer<RE::BSScript::Object> ScriptOn(RE::BGSRefAlias* a_alias, const char* a_class)
		{
			RE::BSTSmartPointer<RE::BSScript::Object> object;
			if (auto* vm = Vm::Get(); vm && a_alias) {
				vm->FindBoundObject(HandleOf(a_alias), a_class, object);
			}
			return object;
		}

		RE::BGSRefAlias* PlayerAlias()  // DOM_Core.DOMPlayerAlias (DOM01's "PlayerAlias")
		{
			const auto ids = Forms::PropAliasIDs("DOM_Core", "DOMPlayerAlias");
			return ids.empty() ? nullptr : AliasOf(Forms::Home("DOM_Core"), ids.front());
		}

		RE::BGSRefAlias* SlaveAlias(RE::Actor* a_actor)  // the captive's slot (DOM02.GetActorAlias)
		{
			const auto* person = Registry::Find(a_actor);
			if (!person || !person->Is(Registry::kCaptive)) {
				return nullptr;
			}
			return AliasOf(RE::TESForm::LookupByID<RE::TESQuest>(person->aliasQuest), person->aliasID);
		}

		RE::BGSRefAlias* SlaverAlias(RE::Actor* a_actor)  // DOM01.GetActorAlias: the DOM_Actor slots of DOM_SlaverManager's quest
		{
			auto* home = Forms::Home("DOM_SlaverManager");
			if (!a_actor || !home) {
				return nullptr;
			}
			for (const auto& slots : Forms::AliasSlots("DOM_Actor")) {
				if (slots.quest != home) {
					continue;
				}
				for (const auto id : slots.aliases) {
					auto* alias = AliasOf(slots.quest, static_cast<std::int32_t>(id));
					if (alias && alias->GetActorReference() == a_actor) {
						return alias;
					}
				}
			}
			return nullptr;
		}

		// --- Papyrus calls to scripts this file does not own (their handlers are native elsewhere) -------------
		class VarArgs final : public RE::BSScript::IFunctionArguments
		{
		public:
			explicit VarArgs(std::vector<RE::BSScript::Variable> a_args) : _args(std::move(a_args)) {}
			bool operator()(RE::BSScrapArray<RE::BSScript::Variable>& a_dst) const override
			{
				a_dst.resize(static_cast<std::uint32_t>(_args.size()));
				for (std::size_t i = 0; i < _args.size(); ++i) {
					a_dst[static_cast<std::uint32_t>(i)] = _args[i];
				}
				return true;
			}

		private:
			std::vector<RE::BSScript::Variable> _args;
		};

		template <class T>
		RE::BSScript::Variable Var(T a_value)
		{
			RE::BSScript::Variable v;
			v.Pack(std::move(a_value));
			return v;
		}

		bool CallAlias(RE::BGSRefAlias* a_alias, const char* a_class, const char* a_function, std::vector<RE::BSScript::Variable> a_args)
		{
			auto*      vm = Vm::Get();
			const auto handle = HandleOf(a_alias);
			if (!vm || !handle) {
				return false;
			}
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
			return vm->DispatchMethodCall(handle, a_class, a_function, new VarArgs(std::move(a_args)), none);
		}

		// a method of a quest script of this content (DOM_SlaverManager, DOM_SlaveManager, DOM_Keys, DOM_PAH ...)
		bool CallQuest(const char* a_script, const char* a_function, std::vector<RE::BSScript::Variable> a_args)
		{
			auto* vm = Vm::Get();
			auto* home = Forms::Home(a_script);
			if (!vm || !home) {
				return false;
			}
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
			return vm->DispatchMethodCall(Vm::HandleOf(home), a_script, a_function, new VarArgs(std::move(a_args)), none);
		}

		// a method of an object held in a property of another mod's quest script (PAHO.PAHOCampOps)
		bool CallPropertyObject(RE::TESQuest* a_quest, const char* a_class, const char* a_property, const char* a_function, std::vector<RE::BSScript::Variable> a_args)
		{
			auto* vm = Vm::Get();
			auto* prop = a_quest ? Vm::Property(a_quest, a_class, a_property) : nullptr;
			if (!vm || !prop || !prop->IsObject() || !prop->GetObject()) {
				return false;
			}
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
			auto                                                     object = prop->GetObject();
			return vm->DispatchMethodCall(object, a_function, new VarArgs(std::move(a_args)), none);
		}

		// the DOM_Actor argument passed on as it came
		RE::BSScript::Variable ArgCopy(C& a_call, std::size_t a_index) { return a_call.ArgVar(a_index); }

		// --- relationship ---------------------------------------------------------------------------------------
		int BaseRelationship(RE::Actor* a_actor, RE::Actor* a_other)
		{
			auto* a = a_actor ? a_actor->GetActorBase() : nullptr;
			auto* b = a_other ? a_other->GetActorBase() : nullptr;
			if (!a || !b) {
				return 0;
			}
			auto* rel = RE::BGSRelationship::GetRelationship(a, b);
			if (!rel) {
				rel = RE::BGSRelationship::GetRelationship(b, a);
			}
			return rel ? 4 - static_cast<int>(rel->level.get()) : 0;  // kLover 0 .. kArchnemesis 8 = Papyrus 4 .. -4
		}

		int HighestRelationship(RE::Actor* a_actor)  // Actor.GetHighestRelationshipRank
		{
			auto* base = a_actor ? a_actor->GetActorBase() : nullptr;
			if (!base || !base->relationships) {
				return 0;
			}
			int best = 0;
			bool any = false;
			for (const auto* rel : *base->relationships) {
				if (rel && (rel->npc1 == base || rel->npc2 == base)) {
					const int rank = 4 - static_cast<int>(rel->level.get());
					best = any ? std::max(best, rank) : rank;
					any = true;
				}
			}
			return best;
		}

		// owner rule: never written to a base shared with other NPCs (a spawn's own temporary base and a unique NPC's
		// base are the NPC's own, as Captivity decides it)
		bool OwnBase(RE::Actor* a_actor)
		{
			const auto* person = Registry::Find(a_actor);
			if (person && person->Is(Registry::kSharedBase)) {
				return false;
			}
			auto* base = a_actor ? a_actor->GetActorBase() : nullptr;
			return base && (base->IsDynamicForm() || base->IsUnique());
		}

		RE::TESFaction* FactionAt(std::string_view a_list, int a_index)  // DOMGenerator.DOMList*Factions.GetAt(index)
		{
			auto* list = Forms::Get<RE::BGSListForm>(a_list);
			if (!list || a_index < 0 || static_cast<std::size_t>(a_index) >= list->forms.size()) {
				return nullptr;
			}
			auto* form = list->forms[static_cast<std::uint32_t>(a_index)];
			return form ? form->As<RE::TESFaction>() : nullptr;
		}

		// --- followers (C 717-776) --------------------------------------------------------------------------------
		int g_femaleFollow = -1, g_maleFollow = -1;

		// Deviation: DoM kept the two counters incrementally (AddSlaveFollower / RemoveSlaveFollower from DOM_Actor,
		// which the native behaviour code does not call); here they are recounted from the captives that follow the
		// player, so they cannot drift and the global the dialogue reads is always right.
		void SetFollowCounters()
		{
			int female = 0, male = 0;
			for (const auto id : Registry::Captives()) {
				const auto* person = Registry::Find(id);
				auto*       actor = RE::TESForm::LookupByID<RE::Actor>(id);
				if (!person || !actor || person->behaviour != Registry::Behaviour::Follow) {
					continue;
				}
				(ActorSex(actor) % 2 == 1 ? female : male) += 1;
			}
			const bool changed = female != g_femaleFollow || male != g_maleFollow;
			g_femaleFollow = female;
			g_maleFollow = male;
			if (auto* global = Forms::Get<RE::TESGlobal>("DOM_FollowersMainGenderType")) {  // C 743 SetFollowersMainGenderType
				global->value = female >= male ? 1.0f : 0.0f;
			}
			if (changed) {
				logger::info("core: slaves following the player: {} [F] + {} [M], main gender {}", female, male, female >= male ? "female" : "male");
			}
		}

		// --- the player's start-up (C 1676 Initialize, 2628 RegisterSpells, 3260 CheckPlayersEquipment, 3494) ----
		void SetSpell(RE::Actor* a_player, const char* a_setting, const char* a_property)
		{
			auto* spell = Prop<RE::SpellItem>(a_property);
			if (!spell || !a_player) {
				return;
			}
			const bool want = Settings::Bool(a_setting);
			const bool has = a_player->HasSpell(spell);
			if (want && !has) {
				a_player->AddSpell(spell);
				logger::info("core: player's spell {} added", a_property);
			} else if (!want && has) {
				a_player->RemoveSpell(spell);
				logger::info("core: player's spell {} removed (turned off in the settings)", a_property);
			}
		}

		void RegisterSpells(bool a_withDiary)  // C 2628
		{
			auto* player = Player();
			SetSpell(player, "HasAbductionSpell", "DOMAbductionSpell");
			SetSpell(player, "HasMenuSpell", "DOMMenuSpell");
			SetSpell(player, "HasMenuPower", "DOMMenuPower");
			SetSpell(player, "HasInfoSpell", "DOMInfoSpell");
			SetSpell(player, "HasInfoPower", "DOMInfoPower");
			if (a_withDiary) {  // at start-up Diary.cpp does these two (OnGame)
				SetSpell(player, "HasDiarySpell", "DOMDiarySpell");
				SetSpell(player, "HasDiaryPower", "DOMDiaryPower");
			}
		}

		void SetPerk(RE::Actor* a_player, bool a_want, const char* a_property)
		{
			auto* perk = Prop<RE::BGSPerk>(a_property);
			if (!perk || !a_player) {
				return;
			}
			if (a_want && !a_player->HasPerk(perk)) {
				a_player->AddPerk(perk);
				logger::info("core: player's perk {} added", a_property);
			} else if (!a_want && a_player->HasPerk(perk)) {
				a_player->RemovePerk(perk);
				logger::info("core: player's perk {} removed", a_property);
			}
		}

		void RegisterPerks(bool a_on)  // C 2694 (a_on false = UnregisterPerks 2717)
		{
			auto* player = Player();
			SetPerk(player, a_on && Settings::Bool("HasWakeUpPerk"), "DOMWakeupPerk");
			SetPerk(player, a_on && Settings::Bool("HasBurlapSackPerk"), "DOMBurlapSackPerk");
			SetPerk(player, a_on && Settings::Bool("HasAbductionPerk"), "DOMEnslavePerk");
			SetPerk(player, a_on && Settings::Bool("HasRecruitPerk"), "DOMRecruitPerk");
		}

		int ItemCount(RE::Actor* a_actor, RE::TESBoundObject* a_item)
		{
			if (!a_actor || !a_item) {
				return 0;
			}
			const auto counts = a_actor->GetInventoryCounts([a_item](RE::TESBoundObject& a_object) { return &a_object == a_item; });
			const auto it = counts.find(a_item);
			return it == counts.end() ? 0 : it->second;
		}

		void CheckPlayersEquipment()  // C 3260: the slap "weapon" while hasSlapTool is on
		{
			auto* player = Player();
			auto* slap = Prop<RE::TESBoundObject>("DOMSlap");
			if (!player || !slap) {
				return;
			}
			const int n = ItemCount(player, slap);
			if (!Settings::Bool("hasSlapTool")) {
				if (n > 0) {
					player->RemoveItem(slap, n, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
					logger::info("core: the slap tool was taken from the player (turned off in the settings)");
				}
				return;
			}
			if (n <= 0) {
				player->AddObjectToContainer(slap, nullptr, 1, nullptr);
				logger::info("core: the slap tool was given to the player");
			}
		}

		void UpdateAlcoholList()  // C 3494
		{
			auto* list = Prop<RE::BGSListForm>("AlcoholicDrinksExtendedList");
			if (!list) {
				return;
			}
			// DoM bug, fixed: DoM read every drink "As Faction" (C 3497-3540), which is None for a potion, so the
			// list never got the Hearthfire, Dragonborn and Immersive Wenches drinks
			static constexpr std::pair<RE::FormID, std::string_view> drinks[] = { { 0x003535, "HearthFires.esm" }, { 0x003536, "HearthFires.esm" },
				{ 0x03572F, "Dragonborn.esm" }, { 0x0320DF, "Dragonborn.esm" }, { 0x0207E5, "Dragonborn.esm" }, { 0x0248CE, "Dragonborn.esm" },
				{ 0x0207E6, "Dragonborn.esm" }, { 0x024E0B, "Dragonborn.esm" }, { 0x0248CC, "Dragonborn.esm" }, { 0x059647, "Immersive Wenches.esp" } };
			int added = 0;
			for (const auto& [id, plugin] : drinks) {
				if (auto* drink = FromFile(id, plugin); drink && !list->HasForm(drink)) {
					list->AddForm(drink);
					++added;
				}
			}
			if (added > 0) {
				logger::info("core: {} drink(s) of other plugins added to the alcohol list", added);
			}
		}

		void HoseKeywords()  // C 1736-1745: the hose's spell and projectile count as water (PO3 AddKeywordToForm)
		{
			auto* water = RE::TESForm::LookupByEditorID<RE::BGSKeyword>("MagicDamageWater");
			if (!water) {
				return;
			}
			for (const char* property : { "DOMHoseAimed", "DOMHoseProjectile" }) {
				auto* form = Forms::Prop("DOM_Core", property);
				auto* keywords = form ? form->As<RE::BGSKeywordForm>() : nullptr;
				if (keywords && !keywords->HasKeyword(water)) {
					keywords->AddKeyword(water);
				}
			}
		}

		// the soft-dependency globals DoM set at OnPlayerLoadInit (C 1430-1500); DOM_HasPAH is Pah.cpp's
		void SoftGlobals()
		{
			const auto set = [](const char* a_global, bool a_on) {
				if (auto* g = Forms::Get<RE::TESGlobal>(a_global)) {
					g->value = a_on ? 1.0f : 0.0f;
				}
			};
			set("DOM_HasAYGAS", Loaded("PAH_AndYouGetASlave.esp"));
			set("DOM_HasHSH", Loaded("PAH_HomeSweetHome.esp"));
			set("DOM_HasLeash", Loaded("Leash.esm") || Loaded("Leash.esp"));
		}

		void Initialize(const char* a_why)  // C 1342 OnPlayerLoadInit / 1676 Initialize: what no other module does
		{
			g_soft = {};
			SoftForms();
			SoftGlobals();
			// C 1490-1496 with HSH: "if HSHStorage.DOM01 == None: HSHStorage.GetSoftRequirements()" and
			// PAHO.PrisonerQst.RestoreSlavery(). Deviation: neither is called. HSH 1.33b (HSH NG) has no DOM01 property, so
			// DoM ran GetSoftRequirements on every load beside HSH NG's own run (phhshplayerscript.OnPlayerLoadGame /
			// PHHSHStorageFunctions.OnInit), a second concurrent pass of its furniture lists; HSH NG finds Chains of
			// Dominion there itself (phhshDOM.ExtraSoftRequirements). PAHOCatchMoreCriminals has no RestoreSlavery in
			// HSH NG (DoM's call was a Papyrus error).
			HoseKeywords();
			UpdateAlcoholList();
			CheckPlayersEquipment();
			RegisterSpells(false);
			SetFollowCounters();
			logger::info("core: DOM_Core start-up ({}): Paradise Halls {}, ZaZ {}, Home Sweet Home {}, AYGAS {}, slave cart {}", a_why,
				g_soft.pahSlave != nullptr, g_soft.zazSlave != nullptr, g_soft.hshStorage != nullptr, g_soft.aygasSlaveType != nullptr, g_soft.slaveCart != nullptr);
		}

		// --- kinks filter (C 1131-1158) ----------------------------------------------------------------------------
		std::array<bool, 128> g_kinksFemale{}, g_kinksMale{};
		bool                  g_kinksSet = false;

		void KinksInit()
		{
			if (!g_kinksSet) {
				g_kinksFemale.fill(true);
				g_kinksMale.fill(true);
				g_kinksSet = true;
			}
		}

		// --- extra slave managers (C 2724-2745) --------------------------------------------------------------------
		std::vector<RE::FormID> g_extraManagers;  // the quests other mods registered (not saved: DoM asked to save and reload)
		bool                    g_recheckDone{ false };  // C 1534 recheck_is_done (per game: OnGame)

		RE::TESQuest* QuestOfScript(C& a_call, std::size_t a_index)
		{
			auto& var = a_call.ArgVar(a_index);
			auto* policy = a_call.vm.GetObjectHandlePolicy();
			if (!var.IsObject() || !var.GetObject() || !policy) {
				return nullptr;
			}
			return static_cast<RE::TESQuest*>(policy->GetObjectForHandle(static_cast<RE::VMTypeID>(RE::TESQuest::FORMTYPE), var.GetObject()->GetHandle()));
		}

		// --- JSON tables --------------------------------------------------------------------------------------------
		// DoM's by-index getters fall back to entry 0 (their "Punish000" / "Kink000" key) for a bad index
		int ClampIndex(int a_index, int a_count) { return a_index >= 0 && a_index < a_count ? a_index : 0; }

		int KinkIndexByKey(std::string_view a_key)
		{
			const auto& keys = Personality::Data::Get().kinkKeys;
			for (std::size_t i = 0; i < keys.size(); ++i) {
				if (Personality::Data::Same(keys[i], a_key)) {
					return static_cast<int>(i);
				}
			}
			return -1;
		}

		std::vector<Interactions::JsonType>& Types(bool a_punish)
		{
			static std::vector<Interactions::JsonType> punish, praise;
			static bool                                 read = false;
			if (!read) {
				read = true;
				punish = Interactions::JsonTypes(true);
				praise = Interactions::JsonTypes(false);
			}
			return a_punish ? punish : praise;
		}

		int TypeIndexByName(bool a_punish, std::string_view a_name)  // C 2057 / 2170: 0 when unknown or a single entry
		{
			const auto& t = Types(a_punish);
			if (t.size() <= 1) {
				return 0;
			}
			for (std::size_t i = 0; i < t.size(); ++i) {
				if (Personality::Data::Same(t[i].name, a_name)) {
					return static_cast<int>(i);
				}
			}
			return 0;
		}

		const Interactions::JsonType* TypeByKey(bool a_punish, std::string_view a_key)
		{
			for (const auto& t : Types(a_punish)) {
				if (Personality::Data::Same(t.key, a_key)) {
					return &t;
				}
			}
			return nullptr;
		}

		// GetJSON*TypeXByIndex: entry 0 for a bad index, else DoM's default
		std::string TypeField(bool a_punish, int a_index, std::string Interactions::JsonType::*a_field, std::string_view a_default)
		{
			const auto& t = Types(a_punish);
			if (t.empty()) {
				return std::string(a_default);
			}
			return t[static_cast<std::size_t>(ClampIndex(a_index, static_cast<int>(t.size())))].*a_field;
		}

		std::string TypeFieldByKey(bool a_punish, std::string_view a_key, std::string Interactions::JsonType::*a_field)
		{
			const auto* t = TypeByKey(a_punish, a_key);
			return t ? t->*a_field : std::string{};
		}

		// --- the chat of an NPC without a mind (C 4128, 4286, 4390) ------------------------------------------------
		struct Trait
		{
			const char* faction;
			const char* facet;
		};
		// DOMInfoNPCTraitsAdjust: the trait faction and the facet that moves it
		constexpr Trait kTraits[12] = { { "DOMTraitHonesty", "humility" }, { "DOMTraitEmotionality", "fearfulness" }, { "DOMTraitExtraversion", "naivety" },
			{ "DOMTraitAgreeableness", "forgiveness" }, { "DOMTraitConscientiousness", "prudent" }, { "DOMTraitOpenness", "discipline" },
			{ "DOMFacetWilfulness", "criminality" }, { "DOMFacetToughness", "sentimentality" }, { "DOMFacetSensuality", "social boldness" },
			{ "DOMFacetSubmissivity", "impatience" }, { "DOMFacetBoldness", "diligent" }, { "DOMFacetSmartness", "manipulation" } };
		// DOMInfoNPCTrainingAdjust: the training faction and its facet; the love / loyal one past 100
		constexpr Trait kTraining[12] = { { "DOMTrainSubmission", "humility" }, { "DOMTrainFear", "fearfulness" }, { "DOMTrainHumiliation", "naivety" },
			{ "DOMTrainAnger", "forgiveness" }, { "DOMTrainResignation", "prudent" }, { "DOMTrainRespect", "discipline" }, { "DOMTrainVaginal", "vaginal" },
			{ "DOMTrainAnal", "anal" }, { "DOMTrainOral", "oral" }, { "DOMTrainPose", "flexibility" }, { "DOMTrainHouse", "perfectionism" },
			{ "DOMTrainCombat", "combat" } };
		constexpr Trait kLove[6] = { { "DOMLoveDesire", "modesty" }, { "DOMLoyalWorship", "dependence" }, { "DOMLoveFascination", "ingenuity" },
			{ "DOMLoyalAbsolution", "gentleness" }, { "DOMLoyalDevotion", "consideration" }, { "DOMLoveAdmiration", "creativity" } };

		float Facet(RE::Actor* a_actor, std::string_view a_name) { return Personality::GetFacetValueByName(a_actor, a_name); }

		// the relationship step of both adjustments (C 4207-4244 / 4497-4534)
		void MaybeGetCloser(RE::Actor* a_target, int a_rel)
		{
			const int rank = RelationshipToPlayer(a_target);
			if (rank >= a_rel || rank >= 4) {
				return;
			}
			const auto r = [&](const char* a_faction) { return static_cast<float>(Registry::Rank(a_target, a_faction)); };
			float x = 0.0f;
			if (rank >= 3) {  // emotionality to fall in love
				x = r("DOMTraitEmotionality") + Facet(a_target, "sentimentality") * 20.0f;
				if (HighestRelationship(a_target) >= 4) {
					x *= 0.50f;  // already has a lover
				}
			} else if (rank >= 2) {  // honesty to become close friends
				x = r("DOMTraitHonesty") + Facet(a_target, "humility") * 20.0f;
				const int highest = HighestRelationship(a_target);
				if (highest >= 4) {
					x *= 0.75f;
				} else if (highest >= 3) {
					x *= 0.85f;
				}
			} else if (rank >= 1) {
				x = r("DOMTraitAgreeableness") + Facet(a_target, "forgiveness") * 20.0f;
			} else if (rank >= 0) {
				x = r("DOMTraitExtraversion") + Facet(a_target, "social boldness") * 20.0f;
			} else if (rank >= -1) {
				x = r("DOMTraitOpenness") + Facet(a_target, "manipulation") * 20.0f;
			} else {
				x = r("DOMTraitConscientiousness") + Facet(a_target, "diligent") * 20.0f;
			}
			if (x > RandomFloat() * 1000.0f) {
				IncrementRelationship(a_target);
			}
		}

		int ControlLevel(RE::Actor* a_target, RE::TESFaction* a_control, int a_rel)
		{
			if (!a_control || !Registry::In(a_target, a_control)) {
				return 1;
			}
			const int level = std::clamp(Registry::Rank(a_target, a_control) + 1, 1, 125);
			MaybeGetCloser(a_target, a_rel);
			return level;
		}

		void CountChat(RE::Actor* a_target, const char* a_counter, RE::TESFaction* a_control, int a_level)
		{
			const int nb = Registry::Rank(a_target, a_counter);
			Registry::SetRank(a_target, a_counter, nb <= 0 ? 1 : nb + 1);
			Registry::SetRank(a_target, a_control, a_level);
		}

		void NpcTraitsAdjust(RE::Actor* a_target, RE::TESFaction* a_control, int a_trait, float a_base, int a_rel)  // C 4128
		{
			if (!a_target) {
				return;
			}
			if (a_trait == -1) {
				a_trait = RandomInt(0, 5);
			} else if (a_trait < 0) {
				a_trait = RandomInt(6, 11);
			}
			if (a_trait > 11) {
				return;
			}
			const auto& t = kTraits[a_trait];
			if (!Registry::In(a_target, t.faction)) {
				Personality::Ensure(a_target);  // DOMGenerator.GetNPCTraits fills the trait factions
			}
			float level = 50.0f, multiplier = 1.0f;
			if (Registry::In(a_target, t.faction)) {
				level = std::clamp(static_cast<float>(Registry::Rank(a_target, t.faction)), 0.0f, 100.0f);
				multiplier = level >= 50.0f ? 1.0f : -1.0f;
			}
			const int control = ControlLevel(a_target, a_control, a_rel);
			float     amount = a_base / static_cast<float>(control);
			amount = multiplier * Facet(a_target, t.facet) * amount + 0.5f;
			if (control < 5) {
				if (amount > 0.0f && amount < 1.0f) {
					amount = 1.0f;
				} else if (amount < 0.0f && amount > -1.0f) {
					amount = -1.0f;
				}
			}
			level = std::clamp(level + amount, 0.0f, 100.0f);
			Registry::SetRank(a_target, t.faction, static_cast<int>(level));
			if (a_control && (amount >= 1.0f || amount <= -1.0f)) {
				CountChat(a_target, "DOMNbChatPersonality", a_control, control);
			}
			logger::info("core: chat with {} {:08X} (no mind): {} -> {}", Name(a_target), a_target->GetFormID(), t.faction, static_cast<int>(level));
		}

		// the training faction moved by an amount, the love / loyal one once the training is full (C 4330-4371 / 4446-4487)
		void TrainingStep(RE::Actor* a_target, int a_index, const Trait*& a_t, float& a_level, float& a_multiplier)
		{
			a_level = 0.0f;
			a_multiplier = 1.0f;
			if (!Registry::In(a_target, a_t->faction)) {
				return;
			}
			a_level = static_cast<float>(Registry::Rank(a_target, a_t->faction));
			if (a_level >= 100.0f && a_index < 6) {
				a_t = &kLove[a_index];
				a_level = static_cast<float>(Registry::Rank(a_target, a_t->faction));
				// DoM read a love faction the NPC is not in as -2: counted from 0 here (the rank written is clamped anyway)
				a_level = std::max(a_level, 0.0f);
				a_multiplier = a_level >= 100.0f ? 0.0f : 10.0f / (a_level * 9.0f + 100.0f) * MindT::core_num("train_speed_love") * MindT::player_GetDeceiverModifier();
			} else if (a_level <= 0.0f) {
				a_level = 0.0f;
				a_multiplier = 1.0f;
			} else {
				a_multiplier = 0.1f + 0.9f * (1.0f - a_level / 100.0f);
			}
		}

		void NpcTrainingAdjust(RE::Actor* a_target, RE::TESFaction* a_control, int a_trait, float a_base, int a_rel)  // C 4390
		{
			if (!a_target) {
				return;
			}
			if (a_trait == -1) {
				a_trait = RandomInt(0, 5);
			} else if (a_trait < 0) {
				a_trait = RandomInt(6, 11);
			}
			if (a_trait > 11) {
				return;
			}
			const Trait* t = &kTraining[a_trait];
			if (!Registry::In(a_target, t->faction)) {
				Personality::ReadTrainingFromJson(a_target);
			}
			float level = 0.0f, multiplier = 1.0f;
			TrainingStep(a_target, a_trait, t, level, multiplier);
			const int control = ControlLevel(a_target, a_control, a_rel);
			float     amount = a_base / static_cast<float>(control);
			amount = multiplier * Facet(a_target, t->facet) * amount + 0.5f;
			if (control < 5 && amount < 1.0f) {
				amount = 1.0f;
			}
			level = std::clamp(level + amount, 0.0f, 100.0f);
			Registry::SetRank(a_target, t->faction, static_cast<int>(level));
			if (a_control && amount >= 1.0f) {
				CountChat(a_target, "DOMNbChatFeelings", a_control, control);
			}
			logger::info("core: chat with {} {:08X} (no mind): {} -> {}", Name(a_target), a_target->GetFormID(), t->faction, static_cast<int>(level));
		}

		// C 1584 GetActorRace: 10 human .. 62 gods (DOMGenerator.GetRaceIndex)
		int ActorRace(RE::Actor* a_actor)
		{
			if (!HasKw(a_actor, "ActorTypeNPC")) {
				return 0;
			}
			const int index = Personality::RaceIndexOf(a_actor);
			if (HasKw(a_actor, "ActorTypeCreature")) {
				return index == 3 ? 60 : index == 12 ? 61 : 5;
			}
			if (HasKw(a_actor, "ActorTypeAnimal")) {
				return 9;
			}
			switch (index) {
			case 10: return 11;
			case 1: return 14;
			case 12: return 15;
			case 8: return 16;
			case 3: return 19;
			case 16: return 20;
			case 14: return 23;
			case 7: return 26;
			case 6: return 27;
			case 11: return 32;
			case 9: return 40;
			case 2: return 50;
			case 15:
			case 13: return 60;
			case 5:
			case 4: return 61;
			case 0: return 62;
			default: return 10;
			}
		}

		int ActorType(RE::Actor* a_actor)  // C 1573
		{
			if (HasKw(a_actor, "ActorTypeCreature")) {
				return 2;
			}
			if (HasKw(a_actor, "ActorTypeAnimal")) {
				return 1;
			}
			return HasKw(a_actor, "ActorTypeNPC") ? 0 : 2;
		}

		bool IsWeaponCaptureAllowed(RE::Actor* a_target)  // C 1055
		{
			if (!a_target) {
				return false;
			}
			if (HasKw(a_target, "ActorTypeAnimal")) {
				return !Settings::Bool("ForbidAnimalCapture");
			}
			if (HasKw(a_target, "ActorTypeCreature")) {
				return !Settings::Bool("ForbidCreatureCapture");
			}
			if (HasKw(a_target, "ActorTypeUndead") && !HasKw(a_target, "ActorTypeNPC")) {
				return !Settings::Bool("ForbidUndeadCapture");
			}
			auto* base = a_target->GetActorBase();
			if (!base) {
				return false;
			}
			if (!Settings::Bool("WeaponsBToggle") || !Settings::Bool("WeaponsOToggle")) {
				if (auto* race = a_target->GetRace()) {
					auto* beast = Prop<RE::BGSKeyword>("IsBeastRace");
					if (!Settings::Bool("WeaponsBToggle") && beast && race->HasKeyword(beast)) {
						return false;
					}
					const char* name = race->GetFullName();
					if (!Settings::Bool("WeaponsOToggle") && name && Personality::Data::Contains(name, "Orc")) {
						return false;
					}
				}
			}
			return base->GetSex() == RE::SEX::kFemale ? Settings::Bool("WeaponsFToggle") : Settings::Bool("WeaponsMToggle");
		}

		// --- items (C 3432-3551) -------------------------------------------------------------------------------------
		bool IsANarcotic(RE::TESForm* a_form)  // C 3432
		{
			if (!a_form) {
				return false;
			}
			for (const char* property : { "Skooma", "WindhelmDoubleDistilledSkooma", "FreeformAngasMillKordirsSkooma", "TGTQ02BalmoraBlue", "DLC1RedwaterDenSkooma",
					 "dunSleepingTreeCampSap" }) {
				if (a_form == Forms::Prop("DOM_Core", property)) {
					return true;
				}
			}
			const char* name = a_form->GetName();
			return name && Personality::Data::Contains(name, "Skooma");
		}

		float AlcoholLevel(RE::TESForm* a_form)  // DOM_EquipUtil.GetAlcoholLevel 36 (the same table as Util.cpp)
		{
			if (!a_form || (!a_form->Is(RE::FormType::AlchemyItem) && !a_form->Is(RE::FormType::Ingredient))) {
				return 0.0f;
			}
			static constexpr std::pair<std::string_view, float> drinks[] = { { "Ale", 1.0f }, { "Mead", 1.2f }, { "Matze", 1.4f }, { "Black-Briar Reserve", 1.5f },
				{ "Argonian Bloodwine", 2.5f }, { "Bloodwine", 2.4f }, { "Spiced Wine", 2.2f }, { "Wine", 2.0f }, { "Shein", 2.1f }, { "Brandy", 3.5f },
				{ "Flin", 4.0f }, { "Sujamma", 4.2f }, { "Rum", 4.5f }, { "Velvet LeChance", 6.0f }, { "White-Gold Tower", 6.0f }, { "Cliff Racer", 6.0f } };
			const char* name = a_form->GetName();
			if (!name) {
				return 0.0f;
			}
			for (const auto& [part, level] : drinks) {
				if (Personality::Data::Contains(name, part)) {
					return level;
				}
			}
			return 0.0f;
		}

		float FormAlcoholLevel(RE::TESForm* a_form)  // C 3482
		{
			const float level = AlcoholLevel(a_form);
			if (level > 0.0f) {
				return level;
			}
			auto* list = Prop<RE::BGSListForm>("AlcoholicDrinksExtendedList");
			return a_form && list && list->HasForm(a_form) ? 1.0f : 0.0f;  // an unrecognised drink of the list: level 1
		}

		RE::TESForm* FindAlcohol(RE::Actor* a_actor)  // C 3460
		{
			if (!a_actor) {
				return nullptr;
			}
			for (const auto& [item, count] : a_actor->GetInventoryCounts()) {
				if (item && count > 0 && (item->Is(RE::FormType::AlchemyItem) || item->Is(RE::FormType::Ingredient)) && FormAlcoholLevel(item) > 0.0f) {
					return item;
				}
			}
			return nullptr;
		}

		bool HasWaterKeyword(RE::TESForm* a_form)  // C 3544
		{
			auto* keywords = a_form ? a_form->As<RE::BGSKeywordForm>() : nullptr;
			if (!keywords) {
				return false;
			}
			auto* damage = RE::TESForm::LookupByEditorID<RE::BGSKeyword>("MagicDamageWater");
			auto* water = RE::TESForm::LookupByEditorID<RE::BGSKeyword>("MagicWater");
			return (damage && keywords->HasKeyword(damage)) || (water && keywords->HasKeyword(water));
		}

		// --- locations (C 3335-3412) ---------------------------------------------------------------------------------
		bool LocHas(RE::BGSLocation* a_loc, const char* a_property)
		{
			auto* kw = Prop<RE::BGSKeyword>(a_property);
			return a_loc && kw && a_loc->HasKeyword(kw);
		}

		bool IsInDungeon(RE::BGSLocation* a_loc)
		{
			for (const char* k : { "LocTypeDungeon", "LocTypeJail", "LocTypeMine", "LocTypeCemetery", "LocTypeCave" }) {
				if (LocHas(a_loc, k)) {
					return true;
				}
			}
			return false;
		}

		bool IsInCity(RE::BGSLocation* a_loc)
		{
			if (!a_loc || LocHas(a_loc, "LocTypePlayerHouse")) {
				return false;
			}
			for (const char* k : { "LocTypeCity", "LocTypeTown", "LocTypeDwelling", "LocTypeStewardsDwelling", "LocTypeInn", "LocTypeCastle", "LocTypeMilitaryFort",
					 "LocTypeMilitaryCamp" }) {
				if (LocHas(a_loc, k)) {
					return true;
				}
			}
			return false;
		}

		bool IsAJail(RE::TESObjectREFR* a_ref)  // C 3395
		{
			if (!a_ref) {
				return false;
			}
			for (const char* k : { "CWPrisonerMarker1", "CWPrisonerMarker2", "CWPrisonerMarker3", "CWPrisonerMarker4" }) {
				if (auto* kw = Prop<RE::BGSKeyword>(k); kw && a_ref->HasKeyword(kw)) {
					return true;
				}
			}
			return false;
		}

		bool TogetherWith(RE::TESObjectREFR* a_subject, RE::TESObjectREFR* a_object, float a_distance)  // C 3322 (AAADOMTestTony = with the player)
		{
			if (!a_subject || !a_object) {
				return false;
			}
			auto* tony = Prop<RE::TESObjectCELL>("AAADOMTestTony");
			if (tony && a_subject->GetParentCell() == tony) {
				a_subject = Player();
			}
			if (tony && a_object->GetParentCell() == tony) {
				a_object = Player();
			}
			return ActorAlias::Together(a_subject, a_object, a_distance);
		}

		bool WithPlayer(RE::TESObjectREFR* a_ref, float a_distance)  // C 3296 / 3309
		{
			return a_ref && a_ref->Is3DLoaded() && ActorAlias::Together(a_ref, Player(), a_distance);
		}

		// --- releases (C 3032-3201) ----------------------------------------------------------------------------------
		int ManagerRank(RE::Actor* a_actor) { return Registry::Rank(a_actor, "DOMSlaveManagerFaction"); }

		bool ReleaseNotPlayerSlave(RE::Actor* a_actor)  // C 3163
		{
			if (!a_actor || !Registry::In(a_actor, "DOMNotPlayerSlaveFaction") || a_actor == Player()) {
				return false;
			}
			const int rank = ManagerRank(a_actor);
			if (rank >= 103 && rank <= 105 && SoftForms().paho) {  // Home Sweet Home's mine camps
				return CallPropertyObject(SoftForms().paho, "PAHOCore", "PAHOCampOps", "ReleaseActor", { Var(a_actor) });
			}
			return false;  // AYGAS slaves (50+) are AYGAS's
		}

		bool ReleaseSlaver(RE::Actor* a_actor)  // C 3186: DOM01 (DOM_SlaverManager) owns the slaver slots
		{
			if (!a_actor || !Registry::In(a_actor, "DOMPlayerSlaverFaction") || a_actor == Player()) {
				return false;
			}
			auto* alias = SlaverAlias(a_actor);
			if (!alias) {
				return false;
			}
			CallQuest("DOM_SlaverManager", "ReleaseAlias", { Var(alias) });
			logger::info("core: slaver {} {:08X} released (DOM_SlaverManager.ReleaseAlias)", Name(a_actor), a_actor->GetFormID());
			return true;
		}

		bool ReleaseSlave(RE::Actor* a_actor)  // C 3125
		{
			if (!a_actor) {
				return false;
			}
			if (Pah::IsPlayerSlave(a_actor)) {
				CallQuest("DOM_PAH", "ReleaseSlave", { Var(a_actor) });  // DOMPAH.ReleaseSlave (Pah.cpp)
				if (!Registry::In(a_actor, "DOMPlayerSlaveFaction")) {
					return true;
				}
			}
			if (!Registry::In(a_actor, "DOMPlayerSlaveFaction") || a_actor == Player()) {
				return false;
			}
			const int rank = ManagerRank(a_actor);
			if (rank <= 0 && Registry::IsCaptive(a_actor)) {  // manager 0 is DOM02: ours
				Captivity::Release(a_actor, "released by DOM_Core.ReleaseSlave");
				return true;
			}
			return false;  // Home Sweet Home (100+) keeps its own; no extra managers here
		}

		bool ReleaseActor(RE::Actor* a_actor)  // C 3112
		{
			if (!a_actor) {
				return false;
			}
			if (Registry::In(a_actor, "DOMPlayerSlaveFaction")) {
				return ReleaseSlave(a_actor);
			}
			if (Registry::In(a_actor, "DOMNotPlayerSlaveFaction")) {
				return ReleaseNotPlayerSlave(a_actor);
			}
			if (Registry::In(a_actor, "DOMPlayerSlaverFaction")) {
				return ReleaseSlaver(a_actor);
			}
			return Pah::IsPlayerSlave(a_actor) && ReleaseSlave(a_actor);  // DoM's ReleaseSlave handled a PAH slave first
		}

		void ReleaseNotPlayerSlaveAlias(RE::BGSRefAlias* a_alias)  // C 3074
		{
			auto* actor = a_alias ? a_alias->GetActorReference() : nullptr;
			const int rank = actor ? ManagerRank(actor) : -2;
			if (actor && rank >= 103 && rank <= 105 && SoftForms().paho) {
				CallPropertyObject(SoftForms().paho, "PAHOCore", "PAHOCampOps", "ReleaseAlias", { Var(a_alias) });
			}
		}

		void ReleaseSlaveAlias(RE::BGSRefAlias* a_alias)  // C 3047
		{
			auto* actor = a_alias ? a_alias->GetActorReference() : nullptr;
			if (!actor) {
				return;
			}
			if (Registry::In(actor, "DOMNotPlayerSlaveFaction")) {
				ReleaseNotPlayerSlaveAlias(a_alias);
				return;
			}
			if (ManagerRank(actor) <= 0 && Registry::IsCaptive(actor)) {
				Captivity::Release(actor, "released by DOM_Core.ReleaseSlaveAlias");
			}
		}

		void ReleaseSlaverAlias(RE::BGSRefAlias* a_alias)  // C 3095
		{
			if (a_alias && a_alias->GetActorReference()) {
				CallQuest("DOM_SlaverManager", "ReleaseAlias", { Var(a_alias) });
			}
		}

		void ReleaseAlias(RE::BGSRefAlias* a_alias)  // C 3032
		{
			auto* actor = a_alias ? a_alias->GetActorReference() : nullptr;
			if (!actor) {
				return;
			}
			if (Registry::In(actor, "DOMPlayerSlaveFaction")) {
				ReleaseSlaveAlias(a_alias);
			} else if (Registry::In(actor, "DOMNotPlayerSlaveFaction")) {
				ReleaseNotPlayerSlaveAlias(a_alias);
			} else if (Registry::In(actor, "DOMPlayerSlaverFaction")) {
				ReleaseSlaverAlias(a_alias);
			}
		}

		// --- Home Sweet Home (C 2910-2948): forwarded to its scripts, as DoM did ------------------------------------
		bool HshMissing(RE::TESQuest* a_quest)
		{
			if (a_quest) {
				return false;
			}
			Notify("PAH Home Sweet Home not detected");
			return true;
		}

		using Object = RE::BSTSmartPointer<RE::BSScript::Object>;

		// the script object of a quest of HSH (PHHSHStorageFunctions on 0x8402, PHHSHFlexiStorage on 0x59A2A)
		Object HshScript(RE::TESQuest* a_quest, const char* a_class)
		{
			Object object;
			if (auto* vm = Vm::Get(); vm && a_quest) {
				vm->FindBoundObject(Vm::HandleOf(a_quest), a_class, object);
			}
			return object;
		}

		// a script object held in a property of HSHStorage (C 2780 PortableFunctions, C 2935 TaskMaster)
		Object HshStorageSub(const char* a_property)
		{
			auto* prop = SoftForms().hshStorage ? Vm::Property(SoftForms().hshStorage, "PHHSHStorageFunctions", a_property) : nullptr;
			return prop && prop->IsObject() ? prop->GetObject() : Object{};
		}

		// the script of a_object (or a parent script) has the member function a_fn. HSH NG is HSH 1.33b, which lacks
		// some functions DoM 8.5.6f was built against; a call to a missing method is a Papyrus error that returns None.
		bool HasMethod(const Object& a_object, std::string_view a_fn)
		{
			const std::string fn(a_fn);
			for (auto* type = a_object ? a_object->GetTypeInfo() : nullptr; type; type = type->GetParent()) {
				auto* it = type->GetMemberFuncIter();
				for (std::uint32_t i = 0; it && i < type->GetNumMemberFuncs(); ++i) {
					if (it[i].func && _stricmp(it[i].func->GetName().c_str(), fn.c_str()) == 0) {
						return true;
					}
				}
			}
			return false;
		}

		// a call on another mod's script object, as DoM's Papyrus made it. HSH NG's latent natives answer later, so the
		// code after the call (a_then, may be empty) waits for the result and runs on the main thread. A call the VM
		// refuses (no object, no such method) answers None at once, as the Papyrus call did.
		void CallScript(const Object& a_object, const char* a_fn, std::vector<RE::BSScript::Variable> a_args, std::function<void(RE::BSScript::Variable)> a_then)
		{
			auto*                                                    vm = Vm::Get();
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> then;
			if (a_then) {
				then = Vm::OnResult([a_then](RE::BSScript::Variable a_result) {
					SKSE::GetTaskInterface()->AddTask([a_then, a_result]() { a_then(a_result); });  // the answer comes on the VM thread
				});
			}
			auto object = a_object;
			if (!vm || !object || !HasMethod(object, a_fn) || !vm->DispatchMethodCall(object, RE::BSFixedString(a_fn), new VarArgs(std::move(a_args)), then)) {
				logger::warn("core: Home Sweet Home call {}.{} not made (no script object or no such function)",
					a_object && a_object->GetTypeInfo() ? a_object->GetTypeInfo()->GetName() : "None", a_fn);
				if (a_then) {
					a_then(RE::BSScript::Variable{});
				}
			}
		}

		// RaceSex menu closed: the player's identity (C 1268 OnMenuClose -> DOMPlayerAlias.UpdatePlayerIdentity)
		class MenuSink final : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
		{
		public:
			RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* a_event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
			{
				if (a_event && !a_event->opening && a_event->menuName == RE::RaceSexMenu::MENU_NAME) {
					SKSE::GetTaskInterface()->AddTask([] {
						if (CallAlias(PlayerAlias(), "DOM_PlayerAlias", "UpdatePlayerIdentity", {})) {
							logger::info("core: race menu closed - DOM_PlayerAlias.UpdatePlayerIdentity");
						}
					});
				}
				return RE::BSEventNotifyControl::kContinue;
			}
		};

		RE::BSTSmartPointer<RE::BSScript::Object> MindScript(RE::BGSRefAlias* a_alias) { return ScriptOn(a_alias, "DOM_Mind"); }
	}

	// ================================================================================================== public API
	bool IsASlave(RE::Actor* a_actor)  // C 3627 (DOM_Core.isASlave itself is Captivity's: the player's captives)
	{
		if (!a_actor) {
			return false;
		}
		return Registry::In(a_actor, "DOMPlayerSlaveFaction") || Registry::In(a_actor, "DOMNotPlayerSlaveFaction") || IsPahSlave(a_actor) || IsZazSlave(a_actor) ||
		       IsAHouseSlave(a_actor) || IsHshNpcSlave(a_actor) || IsAygasSlave(a_actor);
	}

	bool IsASlaver(RE::Actor* a_actor)  // C 3664
	{
		return a_actor && (Registry::In(a_actor, "DOMNotPlayerSlaverFaction") || IsPahSlaver(a_actor) || IsZazSlaver(a_actor) ||
							  Registry::In(a_actor, "DOMPlayerSlaverFaction"));
	}

	void ReleaseFromCart(RE::Actor* a_actor)  // C 3105
	{
		auto* cart = SoftForms().slaveCart;  // C 1459-1463: PAHSCCore, None without PAH Slave Cart
		if (!cart || !a_actor) {
			return;
		}
		Vm::CallMethod(cart, "pahscCoreScript", "RemoveActorFromTransport", Vm::Callback{}, a_actor);  // C 3109
		logger::info("cart: {} {:08X} - the PAH slave cart asked to let her off (RemoveActorFromTransport)", a_actor->GetDisplayFullName(), a_actor->GetFormID());
	}

	// --- Home Sweet Home NG -------------------------------------------------------------------------------------------
	bool HasHsh() { return SoftForms().hshStorage != nullptr; }

	bool IsHshHouseSlave(RE::Actor* a_actor) { return IsAHouseSlave(a_actor); }

	RE::TESFaction* HshKnockedOutFaction() { return SoftForms().hshKnockedOut; }

	void HshCampAt(RE::TESObjectCELL* a_cell, std::function<void(RE::BGSRefAlias*)> a_then)
	{
		const auto portable = HshStorageSub("PortableFunctions");  // A 6206 / 6227 DOM01.HSHStorage.PortableFunctions
		if (!portable || !a_cell) {
			a_then(nullptr);
			return;
		}
		// PAHOPortable.HoldingCellrefForCell is a plain getter in HSH NG; the answer still comes through the VM
		CallScript(portable, "HoldingCellrefForCell", { Var(a_cell) }, [a_then](RE::BSScript::Variable a_camp) {
			a_then(a_camp.IsObject() && a_camp.GetObject() ? a_camp.Unpack<RE::BGSRefAlias*>() : nullptr);
		});
	}

	void HshStandGuard(RE::Actor* a_guard)
	{
		if (a_guard) {
			CallScript(HshStorageSub("PortableFunctions"), "StandGuard", { Var(a_guard) }, {});
		}
	}

	void HshRegisterInCell(RE::Actor* a_slave, RE::TESObjectCELL* a_cell, std::function<void()> a_then)
	{
		const auto flexi = HshScript(SoftForms().hshFlexi, "PHHSHFlexiStorage");
		if (!flexi || !a_slave || !a_cell) {
			a_then();
			return;
		}
		logger::info("core: {} {:08X} - Home Sweet Home registers her in the camp of cell {:08X} (RegisterInSpecifiedCell)", Name(a_slave),
			a_slave->GetFormID(), a_cell->GetFormID());
		CallScript(flexi, "RegisterInSpecifiedCell", { Var(a_slave), Var(a_cell) }, [a_then](RE::BSScript::Variable) { a_then(); });
	}

	bool HshTransferBusy()
	{
		auto* q = SoftForms().hshStorage;
		auto* prop = q ? Vm::Property(q, "PHHSHStorageFunctions", "TransferInProgress") : nullptr;
		return prop && prop->IsBool() && prop->GetBool();
	}

	bool IsAPlayerSlave(RE::Actor* a_actor)  // C 3553
	{
		return a_actor && (Registry::In(a_actor, "DOMPlayerSlaveFaction") || Pah::IsPlayerSlave(a_actor) || IsAHouseSlave(a_actor));
	}

	std::string SlaveType(RE::Actor* a_actor)  // C 3690 GetSlaveType
	{
		if (!a_actor) {
			return "";
		}
		if (Pah::IsPlayerSlave(a_actor)) {
			return "PAH slave";
		}
		if (Registry::In(a_actor, "DOMActionOnDuty") && IsAnActor(a_actor)) {
			if (const auto* s = ActorAlias::Find(a_actor); s && !s->onDutyString.empty()) {
				return s->onDutyString;
			}
		}
		if (Registry::In(a_actor, "DOMPlayerSlaveFaction")) {
			std::string title = "Player's ";
			const int   rank = ManagerRank(a_actor);
			if (rank == 102) {
				title += "camp ";
			} else if (rank == 100) {
				title += "house ";
			}
			return title + (Registry::Rank(a_actor, "DOMPlayerSlaveFaction") == 2 ? "trainer" : "slave");
		}
		if (IsAHouseSlave(a_actor)) {
			return "HSH slave";
		}
		if (IsAygasSlave(a_actor)) {
			return "AYGAS slave";
		}
		if (IsZazSlave(a_actor)) {
			return "ZAZ slave";
		}
		if (IsASlave(a_actor)) {
			return Registry::Rank(a_actor, "DOMNotPlayerSlaveFaction") == 2 ? "Slave trainer" : "Slave";
		}
		if (Registry::In(a_actor, "DOMPlayerSlaverFaction")) {
			const auto* base = a_actor->GetActorBase();
			return base && base->GetSex() == RE::SEX::kFemale ? "Mistress" : "Master";
		}
		if (IsASlaver(a_actor)) {
			// DoM bug, fixed: a slaver was told "Slave" / "Slave trainer" (C 3739-3745, the slave branch copied)
			return Registry::Rank(a_actor, "DOMNotPlayerSlaveFaction") == 2 ? "Slave trainer" : "Slaver";
		}
		if (Registry::In(a_actor, "DOMActorInTransfer")) {
			const int rank = Registry::Rank(a_actor, "DOMActorInTransfer");
			return rank >= 100 ? "Being transferred to HSH" : rank >= 50 ? "Being transferred to AYGAS" : "Being transferred to DOM";
		}
		return "Free person";
	}

	int RelationshipToPlayer(RE::Actor* a_actor)
	{
		if (auto* m = MindOf(a_actor)) {
			return m->GetRelationshipRankPlayer();
		}
		return BaseRelationship(a_actor, Player());
	}

	void SetRelationshipToPlayer(RE::Actor* a_actor, int a_rank)
	{
		if (!a_actor) {
			return;
		}
		if (auto* m = MindOf(a_actor)) {
			m->SetRelationshipRankPlayer(a_rank);
			return;
		}
		if (!OwnBase(a_actor)) {
			logger::info("core: relationship of {} {:08X} to the player not written ({}): its base is shared with other NPCs", Name(a_actor), a_actor->GetFormID(), a_rank);
			return;
		}
		RE::Actor* player = Player();
		Vm::CallNative(a_actor, "SetRelationshipRank", Vm::Callback{}, std::move(player), static_cast<std::int32_t>(std::clamp(a_rank, -4, 4)));
	}

	int GetMaxRelationship(RE::Actor* a_actor)  // C 3842
	{
		const auto* base = a_actor ? a_actor->GetActorBase() : nullptr;
		const int   sex = base && base->GetSex() == RE::SEX::kFemale ? 1 : 0;
		if (sex == MindT::player_GetPlayerSex() % 2) {
			return Settings::Bool("SameSexToggle") ? 4 : 3;
		}
		return Settings::Bool("OppositeSexToggle") ? 4 : 3;
	}

	void SetMinRelationship(RE::Actor* a_actor)  // C 3855
	{
		const int rank = RelationshipToPlayer(a_actor);
		if (a_actor && rank <= 0) {
			SetRelationshipToPlayer(a_actor, rank + 1);
		}
	}

	void IncrementRelationship(RE::Actor* a_actor)  // C 3862
	{
		if (!a_actor) {
			return;
		}
		const int rank = RelationshipToPlayer(a_actor);
		if (rank >= 4) {
			return;
		}
		if (rank < 3) {
			SetRelationshipToPlayer(a_actor, rank + 1);
			return;
		}
		// at rank 3 feelings first, else a training check
		if (Registry::Rank(a_actor, "DOMLoveDesire") > 0 || Registry::Rank(a_actor, "DOMLoveFascination") > 0 || Registry::Rank(a_actor, "DOMLoveAdmiration") > 0) {
			SetRelationshipToPlayer(a_actor, rank + 1);
			return;
		}
		const int stats = std::max(Registry::Rank(a_actor, "DOMTrainSubmission"), 0) + std::max(Registry::Rank(a_actor, "DOMTrainHumiliation"), 0) +
		                  std::max(Registry::Rank(a_actor, "DOMTrainRespect"), 0);
		// DoM bug, fixed: DoM rolled RandomInt() * 300 (0..30000) against a sum of at most 300 (C 3878), so the check
		// almost never passed; the intended roll is a fraction of 300
		if (RandomFloat() * 300.0f < static_cast<float>(stats)) {
			SetRelationshipToPlayer(a_actor, rank + 1);
		}
	}

	void ChatNpcTraits(RE::Actor* a_target, RE::TESFaction* a_control, int a_trait, float a_base, int a_rel)  // C 4106 DOMInfoTraitsMod
	{
		if (MindT::core_bool("staticTraitsChat")) {
			ChatNpcTraining(a_target, a_control, a_trait, a_base, a_rel);
			return;
		}
		NpcTraitsAdjust(a_target, a_control, a_trait, a_base, a_rel);
	}

	void ChatNpcTraining(RE::Actor* a_target, RE::TESFaction* a_control, int a_stat, float a_base, int a_rel)  // C 4118 DOMInfoTrainingMod
	{
		if (Pah::IsPlayerSlave(a_target)) {  // DOMPAH.InfoTrainingAdjust (Pah.cpp)
			CallQuest("DOM_PAH", "InfoTrainingAdjust", { Var(a_target), Var(a_control), Var(static_cast<std::int32_t>(a_stat)), Var(a_base), Var(static_cast<std::int32_t>(a_rel)) });
			return;
		}
		NpcTrainingAdjust(a_target, a_control, a_stat, a_base, a_rel);
	}

	int NpcTrainingRandom(RE::Actor* a_target, float a_amount)  // C 4286 DOMNPCTrainingRandom
	{
		if (!a_target) {
			return 0;
		}
		if (auto* m = MindOf(a_target)) {
			return m->TrainRandom(a_amount);
		}
		Personality::Ensure(a_target);
		Personality::ReadTrainingFromJson(a_target);
		const float xs[6] = { Facet(a_target, "humility"), Facet(a_target, "fearfulness"), Facet(a_target, "naivety"), Facet(a_target, "forgiveness"),
			Facet(a_target, "prudent"), Facet(a_target, "discipline") };
		const float sum = xs[0] + xs[1] + xs[2] + xs[3] + xs[4] + xs[5];
		const float x = RandomFloat() * sum;
		int         trait = 5;
		float       acc = 0.0f;
		for (int i = 0; i < 6; ++i) {
			acc += xs[i];
			if (x < acc) {
				trait = i;
				break;
			}
		}
		const Trait* t = &kTraining[trait];
		float        level = 0.0f, multiplier = 1.0f;
		TrainingStep(a_target, trait, t, level, multiplier);
		// DoM bug, fixed: DoM divided the facet modifier (about 1, Personality FacetToModifier) by 100 here (C 4373) as
		// if it were a percentage, so every random training gave exactly the minimum of 1; the modifier is used as
		// DOMInfoNPCTrainingAdjust uses it
		float amount = multiplier * Facet(a_target, t->facet) * a_amount + 0.5f;
		amount = std::max(amount, 1.0f);
		level = std::clamp(level + amount, 0.0f, 100.0f);
		Registry::SetRank(a_target, t->faction, static_cast<int>(level));
		return trait;
	}

	// ====================================================================================================== Define
	void Define()
	{
		const auto Co = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Core", a_fn, std::move(a_handler)); };

		// --- start-up and engine events (C 1214-1571) -------------------------------------------------------------
		// The start-up is native (main.cpp OnGame -> CoreLib::OnGame); these entry points run the same work, which
		// is idempotent. The RaceSex wait loops and the "save and reload" message box have no meaning here.
		Co("OnInit", [](C&) { logger::info("core: DOM_Core.OnInit - the start-up is native"); });
		for (const char* name : { "OnPlayerLoadGame", "OnGameReload", "OnBootstrap", "OnPlayerLoadInit", "OnPlayerLoadReInit", "Initialize" }) {
			Shim::On("DOM_Core", name, [name](C&) { Initialize(name); });
		}
		// DoM's OnUpdate only re-registered itself (C 1559): nothing registers DOM_Core for updates here
		Shim::Quiet("DOM_Core", "OnUpdate");
		Co("OnMenuOpen", [](C&) {});  // C 1262: a log line only
		Co("OnMenuClose", [](C& c) {  // C 1268 (also done by the native RaceSex menu sink of Install)
			if (c.Arg<std::string>(0) == "RaceSex Menu") {
				CallAlias(PlayerAlias(), "DOM_PlayerAlias", "UpdatePlayerIdentity", {});
			}
		});
		Co("DisplayGameMessage", [](C&) {});  // C 1287. Deviation: no "DOM Initialization successful ... save and reload" box (no Papyrus start-up to wait for)
		Co("isOnDOMInit", [](C& c) { c.Return(false); });  // C 1530: the native start-up never runs inside a Papyrus call
		Co("ReCheck", [](C&) {  // C 1535: the managers check their aliases again (each its own native handler)
			// C 1534 recheck_is_done is a script variable: a new game starts without it. A process-wide flag ran the
			// check once per run of the game exe only (audit 17). Deviation: reset with every game (OnGame) - DoM's flag
			// was saved, so a save that had run the check skipped it; the check only re-reads the aliases, once more
			// after a load is harmless, and the flag cannot be saved here
			if (g_recheckDone) {
				return;
			}
			g_recheckDone = true;
			CallAlias(PlayerAlias(), "DOM_PlayerAlias", "RetrieveSkills", {});
			CallQuest("DOM_SlaverManager", "ReCheck", {});
			CallQuest("DOM_SlaveManager", "ReCheck", {});
		});
		Co("ClearAliases", [](C& c) {  // C 1548
			auto* actor = c.Arg<RE::Actor*>(0);
			if (!actor) {
				return;
			}
			const auto ids = Forms::PropAliasIDs("DOM_Core", "fSlave");
			if (auto* f = ids.empty() ? nullptr : AliasOf(Forms::Home("DOM_Core"), ids.front()); f && f->GetActorReference() == actor) {
				CallAlias(f, "ReferenceAlias", "Clear", {});
			}
			CallQuest("DOM_Core", "NPCClearForceGreet", { Var(actor) });
			CallQuest("DOM_SlaverManager", "ClearAliases", { Var(actor) });
			CallQuest("DOM_SlaveManager", "ClearAliases", { Var(actor) });
			CallQuest("DOM_Keys", "ClearAliases", { Var(actor) });
		});
		Co("GetVersion", [](C& c) {  // C 1214
			auto* version = Forms::Get<RE::TESGlobal>("DOM_Version");
			c.Return(static_cast<std::int32_t>(version ? version->value : 0.0f));
		});

		// --- followers (C 717-776) --------------------------------------------------------------------------------
		for (const char* name : { "SetFollowCounters", "SetFollowersMainGenderType", "AddSlaveFollower", "RemoveSlaveFollower" }) {
			Shim::On("DOM_Core", name, [](C&) { SetFollowCounters(); });
		}

		// --- the player's ledger and skills (C 782-822) ----------------------------------------------------------
		for (const auto& [fn, target] : { std::pair{ "PlayerHasSold", "HasSold" }, std::pair{ "PlayerHasSoldAtAuction", "HasSoldAtAuction" },
				 std::pair{ "PlayerHasBought", "HasBought" }, std::pair{ "PlayerHasBoughtAtAuction", "HasBoughtAtAuction" } }) {
			const char* to = target;
			Co(fn, [to](C& c) { CallAlias(PlayerAlias(), "DOM_PlayerAlias", to, { ArgCopy(c, 0) }); });
		}
		// the legacy __skill_* of DOM_Core: the player's skills are the player's mind (DOM_PlayerAlias.GetSkill*)
		for (const auto& [fn, index] : { std::pair{ "RetrieveSkillEnforcer", 0 }, std::pair{ "RetrieveSkillPersuader", 1 }, std::pair{ "RetrieveSkillDepraver", 2 },
				 std::pair{ "RetrieveSkillPredator", 3 }, std::pair{ "RetrieveSkillSlaver", 4 }, std::pair{ "RetrieveSkillDeceiver", 5 } }) {
			const auto i = static_cast<std::size_t>(index);
			Co(fn, [i](C& c) { c.Return(MindT::player_GetSkills()[i]); });
		}
		Co("GetFeeForRecruiting", [](C& c) {  // C 1037 (DOMThugHire / DOMThugOffer)
			auto* target = c.Arg<RE::Actor*>(0);
			if (!target) {
				c.Return(std::int32_t{ -1 });
				return;
			}
			const int rel = RelationshipToPlayer(target);
			if (rel >= 4) {
				c.Return(std::int32_t{ 0 });  // lovers join for free
				return;
			}
			const int rank = Registry::Rank(target, "DOMPotentialSlaverFaction");
			if (rank <= 0) {
				c.Return(std::int32_t{ -1 });
				return;
			}
			const int amount = rank * 100;
			c.Return(static_cast<std::int32_t>(rel > 1 ? amount / rel : rel < 0 ? amount * -1 * rel : amount));
		});
		Co("IsWeaponCaptureAllowed", [](C& c) { c.Return(IsWeaponCaptureAllowed(c.Arg<RE::Actor*>(0))); });  // C 1055 (DOMMagicSpellBound)

		// --- faction lists and the kink filter (C 1111-1158) -----------------------------------------------------
		Co("GetHEXACOFactionByIndex", [](C& c) { c.Return(FactionAt("DOMListHEXACOFactions", c.Arg<std::int32_t>(0))); });
		Co("GetTrainingFactionByIndex", [](C& c) { c.Return(FactionAt("DOMListTrainingFactions", c.Arg<std::int32_t>(0))); });
		Co("GetCounterFactionByIndex", [](C& c) { c.Return(FactionAt("DOMListCounterFactions", c.Arg<std::int32_t>(0))); });
		Co("GetVirginFactionByIndex", [](C& c) { c.Return(FactionAt("DOMListVirginFactions", c.Arg<std::int32_t>(0))); });
		// Deviation: the filter is kept (and read back by the MCM getters) but DOM_Core.FilterKink is Personality's,
		// which allows every kink (the per-kink MCM filter is not part of the settings menu)
		Co("SetFilterKink", [](C& c) {  // C 1149
			KinksInit();
			const int kink = c.Arg<std::int32_t>(0);
			if (kink < 1 || kink > 126) {
				return;
			}
			(c.Arg<std::int32_t>(1) % 2 == 0 ? g_kinksMale : g_kinksFemale)[static_cast<std::size_t>(kink)] = c.Arg<bool>(2);
		});
		Co("get:kinksFilterFemale", [](C& c) {
			KinksInit();
			c.Return(std::vector<bool>(g_kinksFemale.begin(), g_kinksFemale.end()));
		});
		Co("get:kinksFilterMale", [](C& c) {
			KinksInit();
			c.Return(std::vector<bool>(g_kinksMale.begin(), g_kinksMale.end()));
		});

		// --- actors (C 1573-1674, 2747-2823, 3009) ---------------------------------------------------------------
		Co("GetActorType", [](C& c) { c.Return(static_cast<std::int32_t>(ActorType(c.Arg<RE::Actor*>(0)))); });
		Co("GetActorRace", [](C& c) { c.Return(static_cast<std::int32_t>(ActorRace(c.Arg<RE::Actor*>(0)))); });
		Co("GetActorGender", [](C& c) {  // C 1638
			auto* actor = c.Arg<RE::Actor*>(0);
			if (!actor) {
				c.Return(std::int32_t{ 0 });
				return;
			}
			if (Registry::In(actor, "DOMActorGender")) {
				c.Return(static_cast<std::int32_t>(Registry::Rank(actor, "DOMActorGender")));
				return;
			}
			int sex = Sex::GetGender(actor);
			if (c.Arg<std::int32_t>(1) != 0) {
				sex += 2;  // creature or animal
			}
			Registry::SetRank(actor, "DOMActorGender", sex);
			c.Return(static_cast<std::int32_t>(sex));
		});
		Co("GetActorGenderByString", [](C& c) {  // C 1654
			auto*       actor = c.Arg<RE::Actor*>(0);
			const auto  gender = c.Arg<std::string>(1);
			const auto* base = actor ? actor->GetActorBase() : nullptr;
			const int   own = base && base->GetSex() == RE::SEX::kFemale ? 1 : 0;
			const auto  is = [&](const char* a_text) { return Personality::Data::Same(gender, a_text); };
			int         sex = is("male") ? 0 : is("female") ? 1 : is("treat as male") ? 4 : is("treat as female") ? 5 : is("other") ? 6 + own : own;
			if (c.Arg<std::int32_t>(2) != 0 && sex < 6) {
				sex += 2;
			}
			c.Return(static_cast<std::int32_t>(sex));
		});
		Co("GetMindFromActor", [](C& c) {  // C 2747: the DOM_Mind of the same alias
			auto& var = c.ArgVar(0);
			auto* policy = c.vm.GetObjectHandlePolicy();
			RE::BGSRefAlias* alias = nullptr;
			if (var.IsObject() && var.GetObject() && policy) {
				alias = static_cast<RE::BGSRefAlias*>(policy->GetObjectForHandle(RE::BGSRefAlias::VMTYPEID, var.GetObject()->GetHandle()));
			}
			c.ReturnScript(MindScript(alias));
		});
		Co("GetActorMind", [](C& c) {  // C 2754
			auto* actor = c.Arg<RE::Actor*>(0);
			auto* alias = actor == Player() ? PlayerAlias() : SlaveAlias(actor);
			if (!alias) {
				alias = SlaverAlias(actor);
			}
			c.ReturnScript(MindScript(alias));
		});
		Co("ClearSelectedActor", [](C&) {});  // C 2766: DoM's one-entry lookup cache; the lookups here have none
		// C 2772: a trace of the Home Sweet Home cell of a slave, logged only, called by nothing
		Shim::Quiet("DOM_Core", "CheckDistanceToCell");
		Co("GetActorFromBase", [](C& c) {  // C 2802: DOM02 then DOM01
			auto* base = c.Arg<RE::TESNPC*>(0);
			if (!base) {
				c.Return(static_cast<RE::Actor*>(nullptr));
				return;
			}
			for (const auto id : Registry::Captives()) {
				if (auto* actor = RE::TESForm::LookupByID<RE::Actor>(id); actor && actor->GetActorBase() == base) {
					c.Return(actor);
					return;
				}
			}
			auto* home = Forms::Home("DOM_SlaverManager");
			for (const auto& slots : Forms::AliasSlots("DOM_Actor")) {
				if (slots.quest != home) {
					continue;
				}
				for (const auto id : slots.aliases) {
					auto* alias = AliasOf(slots.quest, static_cast<std::int32_t>(id));
					if (auto* actor = alias ? alias->GetActorReference() : nullptr; actor && actor->GetActorBase() == base) {
						c.Return(actor);
						return;
					}
				}
			}
			c.Return(static_cast<RE::Actor*>(nullptr));
		});
		Co("GetSlaver", [](C& c) {  // C 3009
			auto* actor = c.Arg<RE::Actor*>(0);
			if (!actor || !Registry::In(actor, "DOMPlayerSlaverFaction")) {
				c.ReturnScript(nullptr);
				return;
			}
			c.ReturnScript(ScriptOn(actor == Player() ? PlayerAlias() : SlaverAlias(actor), "DOM_Actor"));
		});

		// --- extra slave managers (C 2724-2745) -------------------------------------------------------------------
		Co("GetSlaveManagerIndex", [](C& c) {
			auto* quest = QuestOfScript(c, 0);
			// DoM bug, fixed: DoM's loop never advanced idx (C 2726-2731): it looped forever unless the first one matched
			for (std::size_t i = 0; quest && i < g_extraManagers.size(); ++i) {
				if (g_extraManagers[i] == quest->GetFormID()) {
					c.Return(static_cast<std::int32_t>(i + 1));
					return;
				}
			}
			c.Return(std::int32_t{ -1 });
		});
		Co("AddSlaveManager", [](C& c) {
			auto* quest = QuestOfScript(c, 0);
			if (!quest || g_extraManagers.size() >= 16) {
				c.Return(std::int32_t{ -1 });
				return;
			}
			// Deviation: an extra manager is remembered (index, DOM_NumberOfExtraMng) but its slaves are not looked up
			// through it (the lookups here are native and know only DoM's own slots)
			g_extraManagers.push_back(quest->GetFormID());
			if (auto* g = Forms::Get<RE::TESGlobal>("DOM_NumberOfExtraMng")) {
				g->value = static_cast<float>(g_extraManagers.size());
			}
			logger::info("core: extra slave manager {:08X} registered (index {})", quest->GetFormID(), g_extraManagers.size());
			c.Return(static_cast<std::int32_t>(g_extraManagers.size()));
		});
		Co("get:DOMExtraMng", [](C& c) { c.ReturnDefault(); });  // no DOM_SlaveManager[] of other mods is kept (see AddSlaveManager)

		// --- Home Sweet Home / slave cart (C 2910-2948, 3105) ------------------------------------------------------
		// The fragments DOMSlaveTransferToHSH / ToHSHome / BackToDOM / BackToPAH call these. DoM's LogTrace of
		// HSHStorage.GetSlaveManagerShortName() (C 2915 / 2924 / 2933 / 2944) is a log line only (HSH 1.33b has no such
		// function): a log line of our own instead.
		Co("DOMToHSH", [](C& c) {  // C 2910: HSHFlexi.RegisterInCell - into the HSH camp / cell of the cell she stands in
			auto* actor = c.Arg<RE::Actor*>(0);
			if (!HshMissing(SoftForms().hshFlexi)) {
				logger::info("core: DOMToHSH {:08X} - Home Sweet Home registers her in its cell here", actor ? actor->GetFormID() : 0);
				CallScript(HshScript(SoftForms().hshFlexi, "PHHSHFlexiStorage"), "RegisterInCell", { Var(actor) }, {});
			}
		});
		Co("DOMToHSHome", [](C& c) {  // C 2919: tested HSHFlexi as DoM did, then HSHStorage.RegisterInHomeCell
			auto* actor = c.Arg<RE::Actor*>(0);
			if (!HshMissing(SoftForms().hshFlexi)) {
				logger::info("core: DOMToHSHome {:08X} - Home Sweet Home registers her in its home cell", actor ? actor->GetFormID() : 0);
				CallScript(HshScript(SoftForms().hshStorage, "PHHSHStorageFunctions"), "RegisterInHomeCell", { Var(actor) }, {});
			}
		});
		// C 2928 HSHToDOM / 2939 HSHToPAH: HSHStorage.TaskMaster.DismissTaskmaster, and when it has returned (C 2935-2936,
		// one Papyrus stack: the order is kept) HSHStorage.DeregisterFromWhiteRunToDOM / ToPAH.
		for (const auto& [fn, target] : { std::pair{ "HSHToDOM", "DeregisterFromWhiteRunToDOM" }, std::pair{ "HSHToPAH", "DeregisterFromWhiteRunToPAH" } }) {
			const char* name = fn;
			const char* to = target;
			Co(fn, [name, to](C& c) {  // registered by the loop variable fn: the form tools\unhandled.py recognises
				if (HshMissing(SoftForms().hshStorage)) {
					return;
				}
				auto*            actor = c.Arg<RE::Actor*>(0);
				const RE::FormID id = actor ? actor->GetFormID() : 0;
				const auto       storage = HshScript(SoftForms().hshStorage, "PHHSHStorageFunctions");
				if (!actor) {
					return;
				}
				if (!HasMethod(storage, to)) {
					// Deviation: Home Sweet Home NG has no DeregisterFromWhiteRunToPAH (Paradise Halls is gone from it).
					// DoM dismissed the taskmaster and then hit a Papyrus error, which left her an HSH slave without her
					// taskmaster post: nothing is done here.
					logger::warn("core: {} {:08X} - Home Sweet Home NG has no {}; nothing done", name, id, to);
					return;
				}
				logger::info("core: {} {:08X} - DismissTaskmaster, then {}", name, id, to);
				CallScript(HshStorageSub("TaskMaster"), "DismissTaskmaster", { Var(actor) }, [storage, to, id](RE::BSScript::Variable) {
					if (auto* a = RE::TESForm::LookupByID<RE::Actor>(id)) {
						CallScript(storage, to, { Var(a) }, {});
					}
				});
			});
		}
		Co("ReleaseFromCart", [](C& c) { ReleaseFromCart(c.Arg<RE::Actor*>(0)); });

		// --- releases (C 3032-3201): other mods and DOMQuestEndSlave call these ---------------------------------
		const auto aliasArg = [](C& c) { return c.Arg<RE::BGSRefAlias*>(0); };
		Co("ReleaseAlias", [aliasArg](C& c) { ReleaseAlias(aliasArg(c)); });
		Co("ReleaseSlaveAlias", [aliasArg](C& c) { ReleaseSlaveAlias(aliasArg(c)); });
		Co("ReleaseNotPlayerSlaveAlias", [aliasArg](C& c) { ReleaseNotPlayerSlaveAlias(aliasArg(c)); });
		Co("ReleaseSlaverAlias", [aliasArg](C& c) { ReleaseSlaverAlias(aliasArg(c)); });
		Co("ReleaseActor", [](C& c) { c.Return(ReleaseActor(c.Arg<RE::Actor*>(0))); });
		Co("ReleaseSlave", [](C& c) { c.Return(ReleaseSlave(c.Arg<RE::Actor*>(0))); });
		Co("ReleaseNotPlayerSlave", [](C& c) { c.Return(ReleaseNotPlayerSlave(c.Arg<RE::Actor*>(0))); });
		Co("ReleaseSlaver", [](C& c) { c.Return(ReleaseSlaver(c.Arg<RE::Actor*>(0))); });

		// --- the player's spells, perks, slap tool (C 2628-2721, 3260) -------------------------------------------
		Co("RegisterSpells", [](C&) { RegisterSpells(true); });
		Co("RegisterPerks", [](C&) { RegisterPerks(true); });
		Co("UnregisterPerks", [](C&) { RegisterPerks(false); });
		Co("CheckPlayersEquipment", [](C&) { CheckPlayersEquipment(); });

		// --- places, items (C 3296-3551) -------------------------------------------------------------------------
		Co("IsWithPlayer", [](C& c) { c.Return(WithPlayer(c.Arg<RE::Actor*>(0), c.Arg<float>(1))); });
		Co("IsObjectWithPlayer", [](C& c) { c.Return(WithPlayer(c.Arg<RE::TESObjectREFR*>(0), c.Arg<float>(1))); });
		Co("IsTogetherWith", [](C& c) { c.Return(TogetherWith(c.Arg<RE::TESObjectREFR*>(0), c.Arg<RE::TESObjectREFR*>(1), c.Arg<float>(2))); });
		Co("isInDungeon", [](C& c) { c.Return(IsInDungeon(c.Arg<RE::BGSLocation*>(0))); });
		Co("isInCity", [](C& c) { c.Return(IsInCity(c.Arg<RE::BGSLocation*>(0))); });
		Co("isAJail", [](C& c) { c.Return(IsAJail(c.Arg<RE::TESObjectREFR*>(0))); });
		Co("IsWorkplaceBusy", [](C& c) {  // C 3414: another captive works at this place
			auto* worker = ScriptActor(c, 0);
			auto* place = c.Arg<RE::TESObjectREFR*>(1);
			if (!worker || !place) {
				c.Return(false);
				return;
			}
			// slaves and slavers (DoM bug, fixed: C 3419 looked at DOM02 only - see ActorBehaviours WorkplaceBusy)
			auto ids = Registry::Captives();
			const auto slavers = Registry::SlaverIDs();
			ids.insert(ids.end(), slavers.begin(), slavers.end());
			for (const auto id : ids) {
				if (id == worker->GetFormID()) {
					continue;
				}
				if (const auto* s = ActorAlias::Find(id); s && s->workplace == place->GetFormID()) {
					c.Return(true);
					return;
				}
			}
			c.Return(false);
		});
		Co("IsANarcotic", [](C& c) { c.Return(IsANarcotic(c.Arg<RE::TESForm*>(0))); });
		Co("FindAlcoholInInventory", [](C& c) { c.Return(FindAlcohol(c.Arg<RE::Actor*>(0))); });
		Co("GetFormAlcoholLevel", [](C& c) { c.Return(FormAlcoholLevel(c.Arg<RE::TESForm*>(0))); });
		Co("UpdateAlcoholList", [](C&) { UpdateAlcoholList(); });
		Co("hasWaterKeyword", [](C& c) { c.Return(HasWaterKeyword(c.Arg<RE::TESForm*>(0))); });

		// --- who is who (C 3553-3688) ------------------------------------------------------------------------------
		Co("isAPlayerSlave", [](C& c) { c.Return(IsAPlayerSlave(c.Arg<RE::Actor*>(0))); });
		Co("isAPlayerSlaver", [](C& c) {
			auto* a = c.Arg<RE::Actor*>(0);
			c.Return(a != nullptr && Registry::In(a, "DOMPlayerSlaverFaction"));
		});
		Co("isAHouseSlave", [](C& c) { c.Return(IsAHouseSlave(c.Arg<RE::Actor*>(0))); });
		Co("isFleeing", [](C& c) { c.Return(IsFleeing(c.Arg<RE::Actor*>(0))); });
		Co("isAnActor", [](C& c) { c.Return(IsAnActor(c.Arg<RE::Actor*>(0))); });
		Co("isAnActorOrASlave", [](C& c) { c.Return(IsAnActorOrASlave(c.Arg<RE::Actor*>(0))); });
		Co("isATaskMistress", [](C& c) {  // C 3609: HSHStorage.TaskMasterFaction
			auto* actor = c.Arg<RE::Actor*>(0);
			auto* q = SoftForms().hshStorage;
			auto* prop = q ? Vm::Property(q, "PHHSHStorageFunctions", "TaskMasterFaction") : nullptr;
			auto* faction = prop ? prop->Unpack<RE::TESFaction*>() : nullptr;
			c.Return(actor && faction && Forms::InFaction(actor, faction));
		});
		Co("isASlaverOrPlayer", [](C& c) {
			auto* a = c.Arg<RE::Actor*>(0);
			c.Return(a != nullptr && (a == Player() || IsASlaver(a)));
		});
		Co("isASlaver", [](C& c) { c.Return(IsASlaver(c.Arg<RE::Actor*>(0))); });
		Co("isASlaverNotPlayer", [](C& c) {
			auto* a = c.Arg<RE::Actor*>(0);
			c.Return(a != nullptr && a != Player() && IsASlaver(a));
		});
		Co("GetSlaveType", [](C& c) { c.Return(SlaveType(c.Arg<RE::Actor*>(0))); });  // C 3690 (DOMTrainingInfoEffectScript)

		// --- relationship and the chat of an NPC without a mind (C 3842-3882, 4128-4553) -------------------------
		Co("GetMaxRelationShip", [](C& c) { c.Return(static_cast<std::int32_t>(GetMaxRelationship(c.Arg<RE::Actor*>(0)))); });
		Co("SetMinRelationShip", [](C& c) { SetMinRelationship(c.Arg<RE::Actor*>(0)); });
		Co("IncrementRelationShip", [](C& c) { IncrementRelationship(c.Arg<RE::Actor*>(0)); });
		Co("DOMInfoNPCTraitsAdjust", [](C& c) {
			NpcTraitsAdjust(c.Arg<RE::Actor*>(0), c.Arg<RE::TESFaction*>(1), c.Arg<std::int32_t>(2), c.Arg<float>(3), c.Arg<std::int32_t>(4));
		});
		Co("DOMInfoNPCTrainingAdjust", [](C& c) {
			NpcTrainingAdjust(c.Arg<RE::Actor*>(0), c.Arg<RE::TESFaction*>(1), c.Arg<std::int32_t>(2), c.Arg<float>(3), c.Arg<std::int32_t>(4));
		});
		Co("DOMNPCTrainingRandom", [](C& c) { c.Return(static_cast<std::int32_t>(NpcTrainingRandom(c.Arg<RE::Actor*>(0), c.Arg<float>(1)))); });

		// --- JSON tables (C 1897-2626) ------------------------------------------------------------------------------
		// The tables are read once at data load by their owners (Mind.cpp: reasons, Interactions.cpp: types,
		// PersonalityData: kink keys); DoM's Set* fillers have nothing left to do. DoM's last-read caches are gone,
		// and with them DoM bug, fixed: GetJSONPunishmentTrainingCheck tested the PRAISE cache key (C 2386), so it
		// could answer a stale entry.
		for (const char* name : { "SetJSONPraisingTypes", "SetJSONPunishmentTypes", "SetJSONPunishmentReasons", "SetJSONPraisingReasons" }) {
			Shim::On("DOM_Core", name, [](C&) {});
		}
		// kinks by index / key (Mind's KinkReasons reader)
		const auto kinkIdx = [](int a_index) { return ClampIndex(a_index, MindT::core_GetJSONNumberOfKinkReasons()); };
		Co("GetJSONKinkArousalModifierByIndex", [kinkIdx](C& c) { c.Return(MindT::core_GetJSONKinkArousalModifierByIndex(kinkIdx(c.Arg<std::int32_t>(0)))); });
		Co("GetJSONKinkTrainingValuesByIndex", [kinkIdx](C& c) { c.Return(MindT::core_GetJSONKinkTrainingValuesByIndex(kinkIdx(c.Arg<std::int32_t>(0)))); });
		Co("GetJSONKinkTrainingStatsByIndex", [kinkIdx](C& c) { c.Return(MindT::core_GetJSONKinkTrainingStatsByIndex(kinkIdx(c.Arg<std::int32_t>(0)))); });
		const auto kinkKey = [](C& c) { return Mind::ReasonIndexByKey(2, c.Arg<std::string>(0)); };
		Co("GetJSONKinkArousalModifier", [kinkKey](C& c) {
			const int i = kinkKey(c);
			c.Return(i >= 0 ? MindT::core_GetJSONKinkArousalModifierByIndex(i) : std::string{});
		});
		Co("GetJSONKinkTrainingValues", [kinkKey](C& c) {
			const int i = kinkKey(c);
			c.Return(i >= 0 ? MindT::core_GetJSONKinkTrainingValuesByIndex(i) : std::vector<float>{});
		});
		Co("GetJSONKinkTrainingStats", [kinkKey](C& c) {
			const int i = kinkKey(c);
			c.Return(i >= 0 ? MindT::core_GetJSONKinkTrainingStatsByIndex(i) : std::vector<std::string>{});
		});

		// punishment reasons (Mind's PunishmentReasons reader)
		const auto punishIdx = [](int a_index) { return ClampIndex(a_index, MindT::core_GetJSONNumberOfPunishmentReasons()); };
		Co("GetJSONNumberOfPunishmentReasons", [](C& c) { c.Return(static_cast<std::int32_t>(MindT::core_GetJSONNumberOfPunishmentReasons())); });
		Co("GetJSONPunishmentReasonIndexByName", [](C& c) { c.Return(static_cast<std::int32_t>(MindT::core_GetJSONPunishmentReasonIndexByName(c.Arg<std::string>(0)))); });
		Co("GetJSONPunishmentReasonNameByIndex", [punishIdx](C& c) {
			c.Return(MindT::core_GetJSONPunishmentReasonNameByIndex(punishIdx(c.Arg<std::int32_t>(0)), c.Arg<std::int32_t>(1)));
		});
		Co("GetJSONPunishmentReasonName", [](C& c) {
			const int i = Mind::ReasonIndexByKey(0, c.Arg<std::string>(0));
			c.Return(i >= 0 ? MindT::core_GetJSONPunishmentReasonNameByIndex(i, 1) : std::string{});
		});
		Co("GetJSONPunishmentReasonNameForMales", [](C& c) {
			const int i = Mind::ReasonIndexByKey(0, c.Arg<std::string>(0));
			c.Return(i >= 0 ? MindT::core_GetJSONPunishmentReasonNameByIndex(i, 0) : std::string{});
		});
		Co("GetJSONPunishmentTrainingCheckByIndex", [punishIdx](C& c) { c.Return(MindT::core_GetJSONPunishmentTrainingCheckByIndex(punishIdx(c.Arg<std::int32_t>(0)))); });
		Co("GetJSONPunishmentArousalModifierByIndex", [punishIdx](C& c) {
			c.Return(MindT::core_GetJSONPunishmentArousalModifierByIndex(punishIdx(c.Arg<std::int32_t>(0))));
		});
		Co("GetJSONPunishmentTrainingValuesByIndex", [punishIdx](C& c) {
			c.Return(MindT::core_GetJSONPunishmentTrainingValuesByIndex(punishIdx(c.Arg<std::int32_t>(0))));
		});
		Co("GetJSONPunishmentTrainingStatsByIndex", [punishIdx](C& c) {
			c.Return(MindT::core_GetJSONPunishmentTrainingStatsByIndex(punishIdx(c.Arg<std::int32_t>(0))));
		});
		Co("GetJSONPunishmentTrainingCheck", [](C& c) {
			const int i = Mind::ReasonIndexByKey(0, c.Arg<std::string>(0));
			c.Return(i >= 0 ? MindT::core_GetJSONPunishmentTrainingCheckByIndex(i) : std::string{});
		});
		Co("GetJSONPunishmentArousalModifier", [](C& c) {
			const int i = Mind::ReasonIndexByKey(0, c.Arg<std::string>(0));
			c.Return(i >= 0 ? MindT::core_GetJSONPunishmentArousalModifierByIndex(i) : std::string{});
		});
		Co("GetJSONPunishmentTrainingValues", [](C& c) {
			const int i = Mind::ReasonIndexByKey(0, c.Arg<std::string>(0));
			c.Return(i >= 0 ? MindT::core_GetJSONPunishmentTrainingValuesByIndex(i) : std::vector<float>{});
		});
		Co("GetJSONPunishmentTrainingStats", [](C& c) {
			const int i = Mind::ReasonIndexByKey(0, c.Arg<std::string>(0));
			c.Return(i >= 0 ? MindT::core_GetJSONPunishmentTrainingStatsByIndex(i) : std::vector<std::string>{});
		});

		// praise reasons (Mind's PraisingReasons reader)
		const auto praiseIdx = [](int a_index) { return ClampIndex(a_index, MindT::core_GetJSONNumberOfPraisingReasons()); };
		Co("GetJSONNumberOfPraisingReasons", [](C& c) { c.Return(static_cast<std::int32_t>(MindT::core_GetJSONNumberOfPraisingReasons())); });
		Co("GetJSONPraisingReasonIndexByName", [](C& c) { c.Return(static_cast<std::int32_t>(MindT::core_GetJSONPraisingReasonIndexByName(c.Arg<std::string>(0)))); });
		Co("GetJSONPraisingReasonNameByIndex", [praiseIdx](C& c) {
			c.Return(MindT::core_GetJSONPraisingReasonNameByIndex(praiseIdx(c.Arg<std::int32_t>(0)), c.Arg<std::int32_t>(1)));
		});
		Co("GetJSONPraisingReasonName", [](C& c) {
			const int i = Mind::ReasonIndexByKey(1, c.Arg<std::string>(0));
			c.Return(i >= 0 ? MindT::core_GetJSONPraisingReasonNameByIndex(i, 1) : std::string{});
		});
		Co("GetJSONPraisingReasonNameForMales", [](C& c) {
			const int i = Mind::ReasonIndexByKey(1, c.Arg<std::string>(0));
			c.Return(i >= 0 ? MindT::core_GetJSONPraisingReasonNameByIndex(i, 0) : std::string{});
		});
		Co("GetJSONPraisingTrainingCheckByIndex", [praiseIdx](C& c) { c.Return(MindT::core_GetJSONPraisingTrainingCheckByIndex(praiseIdx(c.Arg<std::int32_t>(0)))); });
		Co("GetJSONPraisingArousalModifierByIndex", [praiseIdx](C& c) {
			c.Return(MindT::core_GetJSONPraisingArousalModifierByIndex(praiseIdx(c.Arg<std::int32_t>(0))));
		});
		Co("GetJSONPraisingTrainingValuesByIndex", [praiseIdx](C& c) {
			c.Return(MindT::core_GetJSONPraisingTrainingValuesByIndex(praiseIdx(c.Arg<std::int32_t>(0))));
		});
		Co("GetJSONPraisingTrainingStatsByIndex", [praiseIdx](C& c) {
			c.Return(MindT::core_GetJSONPraisingTrainingStatsByIndex(praiseIdx(c.Arg<std::int32_t>(0))));
		});
		Co("GetJSONPraisingTrainingCheck", [](C& c) {
			const int i = Mind::ReasonIndexByKey(1, c.Arg<std::string>(0));
			c.Return(i >= 0 ? MindT::core_GetJSONPraisingTrainingCheckByIndex(i) : std::string{});
		});
		Co("GetJSONPraisingArousalModifier", [](C& c) {
			const int i = Mind::ReasonIndexByKey(1, c.Arg<std::string>(0));
			c.Return(i >= 0 ? MindT::core_GetJSONPraisingArousalModifierByIndex(i) : std::string{});
		});
		Co("GetJSONPraisingTrainingValues", [](C& c) {
			const int i = Mind::ReasonIndexByKey(1, c.Arg<std::string>(0));
			c.Return(i >= 0 ? MindT::core_GetJSONPraisingTrainingValuesByIndex(i) : std::vector<float>{});
		});
		Co("GetJSONPraisingTrainingStats", [](C& c) {
			const int i = Mind::ReasonIndexByKey(1, c.Arg<std::string>(0));
			c.Return(i >= 0 ? MindT::core_GetJSONPraisingTrainingStatsByIndex(i) : std::vector<std::string>{});
		});

		// punishment / praise types (Interactions' PunishmentTypes / PraisingTypes reader): by index (entry 0 for a bad
		// index, DoM's default without a table), by JSON key, by name (C 2023-2281)
		using T = Interactions::JsonType;
		for (const auto& [fn, punish, field, fallback] : { std::tuple{ "GetJSONPunishmentTypeNameByIndex", true, &T::name, "scold" },
				 std::tuple{ "GetJSONPunishmentTypeDescriptionByIndex", true, &T::desc, "" }, std::tuple{ "GetJSONPunishmentTypeTextByIndex", true, &T::text, "" },
				 std::tuple{ "GetJSONPunishmentTypeTatsByIndex", true, &T::tat, "" }, std::tuple{ "GetJSONPunishmentTypeTatsBoundedByIndex", true, &T::tatBounded, "" },
				 std::tuple{ "GetJSONPunishmentTypeAnimByIndex", true, &T::anim, "" }, std::tuple{ "GetJSONPunishmentTypeAnimBoundedByIndex", true, &T::animBounded, "" },
				 std::tuple{ "GetJSONPraisingTypeNameByIndex", false, &T::name, "scold" }, std::tuple{ "GetJSONPraisingTypeDescriptionByIndex", false, &T::desc, "" },
				 std::tuple{ "GetJSONPraisingTypeTextByIndex", false, &T::text, "tell" }, std::tuple{ "GetJSONPraisingTypeAnimByIndex", false, &T::anim, "" },
				 std::tuple{ "GetJSONPraisingTypeAnimBoundedByIndex", false, &T::animBounded, "" } }) {
			const bool             p = punish;
			std::string T::* const f = field;
			const char*            d = fallback;
			Co(fn, [p, f, d](C& c) { c.Return(TypeField(p, c.Arg<std::int32_t>(0), f, d)); });
		}
		for (const auto& [fn, punish, field] : { std::tuple{ "GetJSONPunishmentTypeName", true, &T::name }, std::tuple{ "GetJSONPunishmentTypeDescription", true, &T::desc },
				 std::tuple{ "GetJSONPunishmentTypeText", true, &T::text }, std::tuple{ "GetJSONPunishmentTypeTats", true, &T::tat },
				 std::tuple{ "GetJSONPunishmentTypeTatsBounded", true, &T::tatBounded }, std::tuple{ "GetJSONPunishmentTypeAnim", true, &T::anim },
				 std::tuple{ "GetJSONPunishmentTypeAnimBounded", true, &T::animBounded }, std::tuple{ "GetJSONPraisingTypeName", false, &T::name },
				 std::tuple{ "GetJSONPraisingTypeDescription", false, &T::desc }, std::tuple{ "GetJSONPraisingTypeText", false, &T::text },
				 std::tuple{ "GetJSONPraisingTypeAnim", false, &T::anim }, std::tuple{ "GetJSONPraisingTypeAnimBounded", false, &T::animBounded } }) {
			const bool             p = punish;
			std::string T::* const f = field;
			Co(fn, [p, f](C& c) { c.Return(TypeFieldByKey(p, c.Arg<std::string>(0), f)); });
		}
		for (const auto& [fn, punish, field, fallback] : { std::tuple{ "GetJSONPunishmentTypeDescriptionByName", true, &T::desc, "" },
				 std::tuple{ "GetJSONPunishmentTypeTextByName", true, &T::text, "" }, std::tuple{ "GetJSONPraisingTypeDescriptionByName", false, &T::desc, "" },
				 std::tuple{ "GetJSONPraisingTypeTextByName", false, &T::text, "tell" } }) {
			const bool             p = punish;
			std::string T::* const f = field;
			const char*            d = fallback;
			Co(fn, [p, f, d](C& c) { c.Return(TypeField(p, TypeIndexByName(p, c.Arg<std::string>(0)), f, d)); });
		}
		Co("GetJSONNumberOfPunishmentTypes", [](C& c) { c.Return(static_cast<std::int32_t>(Types(true).size())); });
		Co("GetJSONNumberOfPraisingTypes", [](C& c) { c.Return(static_cast<std::int32_t>(Types(false).size())); });
		Co("GetJSONPunishmentTypeIndexByName", [](C& c) { c.Return(static_cast<std::int32_t>(TypeIndexByName(true, c.Arg<std::string>(0)))); });
		Co("GetJSONPraisingTypeIndexByName", [](C& c) { c.Return(static_cast<std::int32_t>(TypeIndexByName(false, c.Arg<std::string>(0)))); });

		DefineInfo();
	}

	void Install()
	{
		ReadDescriptions();
		if (auto* ui = RE::UI::GetSingleton()) {
			static MenuSink sink;
			ui->AddEventSink<RE::MenuOpenCloseEvent>(&sink);
		}
		// DOM_MCM OnOptionSelect 5554-5581 / 5642: a toggle takes effect at once, not at the next load
		for (const char* key : { "HasAbductionSpell", "HasMenuSpell", "HasMenuPower", "HasInfoSpell", "HasInfoPower", "HasDiarySpell", "HasDiaryPower" }) {
			Settings::OnChange(key, [] { RegisterSpells(true); });
		}
		Settings::OnChange("hasSlapTool", [] { CheckPlayersEquipment(); });
		logger::info("core: DOM_Core library ready ({} description list(s), {} punishment type(s), {} praise type(s))", g_desc.size(), Types(true).size(),
			Types(false).size());
	}

	void OnGame()
	{
		g_extraManagers.clear();
		g_kinksSet = false;
		g_recheckDone = false;
		g_femaleFollow = g_maleFollow = -1;
		Initialize("native start-up");
	}

	void Tick()
	{
		static auto last = std::chrono::steady_clock::now();
		const auto  now = std::chrono::steady_clock::now();
		if (now - last >= std::chrono::seconds(2)) {
			last = now;
			SetFollowCounters();
			// DoM checked the slap tool only at start-up / load and on the MCM toggle. Here the start-up runs at kNewGame,
			// and Alternate Perspective's start (APMQ101: PlayerRef.RemoveAllItems()) then takes it - a new game had no
			// slap tool until the first load (owner, 02.12). The MCM toggle has no hook here either, so both are kept
			// by the same check every 2 s.
			if (auto* player = Player(); player && player->Is3DLoaded()) {
				CheckPlayersEquipment();
			}
		}
	}
}
