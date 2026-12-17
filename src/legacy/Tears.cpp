#include "Tears.h"

#include "Forms.h"

#include <random>

namespace DOMFW::Tears
{
	namespace
	{
		using Clock = std::chrono::steady_clock;

		struct Entry
		{
			std::int32_t      level{ 0 };     // 1..3, DoM's tear levels
			bool              mascara{ false };
			Clock::time_point next{};         // next repeat
			Clock::time_point shed{};         // next extra tear
		};

		std::mutex                                g_lock;
		std::unordered_map<RE::FormID, Entry>     g_actors;  // actors DoM keeps tearful
		std::atomic_bool                          g_available{ false };
		std::mt19937                              g_rng{ std::random_device{}() };

		float Uniform(float a_min, float a_max) { return std::uniform_real_distribution<float>(a_min, a_max)(g_rng); }

		// The owner wants slaves to cry far harder (04.12): every level cries hard, the tears run without a break while the
		// level holds (seconds 0 = until StopCrying), from all four streams, and extra tears are shed from both eyes on
		// top of Lacrima's own rate (Lacrima.toml rate / drop are the player's settings for every crier; these stay ours)
		float Intensity(std::int32_t a_level)
		{
			switch (a_level) {
			case 1:  return 0.8f;
			case 2:  return 0.95f;
			default: return 1.0f;
			}
		}

		// the crying is asked for again now and then: Lacrima forgets it on load and drops the oldest of more than six criers
		Clock::time_point NextRepeat() { return Clock::now() + std::chrono::milliseconds(static_cast<int>(Uniform(20.0f, 40.0f) * 1000.0f)); }

		Clock::time_point NextShed(std::int32_t a_level)
		{
			const float seconds = a_level >= 3 ? Uniform(2.0f, 3.0f) : a_level == 2 ? Uniform(3.0f, 5.0f) : Uniform(6.0f, 10.0f);
			return Clock::now() + std::chrono::milliseconds(static_cast<int>(seconds * 1000.0f));
		}

		// Lacrima.ShedTear(akActor, aiEye): one more tear, 2 = both eyes
		void Shed(RE::Actor* a_actor)
		{
			auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			if (!vm || !a_actor) return;
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
			RE::Actor*   actor = a_actor;
			std::int32_t eyes = 2;
			vm->DispatchStaticCall("Lacrima", "ShedTear", RE::MakeFunctionArguments(std::move(actor), std::move(eyes)), none);
		}

		// Lacrima.CryEx(akActor, afIntensity, afSeconds, aiStreams = 0, afMascara): main thread only
		void Cry(RE::Actor* a_actor, float a_intensity, float a_seconds, bool a_mascara)
		{
			auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			if (!vm || !a_actor) return;
			std::int32_t streams = 4;                       // every stream along the lid
			float        mascara = a_mascara ? 0.7f : -1.0f;  // -1: the actor's / player's own setting
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
			RE::Actor*   actor = a_actor;
			const bool ok = vm->DispatchStaticCall("Lacrima", "CryEx",
				RE::MakeFunctionArguments(std::move(actor), std::move(a_intensity), std::move(a_seconds), std::move(streams), std::move(mascara)), none);
			logger::info("tears: Lacrima.CryEx({:08X}, {:.2f}, {:.0f} s, mascara {}) {}", a_actor->GetFormID(), a_intensity, a_seconds, a_mascara, ok ? "" : "FAILED");
		}

		void Stop(RE::Actor* a_actor)
		{
			auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			if (!vm || !a_actor) return;
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
			RE::Actor* actor = a_actor;
			bool       wipe = false;  // the tears already on the face run their course
			const bool ok = vm->DispatchStaticCall("Lacrima", "StopCrying", RE::MakeFunctionArguments(std::move(actor), std::move(wipe)), none);
			logger::info("tears: Lacrima.StopCrying({:08X}) {}", a_actor->GetFormID(), ok ? "" : "FAILED");
		}

