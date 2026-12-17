#include "AcheronBridge.h"

#include "../Knockout.h"
#include "Forms.h"

namespace DOMFW::Acheron
{
	namespace
	{
		using Clock = std::chrono::steady_clock;

		Settings g_settings;
		bool     g_available{ false };
		bool     g_amputator{ false };

		RE::BGSKeyword*    kwDefeated{ nullptr };   // 000801:Acheron.esm AcheronDefeated
		RE::BGSKeyword*    kwPacified{ nullptr };   // 000802:Acheron.esm AcheronPacified
		RE::EffectSetting* hunterPride{ nullptr };  // 000806:Acheron.esm, the player's Hunter's Pride toggle
		RE::TESQuest*      acheronMain{ nullptr };  // 000800:Acheron.esm, carries AcheronMCM (its settings)
		RE::AlchemyItem*   regrowth{ nullptr };     // 00EAA9:Amputator.esm Potion of Regrowth

		// the Hunter's Pride options of this mod; the choice sent back is Acheron's option number
		enum class Choice : std::int32_t { kEnslave = 0, kTieUp = 1, kSack = 2, kHire = 3, kProsthetics, kRegrow, kCut };
		struct Option
		{
			const char* id;
			const char* name;
			const char* icon;  // relative to Interface\Acheron (tools\gen_acheron_icons.py); empty shows "NO IMG"
			Choice      choice;
			bool        amputator;
		};
		// (the sack and hiring options come back with their features)
		constexpr std::array<Option, 5> kOptions{ {
			{ "COD_Enslave", "Enslave", "cod_enslave.dds", Choice::kEnslave, false },
			{ "COD_TieUp", "Tie Up", "cod_tieup.dds", Choice::kTieUp, false },
			{ "COD_Prosthetics", "Recover with Prosthetics", "cod_prosthetics.dds", Choice::kProsthetics, true },
			{ "COD_Regrow", "Regrow Limbs", "cod_regrow.dds", Choice::kRegrow, true },
			{ "COD_CutLimb", "Cut Off a Limb", "cod_cutlimb.dds", Choice::kCut, true },
		} };

		std::mutex                              g_lock;
		std::unordered_map<std::int32_t, Choice> g_optionIds;   // Acheron's number -> our choice
		bool                                    g_registerPending{ false };
		std::unordered_map<RE::FormID, Clock::time_point> g_release;  // rescued by us: pacification released then

		// capture mode (Hunter's Pride on -> "Lethal NPC" 100%)
		float g_normalLethal{ -1.0f };  // the player's own fLethalNPC, -1 unknown (co-save 'ACHR')
		bool  g_applied{ false };       // our 100% is in Acheron's settings now (co-save)
		bool  g_verify{ false };        // after a load: is a 100% left over from a session that ended in capture mode?
		bool  g_busy{ false };          // a settings call is on its way

		class Callback final : public RE::BSScript::IStackCallbackFunctor
		{
		public:
			explicit Callback(std::function<void(const RE::BSScript::Variable&)> a_fn) : fn(std::move(a_fn)) {}
			void operator()(RE::BSScript::Variable a_result) override { fn(a_result); }
			void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}

		private:
			std::function<void(const RE::BSScript::Variable&)> fn;
		};

		RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> Then(std::function<void(const RE::BSScript::Variable&)> a_fn)
		{
			return RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor>{ new Callback(std::move(a_fn)) };
		}

		template <class... Args>
		bool Static(const char* a_fn, RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> a_then, Args... a_args)
		{
			auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			return vm && vm->DispatchStaticCall("Acheron", a_fn, RE::MakeFunctionArguments(std::move(a_args)...), a_then);
		}

		template <class... Args>
		bool McmCall(const char* a_fn, RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> a_then, Args... a_args)
		{
			auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
			if (!policy || !acheronMain) {
				return false;
			}
			const auto handle = policy->GetHandleForObject(RE::TESQuest::FORMTYPE, acheronMain);
			return vm->DispatchMethodCall(handle, "AcheronMCM", a_fn, RE::MakeFunctionArguments(std::move(a_args)...), a_then);
		}

