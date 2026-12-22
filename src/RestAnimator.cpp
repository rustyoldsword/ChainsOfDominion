#include "ActorInternal.h"
#include "RestInternal.h"

#include "Animator.h"
#include "Util.h"
#include "Vm.h"

#include <nlohmann/json.hpp>

// DOM_Animator's remaining natives (AN <line>): the description lists of the furniture wheels (AN 1062-1080, DOM_Keys
// builds its pose menus from them), the knockout and post-rape lists, the pose of a string array (AN 1166-1300), the
// raw Animations.json readers (GetAnimations / GetTimers / GetAngles / GetDescriptions) and the free camera (AN 2200,
// MiscUtil.SetFreeCameraState). The watchdog, the dual-animation primitives, the scaling and the heel offsets were the
// internals of DoM's paired animations: Animator.cpp plays those scenes natively and nothing else called them.
namespace CoD::Rest::Detail
{
	using namespace CoD::ActorAlias;

	namespace
	{
		struct Entry
		{
			std::vector<std::string> anims1, anims2, descriptions;
			std::vector<float>       timers, angles1, angles2;
		};
		std::unordered_map<std::string, Entry> g_anims;
		bool                                   g_loaded{ false };

		std::vector<std::string> Strings(const nlohmann::json& a_list)
		{
			std::vector<std::string> out;
			if (a_list.is_array()) {
				for (const auto& v : a_list) {
					out.push_back(v.is_string() ? v.get<std::string>() : std::string{});
				}
			}
			return out;
		}
		std::vector<float> Floats(const nlohmann::json& a_list)
		{
			std::vector<float> out;
			if (a_list.is_array()) {
				for (const auto& v : a_list) {
					out.push_back(v.is_number() ? v.get<float>() : 0.0f);
				}
			}
			return out;
		}

		const Entry* Get(std::string_view a_key)  // Animations.json animationsList.<key>, read once, any type tolerated
		{
			if (!g_loaded) {
				g_loaded = true;
				const auto path = std::filesystem::current_path() / L"Data" / L"SKSE" / L"Plugins" / L"StorageUtilData" / L"Diary Of Mine" / L"Animations.json";
				std::ifstream in(path);
				try {
					const auto doc = in ? nlohmann::json::parse(in, nullptr, true, true) : nlohmann::json{};
					const auto list = doc.is_object() && doc.contains("animationsList") ? doc["animationsList"] : nlohmann::json{};
					if (list.is_object()) {
						for (const auto& [key, e] : list.items()) {
							if (!e.is_object()) {
								continue;
							}
							auto& out = g_anims[Lower(key)];
							out.anims1 = Strings(e.value("animations1", nlohmann::json{}));
							out.anims2 = Strings(e.value("animations2", nlohmann::json{}));
							out.descriptions = Strings(e.value("descriptions", nlohmann::json{}));
							out.timers = Floats(e.value("timers", nlohmann::json{}));
							out.angles1 = Floats(e.value("angles1", nlohmann::json{}));
							out.angles2 = Floats(e.value("angles2", nlohmann::json{}));
						}
					}
				} catch (const std::exception& e) {
					logger::error("rest: Animations.json could not be read for the descriptions ({})", e.what());
				}
			}
			const auto it = g_anims.find(Lower(a_key));
			return it != g_anims.end() ? &it->second : nullptr;
		}

		// AN 1166 GetPoseFromArray / 1200 GetPoseFromArrayNPC: by the personality index (0..19 spread over the list),
		// random when alwaysRandomizeAnimations or without a mind
		std::string PoseOf(RE::Actor* a_actor, const std::vector<std::string>& a_list, const std::string& a_default)
		{
			if (a_list.empty()) {
				return a_default;
			}
			if (a_list.size() == 1) {
				return a_list.front();
			}
			const int n = static_cast<int>(a_list.size());
			auto*     m = MindOf(a_actor);
			int       index = 0;
			if (Mind::Mind::core_bool("alwaysRandomizeAnimations") || !m) {
				index = std::clamp(static_cast<int>(Util::RandG1() * static_cast<float>(n)), 0, n - 1);
			} else {
				index = std::clamp(static_cast<int>(static_cast<float>(n) / 20.0f * static_cast<float>(m->GetPersonalityIndex())), 0, n - 1);
			}
			return a_list[static_cast<std::size_t>(index)];
		}

		// what this module last asked of the free camera. Per game session: a load leaves the free camera off whatever
		// the last game had (it is not saved), so a kept "on" swallowed the next "on" (audit 17) - reset by OnGameAnimator
		bool g_freeCamera{ false };

		void FreeCamera(bool a_on)  // AN 2200 Enable / DisableFreeCamera: MiscUtil.SetFreeCameraState
		{
			if (g_freeCamera != a_on) {
				g_freeCamera = a_on;
				Vm::CallStatic("MiscUtil", "SetFreeCameraState", Vm::Callback{}, a_on, 10.0f);
			}
		}
	}