		// Reddened lids under Lacrima's tears: our SlaveTats face tattoo "Red Eyes <level>" (section CoDRedEyes,
		// textures\actors\character\slavetats\ChainsOfDominion.json; SlaveTats NG ++ takes the UBE copy for UBE races).
		// One level at a time: the others are taken off first, only the last call redraws. SlaveTats keeps the tattoo in
		// the save, so nothing is reapplied on load. No SlaveTats: no red eyes, the tears still run.
		void RedEyes(RE::Actor* a_actor, std::int32_t a_level)
		{
			static const bool slaveTats = RE::TESDataHandler::GetSingleton()->LookupModByName("SlaveTats.esp") != nullptr;
			auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			if (!slaveTats || !vm || !a_actor) return;
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
			for (std::int32_t i = 1; i <= 3; ++i) {
				if (i == a_level) continue;
				RE::Actor* who = a_actor;
				const bool last = a_level == 0 && i == 3;
				vm->DispatchStaticCall("SlaveTats", "simple_remove_tattoo",
					RE::MakeFunctionArguments(std::move(who), RE::BSFixedString("CoDRedEyes"), RE::BSFixedString(std::format("Red Eyes {}", i)), bool{ last }, true), none);
			}
			if (a_level > 0) {
				RE::Actor* who = a_actor;
				vm->DispatchStaticCall("SlaveTats", "simple_add_tattoo",
					RE::MakeFunctionArguments(std::move(who), RE::BSFixedString("CoDRedEyes"), RE::BSFixedString(std::format("Red Eyes {}", a_level)), std::int32_t{ 0 }, true, true, 1.0f), none);
			}
			logger::info("tears: red eyes {:08X} level {}", a_actor->GetFormID(), a_level);
		}

		// A repeat waits while a SexLab scene runs: Lacrima SexLab drives the tears then, and a Cry of ours would
		// replace its intensity and time.
		bool InSexLabScene(RE::Actor* a_actor)
		{
			static auto* faction = RE::TESDataHandler::GetSingleton()->LookupForm<RE::TESFaction>(0x00E50F, "SexLab.esm"sv);
			return faction && Forms::InFaction(a_actor, faction);
		}


		// DOM_Actor: aiLevel = how many tear levels the actor now has (0 stops), abMascara = one of them is the mascara
		// level, abBurst = the level went up (cry now). Returns false when Lacrima is not there (DoM uses SlaveTats).
		bool TearsSet(RE::Actor* a_actor, std::int32_t a_level, bool a_mascara, bool a_burst)
		{
			if (!a_actor || !Available()) return false;
			const auto id = a_actor->GetFormID();
			const auto level = std::clamp(a_level, 0, 3);
			{
				std::scoped_lock lock(g_lock);
				if (level == 0) g_actors.erase(id);
				else g_actors[id] = Entry{ level, a_mascara, NextRepeat(), NextShed(level) };
			}
			const float seconds = 0.0f;  // until the level drops to 0 (StopCrying)
			SKSE::GetTaskInterface()->AddTask([id, level, a_mascara, a_burst, seconds] {
				auto* actor = RE::TESForm::LookupByID<RE::Actor>(id);
				if (!actor) return;
				RedEyes(actor, level);
				if (level == 0) Stop(actor);
				else if (a_burst) Cry(actor, Intensity(level), seconds, a_mascara);
			});
			return true;
		}
	}

	void Probe()
	{
		bool cryEx = false;
		if (GetModuleHandleW(L"Lacrima.dll")) {
			auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			RE::BSTSmartPointer<RE::BSScript::ObjectTypeInfo> info;
			if (vm && vm->GetScriptObjectType("Lacrima", info) && info) {
				auto* funcs = info->GetGlobalFuncIter();
				for (std::uint32_t i = 0; funcs && i < info->GetNumGlobalFuncs(); ++i) {
					if (funcs[i].func && std::string_view(funcs[i].func->GetName().c_str()) == "CryEx"sv) cryEx = true;
				}
			}
		}
		g_available = cryEx;
		logger::info("tears: Lacrima {}", cryEx ? "found (CryEx): tears are cried by Lacrima" : "not found or without CryEx: captives do not cry (the tattoo tears are not part of this build)");
	}

	bool Available() { return g_available.load(); }