		// ---- Hunter's Pride options --------------------------------------------------------------------------------
		void Remember(std::int32_t a_id, Choice a_choice, const char* a_name)
		{
			if (a_id < 0) {
				logger::warn("acheron: option '{}' could not be added", a_name);
				return;
			}
			std::scoped_lock lock(g_lock);
			g_optionIds[a_id] = a_choice;
			logger::info("acheron: Hunter's Pride option '{}' = {}", a_name, a_id);
		}

		void RegisterOptions()
		{
			auto* quest = Forms::Get().keysQuest;
			if (!quest) {
				logger::warn("acheron: the quest that takes the choices was not found - no Hunter's Pride options");
				return;
			}
			{
				std::scoped_lock lock(g_lock);
				g_optionIds.clear();
			}
			for (const auto& option : kOptions) {
				if (option.amputator && !g_amputator) {
					continue;
				}
				// AddOption gives -1 when the save already has the option (Acheron keeps them in its co-save): then ask
				std::string id = option.id, name = option.name, icon = option.icon, conditions = "";
				Static("AddOption", Then([option](const RE::BSScript::Variable& a_result) {
					const auto added = a_result.IsInt() ? a_result.GetSInt() : -1;
					if (added >= 0) {
						Remember(added, option.choice, option.name);
						return;
					}
					std::string id = option.id;
					Static("GetOptionID", Then([option](const RE::BSScript::Variable& a_known) {
						Remember(a_known.IsInt() ? a_known.GetSInt() : -1, option.choice, option.name);
					}), std::move(id));
				}), std::move(id), std::move(name), std::move(icon), std::move(conditions));
			}
			RE::TESForm* form = quest;
			Static("RegisterForHunterPrideSelect", {}, std::move(form));
			logger::info("acheron: registered for Hunter's Pride choices");
		}

