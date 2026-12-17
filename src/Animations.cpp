#include "Animations.h"

#include "Sex.h"

namespace CoD::Animations
{
	namespace
	{
		std::mutex                                                     g_lock;
		std::unordered_map<RE::FormID, std::unordered_set<std::string>> g_logged;  // actor -> events refused in its current scene
	}

	bool InScene(RE::Actor* a_actor) { return a_actor && Sex::IsAnimating(a_actor); }

	bool Allowed(RE::Actor* a_actor, std::string_view a_what)
	{
		if (!a_actor) {
			return false;
		}
		const auto id = a_actor->GetFormID();
		if (!InScene(a_actor)) {
			// out of the scene: the next scene logs its refusals again
			std::scoped_lock lock(g_lock);
			g_logged.erase(id);
			return true;
		}
		bool first = false;
		{
			std::scoped_lock lock(g_lock);
			first = g_logged[id].emplace(a_what).second;
		}
		if (first) {
			logger::info("anim: skipped {} on {} {:08X}: in a SexLab/OStim scene", a_what, a_actor->GetDisplayFullName(), id);
		}
		return false;
	}

	void OnGame()
	{
		std::scoped_lock lock(g_lock);
		g_logged.clear();
	}
}
