#include "Animator.h"

#include "Captivity.h"
#include "Forms.h"
#include "Registry.h"
#include "Settings.h"
#include "Vm.h"

#include <nlohmann/json.hpp>
#include <random>

// Diary of Mine 8.5.6f JSON animations, natively. Contract: docs-mind2-contract.md section 4.
namespace CoD::Animator
{
	namespace
	{
		struct Entry
		{
			int                      actors{ 0 };
			std::vector<std::string> anims1, anims2;
			std::vector<float>       angles1, angles2, timers;
		};
		std::unordered_map<std::string, Entry> g_entries;  // lower-case key

		std::string LowerOf(std::string_view a_text)
		{
			std::string out(a_text);
			std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return out;
		}

		// DoM bug, fixed: some events carry trailing blanks in Animations.json ("DoMLeitoBendOver2  " in DOMButtSlap); an
		// event with a blank never fires, so names are trimmed
		std::string Trim(std::string a_text)
		{
			while (!a_text.empty() && std::isspace(static_cast<unsigned char>(a_text.back()))) {
				a_text.pop_back();
			}
			std::size_t i = 0;
			while (i < a_text.size() && std::isspace(static_cast<unsigned char>(a_text[i]))) {
				++i;
			}
			return a_text.substr(i);
		}

		std::vector<std::string> Strings(const nlohmann::json& a_entry, const char* a_field)
		{
			std::vector<std::string> out;
			const auto it = a_entry.find(a_field);
			if (it == a_entry.end()) {
				return out;
			}
			if (it->is_string()) {
				out.push_back(Trim(it->get<std::string>()));
			} else if (it->is_array()) {
				for (const auto& v : *it) {
					out.push_back(v.is_string() ? Trim(v.get<std::string>()) : std::string{});
				}
			}
			return out;
		}

		std::vector<float> Floats(const nlohmann::json& a_entry, const char* a_field)
		{
			std::vector<float> out;
			const auto it = a_entry.find(a_field);
			if (it == a_entry.end()) {
				return out;
			}
			if (it->is_number()) {
				out.push_back(it->get<float>());
			} else if (it->is_array()) {
				for (const auto& v : *it) {
					out.push_back(v.is_number() ? v.get<float>() : 0.0f);
				}
			}
			return out;
		}

		const Entry* EntryOf(std::string_view a_key)
		{
			const auto it = g_entries.find(LowerOf(a_key));
			return it != g_entries.end() ? &it->second : nullptr;
		}

		std::mt19937& Engine()
		{
			static std::mt19937 engine{ std::random_device{}() };
			return engine;
		}

		int RandomInt(int a_min, int a_max) { return a_max <= a_min ? a_min : std::uniform_int_distribution<int>(a_min, a_max)(Engine()); }

		// --- a running scene -------------------------------------------------------------------------------------
		struct Running
		{
			RE::ActorHandle                       slave, partner;
			const Entry*                          entry{ nullptr };
			std::string                           key;
			bool                                  doSlave{ false }, doPartner{ false };
			bool                                  slaveWasBlocked{ false }, partnerWasBlocked{ false };
			int                                   scene{ -1 }, last{ -1 };
			std::vector<int>                      order;  // the scene indices to play in turn (empty = 0..last)
			int                                   prev{ -1 };  // the scene index played before (its angle)
			RE::NiPoint3                          anchor{};
			float                                 heading{ 0.0f };  // radians
			std::chrono::steady_clock::time_point next{};
		};
		std::vector<Running> g_running;

		void Event(RE::Actor* a_actor, std::string_view a_event)
		{
			if (a_actor && !a_event.empty() && Captivity::AnimationAllowed(a_actor, a_event)) {
				a_actor->NotifyAnimationGraph(RE::BSFixedString(a_event));  // Debug.SendAnimationEvent
			}
		}

		bool Blocked(RE::Actor* a_actor) { return a_actor->GetActorRuntimeData().boolFlags.all(RE::Actor::BOOL_FLAGS::kMovementBlocked); }

