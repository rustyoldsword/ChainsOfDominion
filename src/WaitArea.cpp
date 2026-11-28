#include "WaitArea.h"

#include "Forms.h"

namespace CoD::WaitArea
{
	namespace
	{
		constexpr std::int8_t   kCurrentLoc = 31;   // package data "current_loc" of DOM0ActorAliasPackageTemplate
		constexpr std::uint32_t kPluginRadius = 300;  // its radius in the plugin
		// the distances DoM itself gives the six Sandbox branches (radius4m .. radius128m), now used as their area
		constexpr std::array<std::uint32_t, 6> kModeRadius{ 256, 512, 1024, 2048, 4096, 8192 };

		RE::TESPackage* g_template{ nullptr };

		RE::PackageLocation* CurrentLoc(RE::TESPackage* a_package)
		{
			auto* custom = a_package ? skyrim_cast<RE::TESCustomPackageData*>(a_package->data) : nullptr;
			if (!custom || !custom->data.data || !custom->data.uids) {
				return nullptr;
			}
			for (std::uint16_t i = 0; i < custom->data.dataSize; ++i) {
				if (custom->data.uids[i] != kCurrentLoc) {
					continue;
				}
				auto* location = skyrim_cast<RE::BGSPackageDataLocation*>(custom->data.data[i]);
				return location ? location->pointer : nullptr;
			}
			return nullptr;
		}

		bool FromTemplate(RE::TESPackage* a_package)
		{
			auto* custom = a_package ? skyrim_cast<RE::TESCustomPackageData*>(a_package->data) : nullptr;
			return custom && g_template && (a_package == g_template || custom->templateParent == g_template);
		}
	}

	void Install()
	{
		g_template = Forms::Get<RE::TESPackage>("DOM0ActorAliasPackageTemplate");
		auto* first = Forms::Get<RE::TESPackage>("DOM2ActorAliasPackage001");
		auto* second = Forms::Get<RE::TESPackage>("DOM2ActorAliasPackage002");
		auto* a = CurrentLoc(first);
		auto* b = CurrentLoc(second);
		auto* t = CurrentLoc(g_template);
		if (!g_template || !a) {
			logger::warn("wait area: DoM's alias package template or its 'current_loc' data not found - wait distances stay as in the plugin");
			g_template = nullptr;
			return;
		}
		logger::info("wait area: alias packages {} their own area (radius {} in the plugin){}", a != b && a != t ? "carry" : "SHARE",
			a->rad, a != b && a != t ? "" : " - a wait distance set for one slave is used by every slave");
	}

	void Update(RE::Actor* a_actor, bool a_sandboxing, int a_waitMode)
	{
		if (!g_template || !a_actor) {
			return;
		}
		auto* package = a_actor->GetCurrentPackage();
		if (!FromTemplate(package)) {
			return;  // not DoM's alias package (a scene, a package override): nothing of ours
		}
		auto* location = CurrentLoc(package);
		if (!location) {
			return;
		}
		const auto wanted = a_sandboxing ? kModeRadius[static_cast<std::size_t>(std::clamp(a_waitMode, 0, 5))] : kPluginRadius;
		if (location->rad == wanted) {
			return;
		}
		const auto old = location->rad;
		location->rad = wanted;
		a_actor->EvaluatePackage(true, false);  // the sandbox picks its area when the procedure starts
		logger::info("wait area: {} {:08X} area {} -> {} ({})", a_actor->GetDisplayFullName(), a_actor->GetFormID(), old, wanted,
			a_sandboxing ? "waits and keeps busy, wait distance " + std::to_string(std::clamp(a_waitMode, 0, 5)) : std::string("not waiting"));
	}
}