	void Tick()
	{
		if (!Available()) return;
		std::vector<std::pair<RE::FormID, Entry>> due;
		std::vector<RE::FormID>                   shed;
		{
			std::scoped_lock lock(g_lock);
			const auto now = Clock::now();
			for (auto& [id, entry] : g_actors) {
				if (now >= entry.shed) {
					entry.shed = NextShed(entry.level);
					shed.push_back(id);
				}
				if (now < entry.next) continue;
				entry.next = NextRepeat();
				due.emplace_back(id, entry);
			}
		}
		const auto ready = [](RE::Actor* a) { return a && !Forms::IsDeadState(a) && a->Is3DLoaded(); };
		for (const auto& [id, entry] : due) {
			auto* actor = RE::TESForm::LookupByID<RE::Actor>(id);
			if (!ready(actor) || InSexLabScene(actor)) continue;  // Lacrima SexLab drives her tears in a scene
			Cry(actor, Intensity(entry.level), 0.0f, entry.mascara);
		}
		for (const auto id : shed) {
			if (auto* actor = RE::TESForm::LookupByID<RE::Actor>(id); ready(actor)) {
				Shed(actor);
			}
		}
	}

	void Save(SKSE::SerializationInterface* a_serde)
	{
		std::scoped_lock lock(g_lock);
		if (g_actors.empty() || !a_serde->OpenRecord('TEAR', 1)) return;
		const auto count = static_cast<std::uint32_t>(g_actors.size());
		a_serde->WriteRecordData(count);
		for (const auto& [id, entry] : g_actors) {
			const std::uint8_t mascara = entry.mascara ? 1 : 0;
			a_serde->WriteRecordData(id);
			a_serde->WriteRecordData(entry.level);
			a_serde->WriteRecordData(mascara);
		}
	}

	void Load(SKSE::SerializationInterface* a_serde, std::uint32_t a_version, std::uint32_t a_length)
	{
		constexpr std::uint32_t kItem = sizeof(RE::FormID) + sizeof(std::int32_t) + sizeof(std::uint8_t);
		std::uint32_t           count = 0;
		if (a_version != 1 || a_length < sizeof(count) || a_serde->ReadRecordData(count) != sizeof(count) || a_length != sizeof(count) + count * kItem) {
			logger::warn("tears: TEAR record v{} ({} bytes) unreadable, skipped", a_version, a_length);
			return;
		}
		std::unordered_map<RE::FormID, Entry> loaded;
		for (std::uint32_t i = 0; i < count; ++i) {
			RE::FormID   id{};
			std::int32_t level{};
			std::uint8_t mascara{};
			if (a_serde->ReadRecordData(id) != sizeof(id) || a_serde->ReadRecordData(level) != sizeof(level) || a_serde->ReadRecordData(mascara) != sizeof(mascara)) return;
			RE::FormID resolved{};
			if (level < 1 || level > 3 || !a_serde->ResolveFormID(id, resolved)) continue;
			// Lacrima forgot the crying on load: the first repeat comes soon
			loaded[resolved] = Entry{ level, mascara != 0, Clock::now() + std::chrono::milliseconds(static_cast<int>(Uniform(15.0f, 45.0f) * 1000.0f)) };
		}
		std::scoped_lock lock(g_lock);
		g_actors = std::move(loaded);
		logger::info("tears: {} tearful actor(s) restored from the save", g_actors.size());
	}

	void Revert()
	{
		std::scoped_lock lock(g_lock);
		g_actors.clear();
	}

	std::int32_t Level(RE::Actor* a_actor)
	{
		if (!a_actor) return 0;
		std::scoped_lock lock(g_lock);
		const auto it = g_actors.find(a_actor->GetFormID());
		return it == g_actors.end() ? 0 : it->second.level;
	}

	bool Raise(RE::Actor* a_actor, bool a_mascara)
	{
		const auto level = Level(a_actor);
		if (level >= 3) return false;
		return TearsSet(a_actor, level + 1, a_mascara, true);
	}

	bool Lower(RE::Actor* a_actor, std::int32_t a_levels)
	{
		const auto level = Level(a_actor);
		if (level <= 0) return false;
		return TearsSet(a_actor, std::max(0, level - std::max(1, a_levels)), false, false);
	}
}