		void Lock(RE::Actor* a_actor, bool a_lock)  // DOM_Animator.LockActor 728 / ReleaseActor 899: movement only
		{
			if (!a_actor || a_actor->IsPlayerRef()) {
				return;
			}
			if (a_lock) {
				a_actor->GetActorRuntimeData().boolFlags.set(RE::Actor::BOOL_FLAGS::kMovementBlocked);
			} else {
				a_actor->GetActorRuntimeData().boolFlags.reset(RE::Actor::BOOL_FLAGS::kMovementBlocked);
			}
		}

		void Place(RE::Actor* a_actor, const RE::NiPoint3& a_pos, float a_heading)  // SyncActorLocation 975 / Snap 997
		{
			if (!a_actor || !a_actor->Is3DLoaded()) {
				return;
			}
			const float degrees = a_heading * 180.0f / RE::NI_PI;
			Vm::CallNative(a_actor, "SetPosition", Vm::Callback{}, a_pos.x, a_pos.y, a_pos.z);
			Vm::CallNative(a_actor, "SetAngle", Vm::Callback{}, 0.0f, 0.0f, degrees);
		}

		float AngleAt(const std::vector<float>& a_angles, int a_scene)
		{
			return a_scene >= 0 && static_cast<std::size_t>(a_scene) < a_angles.size() ? a_angles[static_cast<std::size_t>(a_scene)] * RE::NI_PI / 180.0f : 0.0f;
		}

		void End(Running& a_run)  // EndJSONAnimation 7547: both actors back to the default state
		{
			auto slave = a_run.slave.get();
			auto partner = a_run.partner.get();
			if (slave && a_run.doSlave) {
				// a held slave goes back to the pose she is held in (Captivity's pose), anyone else to the default state
				const auto* person = Registry::Find(slave.get());
				const bool  held = person && !person->pose.empty() && Registry::In(slave.get(), "DOMActionTied");
				Event(slave.get(), held ? std::string_view(person->pose) : std::string_view("IdleForceDefaultState"));
				if (!a_run.slaveWasBlocked) {
					Lock(slave.get(), false);
				}
			}
			if (partner && a_run.doPartner) {
				Event(partner.get(), "IdleForceDefaultState");
				if (!a_run.partnerWasBlocked) {
					Lock(partner.get(), false);
				}
			}
			logger::info("animator: scene {} ended", a_run.key);
		}

		// PlayJSONAnimation 7400: one scene; false when the scene cannot run (the actors went away)
		bool Step(Running& a_run)
		{
			auto slave = a_run.slave.get();
			auto partner = a_run.partner.get();
			if (!slave || !slave->Is3DLoaded() || slave->IsDead() || (a_run.doPartner && (!partner || !partner->Is3DLoaded()))) {
				return false;
			}
			const int   i = a_run.order.empty() ? a_run.scene : a_run.order[static_cast<std::size_t>(a_run.scene)];
			const int   before = a_run.prev;
			a_run.prev = i;
			const auto& e = *a_run.entry;
			if (a_run.doSlave && static_cast<std::size_t>(i) < e.anims1.size()) {
				if (before < 0 || AngleAt(e.angles1, i) != AngleAt(e.angles1, before)) {
					Place(slave.get(), a_run.anchor, a_run.heading + AngleAt(e.angles1, i));
				}
				Event(slave.get(), e.anims1[static_cast<std::size_t>(i)]);
			}
			if (a_run.doPartner && static_cast<std::size_t>(i) < e.anims2.size()) {
				if (before < 0 || AngleAt(e.angles2, i) != AngleAt(e.angles2, before)) {
					Place(partner.get(), a_run.anchor, a_run.heading + AngleAt(e.angles2, i));
				}
				Event(partner.get(), e.anims2[static_cast<std::size_t>(i)]);
			}
			// Wait(DOM01.anim_speed_sec * timers[i]); DOM_MCM stores anim_speed_sec x 100
			const float speed = static_cast<float>(Settings::Num("AnimSpeedSec")) / 100.0f;
			const float timer = static_cast<std::size_t>(i) < e.timers.size() ? e.timers[static_cast<std::size_t>(i)] : 2.0f;
			a_run.next = std::chrono::steady_clock::now() + std::chrono::milliseconds(static_cast<long long>(std::max(0.25f, speed * timer) * 1000.0f));
			return true;
		}
	}