	void OnGameAnimator() { g_freeCamera = false; }

	void DefineAnimator()
	{
		const auto N = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Animator", a_fn, std::move(a_handler)); };
		for (auto [fn, key] : { std::pair{ "GetChainDescriptions", "DOMTiedUpChained" }, std::pair{ "GetPostDescriptions", "DOMTiedUpPost" },
				 std::pair{ "GetCrossDescriptions", "DOMTiedUpCross" }, std::pair{ "GetWheelDescriptions", "DOMTiedUpWheel" },
				 std::pair{ "GetPilloryDescriptions", "DOMTiedUpPillory" }, std::pair{ "GetCagedDescriptions", "DOMTiedUpCaged" } }) {
			N(fn, [key](C& c) {
				const auto* e = Get(key);
				c.Return(e ? e->descriptions : std::vector<std::string>{});
			});
		}
		N("GetDescriptions", [](C& c) { const auto* e = Get(c.Arg<std::string>(0)); c.Return(e ? e->descriptions : std::vector<std::string>{}); });
		N("GetAnimations", [](C& c) {
			const auto* e = Get(c.Arg<std::string>(0));
			const int   i = c.Arg<std::int32_t>(1);
			c.Return(e ? (i == 2 ? e->anims2 : i == 1 ? e->anims1 : std::vector<std::string>{}) : std::vector<std::string>{});
		});
		N("GetTimers", [](C& c) { const auto* e = Get(c.Arg<std::string>(0)); c.Return(e ? e->timers : std::vector<float>{}); });
		N("GetAngles", [](C& c) {
			const auto* e = Get(c.Arg<std::string>(0));
			const int   i = c.Arg<std::int32_t>(1);
			c.Return(e ? (i == 2 ? e->angles2 : i == 1 ? e->angles1 : std::vector<float>{}) : std::vector<float>{});
		});
		N("GetKnockoutAnims", [](C& c) { c.Return(Animator::List("DOMKnockout", 1)); });
		N("GetPoseFromArray", [](C& c) { c.Return(PoseOf(ScriptActor(c, 0), c.Arg<std::vector<std::string>>(1), c.Arg<std::string>(2))); });
		N("GetPoseFromArrayNPC", [](C& c) { c.Return(PoseOf(c.Arg<RE::Actor*>(0), c.Arg<std::vector<std::string>>(1), c.Arg<std::string>(2))); });
		for (auto [fn, key, def, npc] : { std::tuple{ "GetPostRapeAnimIn", "DOMIdlePostRapeIn", "IdleWounded_02", false },
				 std::tuple{ "GetPostRapeAnimInNPC", "DOMIdlePostRapeIn", "IdleWounded_02", true },
				 std::tuple{ "GetPostRapeAnimOut", "DOMIdlePostRapeOut", "DOMWounded02Exit", false },
				 std::tuple{ "GetPostRapeAnimOutNPC", "DOMIdlePostRapeOut", "DOMWounded02Exit", true } }) {
			N(fn, [key, def, npc](C& c) { c.Return(PoseOf(npc ? c.Arg<RE::Actor*>(0) : ScriptActor(c, 0), Animator::List(key, 1), def)); });
		}
		N("SetFreeCamera", [](C& c) { FreeCamera(c.Arg<bool>(0)); });
		N("EnableFreeCamera", [](C&) { FreeCamera(true); });
		N("DisableFreeCamera", [](C&) { FreeCamera(false); });
		// the internals of DoM's paired animations (watchdog, markers, scaling, heel offsets during a scene): Animator.cpp
		// plays the scenes natively; no caller outside DoM's core scripts
		for (const char* fn : { "get:wdActor1", "get:wdActor2", "get:wdArmed", "ClearActors", "ClearAllWatchDogAtPosition", "ClearWatchDog", "ClearWatchDogActor",
				 "ClearWatchDogAtPosition", "GetCurrentWdIndex", "GetWdIndex", "IsWatched", "MoveWatchDogAtPosition", "ResetCurrentWdIndex", "TryWatchdogClear",
				 "TryWatchdogClearActor", "WatchdogArm", "WatchdogClear", "WatchdogClearActor", "WatchdogUnstickStale", "LockActors", "EndDualAnimBothActors",
				 "EndDualAnimFirstActor", "PlayDualAnim", "PlayDualAnimAlone", "StartDualAnim", "StartDualAnimAlone", "ScaleActorBack", "ScaleActorToOther", "Snap",
				 "SyncActorLocation", "SyncMarkerLocation", "AddHeelEffect", "AddHeelNiOverride", "AddHeels", "RemoveHeelEffect", "RemoveHeelNiOverride", "RemoveHeels",
				 "SetupNiOverride" }) {
			Shim::Quiet("DOM_Animator", fn);
		}
	}
}
