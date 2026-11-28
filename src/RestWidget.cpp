#include "RestInternal.h"

#include "Forms.h"
#include "Settings.h"
#include "Vm.h"

// DOM_MessageWidget (W <line>) and DOM_MCM (MCM <line>).
//  - The widget: DoM's SkyUI text widgets (one per notification section) became HUD lines. DisplayMessage /
//    DisplayPlayerMessage / the MessageText setter show the text; the look (font, colour, size, alignment, width,
//    position) is kept per widget so the getters answer what was set, and has no effect on the HUD line. The widget
//    is a Quest script here (no SKI_WidgetBase), so SkyUI's widget events never come.
//  - The MCM: there is no MCM. Every setting lives in the SKSE Menu Framework page (Settings.*, Settings.user.json);
//    DoM's MCM events (OnConfigOpen, OnPageReset, OnOption*) never come (DOM_MCM is no SKI_ConfigBase here), and its
//    page builders, the settings file import / export and the debug buttons had no caller outside the MCM.
namespace CoD::Rest::Detail
{
	namespace
	{
		struct Look
		{
			std::string text, font{ "$EverywhereFont" }, align{ "center" };
			std::int32_t color{ 0xFFFFFF }, size{ 24 }, width{ 512 }, x{ 0 }, y{ 0 };
			bool         visible{ true };
		};
		std::unordered_map<RE::FormID, Look> g_widgets;  // per widget quest (runtime)

		Look& Of(C& c)
		{
			auto* q = c.Self<RE::TESQuest*>();
			return g_widgets[q ? q->GetFormID() : 0];
		}

		// MCM 3124 getAnglePlayer: the bearing of the actor from the player, 0..360
		float AnglePlayer(RE::Actor* a_actor)
		{
			auto* player = Player();
			if (!a_actor || !player) {
				return 0.0f;
			}
			const auto  d = a_actor->GetPosition() - player->GetPosition();
			float       angle = RE::rad_to_deg(std::atan2(d.x, d.y));
			while (angle < 0.0f) {
				angle += 360.0f;  // DoM bug, fixed: "angle = 360.0 - angle" (MCM 3128) made -100 into 460 ("north" instead of west)
			}
			while (angle > 360.0f) {
				angle -= 360.0f;
			}
			return angle;
		}

		std::string Direction(RE::Actor* a_actor)  // MCM 3138
		{
			static constexpr const char* dirs[] = { "to your north.", "to your northeast.", "to your east.", "to your southeast", "to your south.",
				"to your southwest.", "to your west.", "to your northwest.", "to your north." };
			const float a = AnglePlayer(a_actor);
			return dirs[std::clamp(static_cast<int>((a + 22.5f) / 45.0f), 0, 8)];
		}

		std::string Distance(RE::Actor* a_actor)  // MCM 3163: 1000 units = 14.28 m
		{
			auto* player = Player();
			float d = a_actor && player ? a_actor->GetPosition().GetDistance(player->GetPosition()) * 0.01428f : 0.0f;
			std::string units = " metres";
			if (d > 1000.0f) {
				d /= 1000.0f;
				units = " kilometres";
			}
			return std::to_string(static_cast<int>(d)) + units;
		}
	}

	void DefineWidget()
	{
		const auto W = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_MessageWidget", a_fn, std::move(a_handler)); };
		W("DisplayMessage", [](C& c) { Of(c).text = c.Arg<std::string>(0); Widget::Show(Of(c).text, false); });
		W("DisplayPlayerMessage", [](C& c) { Of(c).text = c.Arg<std::string>(0); Widget::Show(Of(c).text, true); });
		W("ClearMessage", [](C& c) { Of(c).text.clear(); });
		W("get:MessageText", [](C& c) { c.Return(Of(c).text); });
		W("set:MessageText", [](C& c) { Of(c).text = c.Arg<std::string>(0); Widget::Show(Of(c).text, false); });
		W("UpdateWidgetText", [](C& c) { Of(c).text = c.Arg<std::string>(0); });
		W("get:Font", [](C& c) { c.Return(Of(c).font); });
		W("set:Font", [](C& c) { Of(c).font = c.Arg<std::string>(0); });
		W("UpdateWidgetFont", [](C& c) { Of(c).font = c.Arg<std::string>(0); });
		W("get:Align", [](C& c) { c.Return(Of(c).align); });
		W("set:Align", [](C& c) { Of(c).align = c.Arg<std::string>(0); });
		W("UpdateWidgetTextAlignment", [](C& c) { Of(c).align = c.Arg<std::string>(0); });
		W("get:TextColor", [](C& c) { c.Return(Of(c).color); });
		W("set:TextColor", [](C& c) { Of(c).color = c.Arg<std::int32_t>(0); });
		W("UpdateWidgetTextColor", [](C& c) { Of(c).color = c.Arg<std::int32_t>(0); });
		W("get:TextSize", [](C& c) { c.Return(Of(c).size); });
		W("set:TextSize", [](C& c) { Of(c).size = c.Arg<std::int32_t>(0); });
		W("UpdateWidgetTextSize", [](C& c) { Of(c).size = c.Arg<std::int32_t>(0); });
		W("get:WidgetWidth", [](C& c) { c.Return(Of(c).width); });
		W("set:WidgetWidth", [](C& c) { Of(c).width = c.Arg<std::int32_t>(0); });
		W("UpdateWidgetWidth", [](C& c) { Of(c).width = c.Arg<std::int32_t>(0); });
		W("get:Visible", [](C& c) { c.Return(Of(c).visible); });
		W("set:Visible", [](C& c) { Of(c).visible = c.Arg<bool>(0); });
		W("UpdateWidgetVisible", [](C& c) { Of(c).visible = c.Arg<bool>(0); });
		W("get:IsReadyForUpdate", [](C& c) { c.Return(true); });  // a HUD line never queues
		W("get:DebugText", [](C& c) { c.Return(std::string("Widget (HUD line): ") + Of(c).text); });
		W("MoveTo", [](C& c) { Of(c).x = c.Arg<std::int32_t>(0); Of(c).y = c.Arg<std::int32_t>(1); });
		W("GetDimensions", [](C& c) { c.Return(std::vector<float>{ static_cast<float>(Of(c).width), static_cast<float>(Of(c).size) }); });
		W("GetWidgetSource", [](C& c) { c.Return(std::string("")); });
		W("GetWidgetType", [](C& c) { c.Return(std::string("DOM_MessageWidget")); });
		W("Test", [](C& c) { Widget::Show("DOM widget test " + c.Arg<std::string>(0), false); });
		W("Log", [](C& c) { logger::info("widget: {}", c.Arg<std::string>(0)); });
		// SkyUI's widget events and the widget's own update loop: the widget is no SKI_WidgetBase here, a HUD line is
		// shown at once (W 65 OnUpdate / 69 Update / 218-264 OnWidget*)
		for (const char* fn : { "OnUpdate", "Update", "OnWidgetInit", "OnWidgetLoad", "OnWidgetReset" }) {
			Shim::Quiet("DOM_MessageWidget", fn);
		}
	}