		bool TakeRegrowth()
		{
			auto* player = RE::PlayerCharacter::GetSingleton();
			if (!player || !regrowth || player->GetInventoryCounts()[regrowth] <= 0) {
				return false;
			}
			player->RemoveItem(regrowth, 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
			return true;
		}

		void Amputator(const char* a_fn, RE::Actor* a_actor)
		{
			auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
			RE::Actor* actor = a_actor;
			const bool ok = vm && vm->DispatchStaticCall("AmputatorNG", a_fn, RE::MakeFunctionArguments(std::move(actor)), none);
			logger::info("acheron: AmputatorNG.{}({:08X}) {}", a_fn, a_actor->GetFormID(), ok ? "" : "FAILED");
		}

		void SelectImpl(std::int32_t a_option, RE::Actor* a_target)
		{
			if (!a_target) {
				return;
			}
			Choice choice;
			{
				std::scoped_lock lock(g_lock);
				const auto it = g_optionIds.find(a_option);
				if (it == g_optionIds.end()) {
					return;  // Acheron's own option (or another mod's)
				}
				choice = it->second;
			}
			const auto handle = a_target->GetHandle();
			SKSE::GetTaskInterface()->AddTask([choice, handle] {
				auto target = handle.get();
				if (!target) {
					return;
				}
				auto* actor = target.get();
				logger::info("acheron: Hunter's Pride choice {} on {} {:08X}", static_cast<int>(choice), actor->GetName(), actor->GetFormID());
				switch (choice) {
				case Choice::kEnslave:
				case Choice::kTieUp:
				case Choice::kSack:
				case Choice::kHire:
					CoD::Knockout::Choose(actor, static_cast<CoD::Knockout::Choice>(static_cast<std::int32_t>(choice)));
					break;
				case Choice::kProsthetics:
					Amputator("FitProsthetics", actor);
					Rescue(actor);
					break;
				case Choice::kRegrow:
					if (!TakeRegrowth()) {
						CoD::Notify("You have no Potion of Regrowth");
						break;
					}
					Amputator("HealActor", actor);
					break;
				case Choice::kCut:
					Amputator("CutRandomLimb", actor);
					break;
				}
			});
		}

		// ---- capture mode ------------------------------------------------------------------------------------------
		bool HunterPrideOn()
		{
			auto* player = RE::PlayerCharacter::GetSingleton();
			auto* target = player ? player->AsMagicTarget() : nullptr;
			return hunterPride && target && target->HasMagicEffect(hunterPride);
		}

		void SetLethal(float a_value, bool a_applied)
		{
			std::string key = "fLethalNPC";
			g_busy = true;
			const bool sent = McmCall("SetSettingFloat", Then([a_value, a_applied](const RE::BSScript::Variable&) {
				SKSE::GetTaskInterface()->AddTask([a_value, a_applied] {
					g_applied = a_applied;
					g_busy = false;
					logger::info("acheron: Lethal NPC set to {:.1f}% ({})", a_value, a_applied ? "capture mode - Hunter's Pride on" : "the player's own value");
				});
			}), std::move(key), std::move(a_value));
			if (!sent) {
				g_busy = false;
				logger::warn("acheron: Lethal NPC could not be set");
			}
		}

		void UpdateCaptureMode()
		{
			if (!g_settings.captureMode || g_busy || !acheronMain) {
				return;
			}
			const bool on = HunterPrideOn();
			if (on == g_applied && !g_verify) {
				return;
			}
			std::string key = "fLethalNPC";
			g_busy = true;
			const bool sent = McmCall("GetSettingFloat", Then([on](const RE::BSScript::Variable& a_result) {
				const float current = a_result.IsFloat() ? a_result.GetFloat() : -1.0f;
				SKSE::GetTaskInterface()->AddTask([on, current] {
					g_busy = false;
					g_verify = false;
					if (current < 0.0f) {
						logger::warn("acheron: Lethal NPC could not be read");
						return;
					}
					if (on) {
						if (current < 99.5f) {
							g_normalLethal = current;
							SetLethal(100.0f, true);
						} else {
							g_applied = true;
						}
					} else if (current >= 99.5f && g_normalLethal >= 0.0f && g_normalLethal < 99.5f) {
						SetLethal(g_normalLethal, false);  // also a 100% left over from a session that ended in capture mode
					} else {
						g_applied = false;
					}
				});
			}), std::move(key));
			if (!sent) {
				g_busy = false;
			}
		}

		void ReleaseDue()
		{
			std::vector<RE::FormID> due;
			{
				std::scoped_lock lock(g_lock);
				const auto now = Clock::now();
				for (auto it = g_release.begin(); it != g_release.end();) {
					if (now >= it->second) {
						due.push_back(it->first);
						it = g_release.erase(it);
					} else {
						++it;
					}
				}
			}
			for (const auto id : due) {
				auto* actor = RE::TESForm::LookupByID<RE::Actor>(id);
				if (!actor || IsDefeated(actor) || !(kwPacified && actor->HasKeyword(kwPacified))) {
					continue;
				}
				Static("ReleaseActor", {}, actor);
				logger::info("acheron: {} {:08X} no longer pacified", actor->GetName(), id);
			}
		}
	}

	void Configure(const Settings& a_settings) { g_settings = a_settings; }

	void Probe()
	{
		auto* data = RE::TESDataHandler::GetSingleton();
		g_available = false;
		if (!data || !GetModuleHandleW(L"Acheron.dll")) {
			logger::info("acheron: not installed");
			return;
		}
		kwDefeated = data->LookupForm<RE::BGSKeyword>(0x000801, "Acheron.esm"sv);
		kwPacified = data->LookupForm<RE::BGSKeyword>(0x000802, "Acheron.esm"sv);
		hunterPride = data->LookupForm<RE::EffectSetting>(0x000806, "Acheron.esm"sv);
		acheronMain = data->LookupForm<RE::TESQuest>(0x000800, "Acheron.esm"sv);
		regrowth = data->LookupForm<RE::AlchemyItem>(0x00EAA9, "Amputator.esm"sv);
		g_amputator = data->LookupModByName("Amputator.esm"sv) != nullptr;
		g_available = kwDefeated != nullptr;
		logger::info("acheron: {} - menu options {}, capture mode {}, Amputator options {}", g_available ? "found" : "Acheron.esm missing",
			g_settings.menuOptions, g_settings.captureMode && hunterPride && acheronMain, g_amputator);
	}