	void Install()
	{
		g_entries.clear();
		try {
			std::ifstream in(std::filesystem::current_path() / L"Data" / L"SKSE" / L"Plugins" / L"StorageUtilData" / L"Diary Of Mine" / L"Animations.json");
			if (!in) {
				logger::warn("animator: Animations.json is missing - no punishment or praise animations");
				return;
			}
			const auto doc = nlohmann::json::parse(in, nullptr, false, true);
			const auto list = doc.is_object() ? doc.find("animationsList") : doc.end();
			if (!doc.is_object() || list == doc.end() || !list->is_object()) {
				logger::warn("animator: Animations.json has no animationsList");
				return;
			}
			for (const auto& [key, value] : list->items()) {
				if (!value.is_object()) {
					continue;
				}
				Entry e;
				if (const auto a = value.find("actors"); a != value.end() && a->is_number()) {
					e.actors = a->get<int>();
				}
				e.anims1 = Strings(value, "animations1");
				e.anims2 = Strings(value, "animations2");
				e.angles1 = Floats(value, "angles1");
				e.angles2 = Floats(value, "angles2");
				e.timers = Floats(value, "timers");
				g_entries.emplace(LowerOf(key), std::move(e));
			}
			logger::info("animator: {} animation(s) read from Animations.json", g_entries.size());
		} catch (const std::exception& e) {
			logger::error("animator: Animations.json could not be read ({})", e.what());
		}
	}

	const std::vector<std::string>& List(std::string_view a_key, int a_actor)
	{
		static const std::vector<std::string> none;
		const auto*                           e = EntryOf(a_key);
		if (!e) {
			return none;
		}
		return a_actor == 2 ? e->anims2 : e->anims1;
	}

	bool InList(std::string_view a_key, std::string_view a_pose)
	{
		if (a_pose.empty()) {
			return false;
		}
		const auto pose = LowerOf(a_pose);
		return std::ranges::any_of(List(a_key, 1), [&](const std::string& a) { return LowerOf(a) == pose; });
	}

	std::string PoseFromList(std::string_view a_key, int a_personalityIndex, std::string_view a_default)
	{
		const auto& list = List(a_key, 1);
		if (list.empty()) {
			return std::string(a_default);
		}
		if (list.size() == 1) {
			return list.front();
		}
		const int nmax = static_cast<int>(list.size());
		int       index;
		if (a_personalityIndex < 0 || Settings::Bool("AlwaysRandomizeAnimations")) {
			index = RandomInt(0, nmax - 1);
		} else {
			// DoM bug, fixed: the index (0..28, 29 personalities) was scaled by nmax/20, so every personality above 19
			// got the last pose of the list
			index = static_cast<int>(static_cast<float>(nmax) / 29.0f * static_cast<float>(a_personalityIndex));
			index = std::clamp(index, 0, nmax - 1);
		}
		const auto& pose = list[static_cast<std::size_t>(index)];
		if (pose == "GS") {  // GetRandomGSPose 1207
			int ipose = RandomInt(1, 489);
			if (ipose == 441) {
				ipose = RandomInt(1, 440);
			}
			if (ipose == 420) {
				ipose = RandomInt(1, 419);
			}
			return "GS" + std::to_string(ipose);
		}
		return pose;
	}

	bool Busy(RE::Actor* a_actor)
	{
		if (!a_actor) {
			return false;
		}
		const auto handle = a_actor->GetHandle();
		return std::ranges::any_of(g_running, [&](const Running& r) { return r.slave == handle || r.partner == handle; });
	}

	int SceneCount(std::string_view a_key)
	{
		const auto* e = EntryOf(a_key);
		return e ? static_cast<int>(std::max(e->anims1.size(), e->anims2.size())) : 0;
	}