	void DefineMcm()
	{
		const auto M = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_MCM", a_fn, std::move(a_handler)); };
		M("GetVersionString", [](C& c) {  // MCM 1819: DOM_Version
			auto* g = Forms::PropAs<RE::TESGlobal>("DOM_MCM", "DOM_Version");
			c.Return(std::to_string(g ? static_cast<int>(g->value) : 0));
		});
		M("PlayerAddItemOnce", [](C& c) {  // MCM 6981
			auto* obj = c.Arg<RE::TESForm*>(0) ? c.Arg<RE::TESForm*>(0)->As<RE::TESBoundObject>() : nullptr;
			auto* player = Player();
			if (!obj || !player) {
				return;
			}
			const auto counts = player->GetInventoryCounts([obj](RE::TESBoundObject& o) { return &o == obj; });
			if (counts.find(obj) == counts.end()) {
				player->AddObjectToContainer(obj, nullptr, 1, nullptr);
			}
		});
		M("getAnglePlayer", [](C& c) { c.Return(AnglePlayer(c.Arg<RE::Actor*>(0))); });
		M("GetDirectionString", [](C& c) { c.Return(Direction(c.Arg<RE::Actor*>(0))); });
		M("GetDistanceString", [](C& c) { c.Return(Distance(c.Arg<RE::Actor*>(0))); });
		M("GetPositionString", [](C& c) { c.Return(Distance(c.Arg<RE::Actor*>(0)) + " " + Direction(c.Arg<RE::Actor*>(0))); });
		M("LogInfo", [](C& c) { logger::info("mcm: {}", c.Arg<std::string>(0)); });
		M("LogTrace", [](C&) {});
		for (const char* fn : { "OnConfigOpen", "OnDefaultST", "OnGameReload", "OnHighlightST", "OnMenuAcceptST", "OnMenuOpenST", "OnOptionColorAccept",
				 "OnOptionColorOpen", "OnOptionHighLight", "OnOptionInputAccept", "OnOptionInputOpen", "OnOptionKeyMapChange", "OnOptionSelect", "OnPageReset",
				 "OnSliderAcceptST", "OnSliderOpenST", "AddTextOptionForActorTraining", "AddTextOptionForActorTraining2", "CloseMessage", "DoAbusePage",
				 "DoActorRosterPage", "DoCapturePage", "DoColorsPage", "DoDebugPage", "DoEquipmentPage", "DoGenderPage", "DoHotkeysPage", "DoIdlesPage",
				 "DoKinksFemalePage", "DoKinksMalePage", "DoNotificationsPage", "DoNPCsPage", "DoOptionsPage", "DoPersonalityPage", "DoPlayerPage", "DoWheelPage",
				 "GetColorCode", "TextOptionHouse", "toggleAllAnims", "UpdateAbusePage", "UpdateActorInfoPage", "UpdateCapturePage", "UpdateColorsPage",
				 "UpdateDebugPage", "UpdateEquipmentPage", "UpdateFamilyRosterPage", "UpdateFollowerRosterPage", "UpdateGenderPage", "UpdateHotkeysPage",
				 "UpdateIdlesPage", "UpdateKinksFemalePage", "UpdateKinksMalePage", "UpdateNotificationsPage", "UpdateNPCInfoPage", "UpdateNPCsPage",
				 "UpdateOptionsPage", "UpdatePersonalityPage", "UpdatePlayerPage", "UpdatePlayerRosterPage", "UpdateSlaveRosterPage1", "UpdateSlaveRosterPage2",
				 "UpdateSlaveRosterPage3", "UpdateSlaverRosterPage", "UpdateWheelmenuPage", "ValueOption", "LoadSettings", "LoadSettingsFromFile", "SaveSettings",
				 "SaveSettingsToFile", "RegisterAnimations", "SetupTattooNames", "SetupTattooSections", "ResetAllDiaries", "ResetAllMemories", "GetSlaverEquipment" }) {
			Shim::Quiet("DOM_MCM", fn);
		}
	}
}

namespace CoD::Widget
{
	void Show(std::string_view a_text, bool a_player)
	{
		// the notification levels are applied by the callers (the mind's SendNotification*, MindCore.cpp); a line that
		// reaches the widget is shown
		(void)a_player;
		if (!a_text.empty()) {
			CoD::Notify(std::string(a_text));
		}
	}
}