	bool Available() { return g_available; }

	bool IsDefeated(RE::Actor* a_actor)
	{
		if (!g_available || !a_actor) {
			return false;
		}
		const auto* state = a_actor->AsActorState();
		if (!state || state->GetLifeState() != RE::ACTOR_LIFE_STATE::kBleedout) {
			return false;
		}
		return a_actor->HasKeyword(kwDefeated) || a_actor->GetActorRuntimeData().boolFlags.all(RE::Actor::BOOL_FLAGS::kNoBleedoutRecovery);
	}

	bool Rescue(RE::Actor* a_actor)
	{
		if (!g_available || !a_actor) {
			return false;
		}
		const auto handle = a_actor->GetHandle();
		SKSE::GetTaskInterface()->AddTask([handle] {
			auto target = handle.get();
			if (!target) {
				return;
			}
			auto* actor = target.get();
			// Acheron leaves 0.05 health: give some back, or the actor drops straight into the bleedout again
			if (auto* av = actor->AsActorValueOwner()) {
				const float max = actor->GetActorValueMax(RE::ActorValue::kHealth);
				const float now = av->GetActorValue(RE::ActorValue::kHealth);
				if (max > 0.0f && now < max * 0.25f) {
					av->RestoreActorValue(RE::ActorValue::kHealth, max * 0.25f - now);
				}
			}
			bool release = false;  // stays pacified: it does not fight while it is taken over
			const bool ok = Static("RescueActor", {}, actor, std::move(release));
			{
				std::scoped_lock lock(g_lock);
				g_release[actor->GetFormID()] = Clock::now() + std::chrono::seconds(60);
			}
			logger::info("acheron: {} {:08X} rescued from its defeat (still pacified) {}", actor->GetName(), actor->GetFormID(), ok ? "" : "FAILED");
		});
		return true;
	}

	void OnGameStart()
	{
		std::scoped_lock lock(g_lock);
		g_registerPending = g_available && g_settings.menuOptions;
		g_release.clear();
		g_busy = false;
		g_verify = g_available;
	}

	void Tick()
	{
		if (!g_available) {
			return;
		}
		bool doRegister = false;
		{
			std::scoped_lock lock(g_lock);
			std::swap(doRegister, g_registerPending);
		}
		if (doRegister) {
			RegisterOptions();
		}
		UpdateCaptureMode();
		ReleaseDue();
	}

	void Save(SKSE::SerializationInterface* a_serde)
	{
		if (!g_available || !a_serde->OpenRecord('ACHR', 1)) {
			return;
		}
		const std::uint8_t applied = g_applied ? 1 : 0;
		a_serde->WriteRecordData(g_normalLethal);
		a_serde->WriteRecordData(applied);
	}

	void Load(SKSE::SerializationInterface* a_serde, std::uint32_t a_version, std::uint32_t a_length)
	{
		float        normal{};
		std::uint8_t applied{};
		if (a_version != 1 || a_length != sizeof(normal) + sizeof(applied) || a_serde->ReadRecordData(normal) != sizeof(normal) ||
			a_serde->ReadRecordData(applied) != sizeof(applied) || !std::isfinite(normal)) {
			logger::warn("acheron: ACHR record v{} ({} bytes) unreadable, skipped", a_version, a_length);
			return;
		}
		g_normalLethal = normal;
		g_applied = applied != 0;
		logger::info("acheron: co-save - player's Lethal NPC {:.1f}, capture mode was {}", normal, g_applied ? "on" : "off");
	}

	void Revert()
	{
		g_normalLethal = -1.0f;
		g_applied = false;
	}

	void Select(std::int32_t a_option, RE::Actor* a_target) { SelectImpl(a_option, a_target); }
}