	// Play / PlayScenes: a_order empty = the first a_scenes scenes (-1 = all), else these scene indices in turn
	static bool StartScene(RE::Actor* a_slave, RE::Actor* a_partner, std::string_view a_key, bool a_bounded, int a_scenes, std::vector<int> a_order)
	{
		const auto* e = EntryOf(a_key);
		if (!a_slave || !e || e->actors < 1 || (e->anims1.empty() && e->anims2.empty())) {
			if (!a_key.empty()) {
				logger::info("animator: no animation '{}'", a_key);
			}
			return false;
		}
		if (!Settings::Bool("DualAnimToggle") || !a_slave->Is3DLoaded() || Busy(a_slave) || Busy(a_partner)) {
			return false;
		}
		Running run;
		run.slave = a_slave->GetHandle();
		run.entry = e;
		run.key = std::string(a_key);
		// CheckJSONActors 7276: a held slave animates only for a bound variant; an actor in a SexLab / OStim scene never
		const bool held = Registry::In(a_slave, "DOMActionTied");
		run.doSlave = !e->anims1.empty() && (!held || a_bounded) && !Registry::In(a_slave, "DOMAnimatingFaction");
		if (a_partner && a_partner->Is3DLoaded() && !e->anims2.empty()) {
			const bool player = a_partner->IsPlayerRef();
			run.doPartner = (!player || Settings::Bool("doPlayerAnim")) && !Registry::In(a_partner, "DOMActionTied") &&
			                !Registry::In(a_partner, "DOMAnimatingFaction");
			run.partner = a_partner->GetHandle();
		}
		if (!run.doSlave && !run.doPartner) {
			return false;
		}
		run.anchor = a_slave->GetPosition();
		run.heading = a_slave->GetAngleZ();
		const int scenes = static_cast<int>(std::max(e->anims1.size(), e->anims2.size()));
		const bool ordered = !a_order.empty();
		std::erase_if(a_order, [scenes](int a_index) { return a_index < 0 || a_index >= scenes; });  // PlayJSONAnimation past the end does nothing
		if (ordered && a_order.empty()) {
			return false;
		}
		if (ordered) {
			run.order = std::move(a_order);
			run.last = static_cast<int>(run.order.size()) - 1;
		} else {
			run.last = a_scenes < 0 ? scenes - 1 : std::min(scenes, a_scenes) - 1;
		}
		run.scene = 0;
		// StartDualAnim 800: calm, locked, the default state first
		if (run.doSlave) {
			run.slaveWasBlocked = Blocked(a_slave);
			a_slave->StopAlarmOnActor();
			Lock(a_slave, true);
			Event(a_slave, "IdleForceDefaultState");
		}
		if (run.doPartner) {
			run.partnerWasBlocked = Blocked(a_partner);
			if (a_partner->IsPlayerRef()) {
				if (auto* camera = RE::PlayerCamera::GetSingleton(); camera && camera->IsInFirstPerson()) {
					camera->ForceThirdPerson();  // CheckThirdPersonCamera
				}
			} else {
				a_partner->StopAlarmOnActor();
			}
			Lock(a_partner, true);
			Event(a_partner, "IdleForceDefaultState");
		}
		if (!Step(run)) {
			End(run);
			return false;
		}
		logger::info("animator: scene {} started on {:08X} ({} scene(s), slave {}, partner {})", run.key, a_slave->GetFormID(), run.last + 1,
			run.doSlave ? "animated" : "still", run.doPartner ? "animated" : "none");
		g_running.push_back(std::move(run));
		return true;
	}

	bool Play(RE::Actor* a_slave, RE::Actor* a_partner, std::string_view a_key, bool a_bounded, int a_scenes)
	{
		return StartScene(a_slave, a_partner, a_key, a_bounded, a_scenes, {});
	}

	bool PlayScenes(RE::Actor* a_slave, RE::Actor* a_partner, std::string_view a_key, bool a_bounded, std::vector<int> a_order)
	{
		if (a_order.empty()) {
			return false;
		}
		return StartScene(a_slave, a_partner, a_key, a_bounded, -1, std::move(a_order));
	}
	void Tick()
	{
		if (g_running.empty()) {
			return;
		}
		const auto now = std::chrono::steady_clock::now();
		for (auto it = g_running.begin(); it != g_running.end();) {
			if (now < it->next) {
				++it;
				continue;
			}
			bool done = it->scene >= it->last;
			if (!done) {
				++it->scene;
				done = !Step(*it);
			}
			if (done) {
				End(*it);
				it = g_running.erase(it);
			} else {
				++it;
			}
		}
	}

	void OnGame()
	{
		for (auto& run : g_running) {
			End(run);
		}
		g_running.clear();
	}
}
