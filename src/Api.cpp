#include "Api.h"

#include "Diary.h"
#include "Forms.h"
#include "Mind.h"
#include "MindState.h"
#include "Personality.h"
#include "Registry.h"
#include "Settings.h"
#include "Shim.h"
#include "Util.h"
#include "Vm.h"

// Diary of Mine 8.5.6f DOM_API.psc (API), DOM_SendEvt.psc (EV), DOM_Actor.psc (A); line numbers in the comments.
namespace CoD::Api
{
	namespace
	{
		using C = Shim::Call;

		// ------------------------------------------------------------------------------------------ the switches
		RE::BSScript::Variable* SendEvtSwitch(const char* a_property)  // DOM_SendEvt's auto property (saved with the game)
		{
			auto* home = Forms::Home("DOM_SendEvt");
			return home ? Vm::Property(home, "DOM_SendEvt", a_property) : nullptr;
		}

		RE::BGSRefAlias* SlotOf(RE::Actor* a_actor)  // the slave slot the captive is held in
		{
			const auto* person = Registry::Find(a_actor);
			if (!person || !person->Is(Registry::kCaptive)) {
				return nullptr;
			}
			auto* quest = RE::TESForm::LookupByID<RE::TESQuest>(person->aliasQuest);
			if (!quest) {
				return nullptr;
			}
			for (auto* alias : quest->aliases) {
				if (alias && static_cast<std::int32_t>(alias->aliasID) == person->aliasID) {
					return skyrim_cast<RE::BGSRefAlias*>(alias);
				}
			}
			return nullptr;
		}

		RE::BSTSmartPointer<RE::BSScript::Object> SlotScript(RE::Actor* a_actor, const char* a_class)  // the slot's DOM_Actor / DOM_Mind
		{
			RE::BSTSmartPointer<RE::BSScript::Object> object;
			auto*                                     alias = SlotOf(a_actor);
			auto*                                     vm = Vm::Get();
			auto*                                     policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
			if (alias && policy) {
				vm->FindBoundObject(policy->GetHandleForObject(RE::BGSRefAlias::VMTYPEID, alias), a_class, object);
			}
			return object;
		}

		RE::BSScript::Variable* ActorSwitch(RE::Actor* a_actor, const char* a_property)  // DOM_Actor.sendExternalEventToggle*
		{
			auto object = SlotScript(a_actor, "DOM_Actor");
			return object ? object->GetProperty(a_property) : nullptr;
		}

		// EV 54-275: which switch a signature answers to
		int LevelOf(std::string_view a_sig)
		{
			if (a_sig == "SSBS" || a_sig == "SSSBS") {
				return 3;
			}
			if (a_sig == "SFB" || a_sig == "SSFB" || a_sig == "SSB" || a_sig == "SASB" || a_sig == "SSSB") {
				return 2;
			}
			if (a_sig == "SI" || a_sig == "SSI" || a_sig == "SSF") {
				return 1;
			}
			return 0;  // S, SS, SSS
		}

		constexpr const char* kGlobal[4] = { "sendDOMExternalEventToggle", "sendDOMExternalEventToggleExt", "sendDOMExternalEventToggleExt2",
			"sendDOMExternalEventToggleExt3" };
		constexpr const char* kActor[4] = { "sendExternalEventToggle", "sendExternalEventToggleExt", "sendExternalEventToggleExt2",
			"sendExternalEventToggleExt3" };

		bool GlobalOn(int a_level)
		{
			auto* v = SendEvtSwitch(kGlobal[std::clamp(a_level, 0, 3)]);
			return v && v->GetBool();
		}

		void SetGlobal(int a_level, bool a_on)  // EV 38-52
		{
			if (auto* v = SendEvtSwitch(kGlobal[std::clamp(a_level, 0, 3)])) {
				v->SetBool(a_on);
			}
			logger::info("api: global external events, level {}, {}", a_level, a_on ? "on" : "off");
		}

		// --------------------------------------------------------------------------------------- the mod events
		void PushFrom(std::int32_t a_handle, std::shared_ptr<const std::vector<Arg>> a_args, std::size_t a_i, std::shared_ptr<const std::string> a_name)
		{
			if (a_i >= a_args->size()) {
				if (!Vm::CallStatic("ModEvent", "Send", Vm::Callback{}, a_handle)) {
					logger::warn("api: mod event {} could not be sent", *a_name);
				}
				return;
			}
			auto next = Vm::OnResult([a_handle, a_args, a_i, a_name](RE::BSScript::Variable) { PushFrom(a_handle, a_args, a_i + 1, a_name); });
			const auto& a = (*a_args)[a_i];
			bool        ok = false;
			switch (a.type) {
			case Arg::Type::Form:
				ok = Vm::CallStatic("ModEvent", "PushForm", next, a_handle, RE::TESForm::LookupByID(a.form));
				break;
			case Arg::Type::String:
				ok = Vm::CallStatic("ModEvent", "PushString", next, a_handle, RE::BSFixedString(a.text));
				break;
			case Arg::Type::Float:
				ok = Vm::CallStatic("ModEvent", "PushFloat", next, a_handle, a.number);
				break;
			case Arg::Type::Int:
				ok = Vm::CallStatic("ModEvent", "PushInt", next, a_handle, a.integer);
				break;
			case Arg::Type::Bool:
				ok = Vm::CallStatic("ModEvent", "PushBool", next, a_handle, a.flag);
				break;
			}
			if (!ok) {
				logger::warn("api: mod event {} failed at argument {}", *a_name, a_i + 1);
				Vm::CallStatic("ModEvent", "Release", Vm::Callback{}, a_handle);
			}
		}

		bool Verbose() { return Settings::Bool("VerboseMode"); }

		// EV: "DOMOn<order>" with the sender first
		void Global(std::string_view a_sig, RE::TESForm* a_sender, std::string_view a_order, std::vector<Arg> a_args)
		{
			if (!GlobalOn(LevelOf(a_sig))) {
				return;
			}
			a_args.insert(a_args.begin(), Arg::Of(a_sender));
			SendModEvent("DOMOn" + std::string(a_order), std::move(a_args));
		}

		// EV 400-512 SendActorExternalEvent*: "DOMOn<event><formid>", no switch of its own
		void PerActor(RE::Actor* a_actor, std::string_view a_event, std::vector<Arg> a_args)
		{
			a_args.insert(a_args.begin(), Arg::Of(a_actor));
			SendModEvent("DOMOn" + std::string(a_event) + Util::FormIDString(a_actor), std::move(a_args));
		}

		// --------------------------------------------------------------------------------------- DOM_API helpers
		RE::Actor* AliasActor(C& c, std::size_t i)  // a DOM_Actor argument
		{
			auto* alias = c.Arg<RE::BGSRefAlias*>(i);
			return alias ? alias->GetActorReference() : nullptr;
		}

		std::string Name(RE::Actor* a) { return a ? a->GetDisplayFullName() : std::string("None"); }

		void ApiLog(const std::string& a_msg, bool a_trace)  // API 917 / 922: "DOM_API: ..."
		{
			if (!a_trace || Verbose()) {
				logger::info("DOM_API: {}", a_msg);
			}
		}

		std::array<float, 12> Traits(RE::Actor* a_actor) { return Personality::Ensure(a_actor); }  // DOMGenerator.GetNPCTraits

		// DOM_Generator.SetNPCTraits (4698): a captive's mind takes the values (branch B), anyone else's trait factions
		void SetTraits(RE::Actor* a_actor, const std::vector<float>& a_traits)
		{
			if (auto* mind = Mind::Find(a_actor)) {
				mind->SetHEXACOValues(a_traits);
			} else {
				Personality::SetTraits(a_actor, a_traits);
			}
		}

		// API 227-337 SetHEXACO / SetPRISM / SetAllTraits: a_first = the first trait the values replace
		bool SetSomeTraits(RE::Actor* a_actor, const std::vector<float>& a_values, std::size_t a_first, std::size_t a_count, const char* a_fn)
		{
			if (!a_actor || a_values.size() < a_count || (a_count == 6 && a_values.size() != 6)) {
				ApiLog(std::format("[{}] ERROR: The array passed to {} must be of length {}!", a_fn, a_fn, a_count), false);
				return false;
			}
			const auto       all = Traits(a_actor);
			std::vector<float> traits(all.begin(), all.end());
			bool             changed = false;
			for (std::size_t i = 0; i < a_count; ++i) {
				if (a_values[i] != traits[a_first + i]) {
					traits[a_first + i] = a_values[i];
					changed = true;
					ApiLog(std::format("[{}] {} was set to {}.", a_fn, Personality::TraitName(static_cast<int>(a_first + i)), a_values[i]), true);
				}
			}
			if (changed) {
				SetTraits(a_actor, traits);
			}
			return true;
		}

		// DOM_Core.SendNotification* (7109-7185) without the widget: the HUD line when that message level is on
		void Notification(const std::string& a_msg, int a_type)
		{
			static constexpr std::array<const char*, 6> keys{ "MessageLevel0", "MessageLevel1", "MessageLevel2", "MessageLevel3", "MessageLevel4", "MessageLevel5" };
			const int level = a_type >= 0 && a_type <= 4 ? a_type : 5;  // API 820: 0 friends, 1 action, 2 emotion, 3 abuse, 4 order, else general
			logger::info("api: notification \"{}\"", a_msg);
			if (Settings::Bool(keys[static_cast<std::size_t>(level)])) {
				Notify(a_msg);
			}
		}

		// UIExtensions.GetMenu("UIWheelMenu"): the wheel menu quest (Quest.GetQuest by its EditorID)
		RE::TESQuest* WheelMenu()
		{
			static RE::TESQuest* wheel = nullptr;
			if (!wheel) {
				if (auto* data = RE::TESDataHandler::GetSingleton()) {
					for (auto* quest : data->GetFormArray<RE::TESQuest>()) {
						if (quest && quest->GetFormEditorID() && Lower(quest->GetFormEditorID()) == "uiwheelmenu") {
							wheel = quest;
							break;
						}
					}
				}
			}
			return wheel;
		}

		void WheelSet(RE::TESQuest* a_menu, int a_index, const std::string& a_label, const std::string& a_text, bool a_enabled)  // UIMenuBase.SetPropertyIndex*
		{
			Vm::CallMethod(a_menu, "UIMenuBase", "SetPropertyIndexBool", Vm::Callback{}, RE::BSFixedString("optionEnabled"), static_cast<std::int32_t>(a_index), a_enabled);
			Vm::CallMethod(a_menu, "UIMenuBase", "SetPropertyIndexString", Vm::Callback{}, RE::BSFixedString("optionText"), static_cast<std::int32_t>(a_index),
				RE::BSFixedString(a_text));
			Vm::CallMethod(a_menu, "UIMenuBase", "SetPropertyIndexString", Vm::Callback{}, RE::BSFixedString("optionLabelText"), static_cast<std::int32_t>(a_index),
				RE::BSFixedString(a_label));
		}

		std::string BehaviourName(RE::Actor* a_actor)  // DOM_Actor.behaviour as DoM spelled it
		{
			using B = Registry::Behaviour;
			const auto* person = Registry::Find(a_actor);
			if (!person) {
				return "do_nothing";
			}
			switch (person->behaviour) {
			case B::None:
				return "do_nothing";
			case B::Follow:
				return "follow_player";
			case B::Sandbox:
				return "wait_sandbox";
			case B::Fleeing:
				return "flee_and_cower";
			default:
				return Registry::Name(person->behaviour);
			}
		}

		void DefineSendEvt()
		{
			const auto E = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_SendEvt", a_fn, std::move(a_handler)); };
			E("Initialize", [](C&) { logger::info("api: DOM_SendEvt.Initialize - native"); });
			E("LogInfo", [](C& c) { logger::info("DOM_SendEvt: {}", c.Arg<std::string>(0)); });
			E("LogTrace", [](C& c) { if (Verbose()) { logger::info("DOM_SendEvt: {}", c.Arg<std::string>(0)); } });
			E("SendBootstrapEvents", [](C&) {});  // EV 27: "Unused function" in DoM; DOM01/DOM02.RegisterForBootstrap are native here
			E("SetSendExternalEvents", [](C& c) { SetGlobal(0, c.Arg<bool>(0)); });
			E("SetSendExternalEventsExt", [](C& c) { SetGlobal(1, c.Arg<bool>(0)); });
			E("SetSendExternalEventsExt2", [](C& c) { SetGlobal(2, c.Arg<bool>(0)); });
			E("SetSendExternalEventsExt3", [](C& c) { SetGlobal(3, c.Arg<bool>(0)); });
			const auto F = [](C& c) { return c.Arg<RE::TESForm*>(0); };
			const auto S = [](C& c, std::size_t i) { return Arg::Of(c.Arg<std::string>(i)); };
			const auto B = [](C& c, std::size_t i) { return Arg::Of(c.Arg<bool>(i)); };
			const auto Fl = [](C& c, std::size_t i) { return Arg::Of(c.Arg<float>(i)); };
			const auto I = [](C& c, std::size_t i) { return Arg::Of(c.Arg<std::int32_t>(i)); };
			const auto O = [](C& c) { return c.Arg<std::string>(1); };
			// SendDOMExternalEvent<sig>(sender, the_order, ...) (EV 54-275)
			E("SendDOMExternalEventS", [=](C& c) { Global("S", F(c), O(c), {}); });
			E("SendDOMExternalEventSS", [=](C& c) { Global("SS", F(c), O(c), { S(c, 2) }); });
			E("SendDOMExternalEventSSS", [=](C& c) { Global("SSS", F(c), O(c), { S(c, 2), S(c, 3) }); });
			E("SendDOMExternalEventSI", [=](C& c) { Global("SI", F(c), O(c), { I(c, 2) }); });
			E("SendDOMExternalEventSSI", [=](C& c) { Global("SSI", F(c), O(c), { S(c, 2), I(c, 3) }); });
			E("SendDOMExternalEventSSF", [=](C& c) { Global("SSF", F(c), O(c), { S(c, 2), Fl(c, 3) }); });
			E("SendDOMExternalEventSFB", [=](C& c) { Global("SFB", F(c), O(c), { Fl(c, 2), B(c, 3) }); });
			E("SendDOMExternalEventSSFB", [=](C& c) { Global("SSFB", F(c), O(c), { S(c, 2), Fl(c, 3), B(c, 4) }); });
			E("SendDOMExternalEventSSB", [=](C& c) { Global("SSB", F(c), O(c), { S(c, 2), B(c, 3) }); });
			E("SendDOMExternalEventSASB", [=](C& c) { Global("SASB", F(c), O(c), { Arg::Of(c.Arg<RE::TESForm*>(2)), S(c, 3), B(c, 4) }); });
			E("SendDOMExternalEventSSSB", [=](C& c) { Global("SSSB", F(c), O(c), { S(c, 2), S(c, 3), B(c, 4) }); });
			E("SendDOMExternalEventSSBS", [=](C& c) { Global("SSBS", F(c), O(c), { S(c, 2), B(c, 3), S(c, 4) }); });
			E("SendDOMExternalEventSSSBS", [=](C& c) { Global("SSSBS", F(c), O(c), { S(c, 2), S(c, 3), B(c, 4), S(c, 5) }); });
			// SendActorExternalEvent<sig>(akRef, the_event, ...) (EV 400-512): always sent
			const auto A = [](C& c) { return c.Arg<RE::Actor*>(0); };
			E("SendActorExternalEventS", [=](C& c) { PerActor(A(c), O(c), {}); });
			E("SendActorExternalEventSS", [=](C& c) { PerActor(A(c), O(c), { S(c, 2) }); });
			E("SendActorExternalEventSSS", [=](C& c) { PerActor(A(c), O(c), { S(c, 2), S(c, 3) }); });
			E("SendActorExternalEventSI", [=](C& c) { PerActor(A(c), O(c), { I(c, 2) }); });
			E("SendActorExternalEventSSI", [=](C& c) { PerActor(A(c), O(c), { S(c, 2), I(c, 3) }); });
			E("SendActorExternalEventSSF", [=](C& c) { PerActor(A(c), O(c), { S(c, 2), Fl(c, 3) }); });
			E("SendActorExternalEventSFB", [=](C& c) { PerActor(A(c), O(c), { Fl(c, 2), B(c, 3) }); });
			E("SendActorExternalEventSSFB", [=](C& c) { PerActor(A(c), O(c), { S(c, 2), Fl(c, 3), B(c, 4) }); });
			E("SendActorExternalEventSSB", [=](C& c) { PerActor(A(c), O(c), { S(c, 2), B(c, 3) }); });
			E("SendActorExternalEventSSSB", [=](C& c) { PerActor(A(c), O(c), { S(c, 2), S(c, 3), B(c, 4) }); });
			E("SendActorExternalEventSSBS", [=](C& c) { PerActor(A(c), O(c), { S(c, 2), B(c, 3), S(c, 4) }); });
			E("SendActorExternalEventSSSBS", [=](C& c) { PerActor(A(c), O(c), { S(c, 2), S(c, 3), B(c, 4), S(c, 5) }); });
			// SendDOMOrder / SendDOMEvent (EV 277-318): "DOMOnEvent<order><formid>", switched by the MCM settings
			E("SendDOMOrder", [=](C& c) {
				if (!Settings::Bool("sendDOMOrders")) {
					return;
				}
				auto* sender = F(c);
				SendModEvent("DOMOnEvent" + O(c) + Util::FormIDString(sender), { Arg::Of(sender), Arg::Of(O(c)), S(c, 2), B(c, 3) });
			});
			E("SendDOMEvent", [=](C& c) {
				if (!Settings::Bool("sendDOMEvents")) {
					return;
				}
				auto* sender = F(c);
				SendModEvent("DOMOnEvent" + O(c) + Util::FormIDString(sender), { Arg::Of(sender), Arg::Of(O(c)), Fl(c, 2), I(c, 3), S(c, 4) });
			});
		}

		void DefineActorEvents()
		{
			// DOM_Actor.SetSendExternalEvents* (A 2016-2033) and SendExternalEvent* (A 2042-2178), on the captive's slot
			const auto A = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Actor", a_fn, std::move(a_handler)); };
			for (int level = 0; level < 4; ++level) {
				static constexpr const char* names[4] = { "SetSendExternalEvents", "SetSendExternalEventsExt", "SetSendExternalEventsExt2", "SetSendExternalEventsExt3" };
				Shim::On("DOM_Actor", names[level], [level](C& c) {
					auto* actor = c.SelfActor();
					if (auto* v = ActorSwitch(actor, kActor[level])) {
						v->SetBool(c.Arg<bool>(0));
						logger::info("api: {} {:08X}: actor events level {} {}", Name(actor), actor ? actor->GetFormID() : 0, level, c.Arg<bool>(0) ? "on" : "off");
					}
				});
			}
			const auto S = [](C& c, std::size_t i) { return Arg::Of(c.Arg<std::string>(i)); };
			const auto B = [](C& c, std::size_t i) { return Arg::Of(c.Arg<bool>(i)); };
			const auto Fl = [](C& c, std::size_t i) { return Arg::Of(c.Arg<float>(i)); };
			const auto I = [](C& c, std::size_t i) { return Arg::Of(c.Arg<std::int32_t>(i)); };
			const auto Ev = [](C& c) { return c.Arg<std::string>(0); };
			A("SendExternalEventS", [=](C& c) { ActorEvent(c.SelfActor(), "S", Ev(c), {}); });
			A("SendExternalEventSS", [=](C& c) { ActorEvent(c.SelfActor(), "SS", Ev(c), { S(c, 1) }); });
			A("SendExternalEventSSS", [=](C& c) { ActorEvent(c.SelfActor(), "SSS", Ev(c), { S(c, 1), S(c, 2) }); });
			A("SendExternalEventSI", [=](C& c) { ActorEvent(c.SelfActor(), "SI", Ev(c), { I(c, 1) }); });
			A("SendExternalEventSSI", [=](C& c) { ActorEvent(c.SelfActor(), "SSI", Ev(c), { S(c, 1), I(c, 2) }); });
			A("SendExternalEventSSF", [=](C& c) { ActorEvent(c.SelfActor(), "SSF", Ev(c), { S(c, 1), Fl(c, 2) }); });
			A("SendExternalEventSFB", [=](C& c) { ActorEvent(c.SelfActor(), "SFB", Ev(c), { Fl(c, 1), B(c, 2) }); });
			A("SendExternalEventSSFB", [=](C& c) { ActorEvent(c.SelfActor(), "SSFB", Ev(c), { S(c, 1), Fl(c, 2), B(c, 3) }); });
			A("SendExternalEventSSB", [=](C& c) { ActorEvent(c.SelfActor(), "SSB", Ev(c), { S(c, 1), B(c, 2) }); });
			A("SendExternalEventSASB", [=](C& c) { ActorEvent(c.SelfActor(), "SASB", Ev(c), { Arg::Of(c.Arg<RE::TESForm*>(1)), S(c, 2), B(c, 3) }); });
			A("SendExternalEventSSSB", [=](C& c) { ActorEvent(c.SelfActor(), "SSSB", Ev(c), { S(c, 1), S(c, 2), B(c, 3) }); });
			A("SendExternalEventSSBS", [=](C& c) { ActorEvent(c.SelfActor(), "SSBS", Ev(c), { S(c, 1), B(c, 2), S(c, 3) }); });
			A("SendExternalEventSSSBS", [=](C& c) { ActorEvent(c.SelfActor(), "SSSBS", Ev(c), { S(c, 1), S(c, 2), B(c, 3), S(c, 4) }); });
		}

		void DefineApi()
		{
			const auto P = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_API", a_fn, std::move(a_handler)); };
			const auto A = [](C& c, std::size_t i) { return c.Arg<RE::Actor*>(i); };
			P("Initialize", [](C&) { logger::info("api: DOM_API.Initialize - native"); });
			P("LogInfo", [](C& c) { ApiLog(c.Arg<std::string>(0), false); });
			P("LogTrace", [](C& c) { ApiLog(c.Arg<std::string>(0), true); });
			P("GetDOMActor", [A](C& c) {  // API 146
				auto* actor = A(c, 0);
				auto  object = SlotScript(actor, "DOM_Actor");
				if (!object) {
					ApiLog(std::format("[GetDOMActor] ERROR: Could not find a DOM_Actor for {}!", Name(actor)), false);
				}
				c.ReturnScript(object);
			});
			P("GetDOM_MindFromActor", [A](C& c) {  // API 713
				auto* actor = A(c, 0);
				auto  object = SlotScript(actor, "DOM_Mind");
				if (!object) {
					ApiLog(std::format("[GetDOM_MindFromActor] ERROR: Could not get a DOM_Mind for {} because they are not a slave or slaver!", Name(actor)), false);
				}
				c.ReturnScript(object);
			});
			P("GetActorDescription", [A](C& c) { c.Return(A(c, 0) ? Personality::ActorJournal(A(c, 0), true) : std::string{}); });
			P("GetActorJournal", [A](C& c) { c.Return(A(c, 0) ? Personality::ActorJournal(A(c, 0), false) : std::string{}); });
			P("GetDOMTraits", [A](C& c) {
				const auto t = Traits(A(c, 0));
				c.Return(std::vector<float>(t.begin(), t.end()));
			});
			const auto in = [](RE::Actor* a, const char* p) {
				auto* faction = Forms::PropAs<RE::TESFaction>("DOM_API", p);
				return a && faction && Registry::In(a, faction);
			};
			P("IsDOMActor", [A, in](C& c) { c.Return(in(A(c, 0), "DOMActorFaction")); });
			P("IsDOMSlave", [A, in](C& c) { c.Return(in(A(c, 0), "DOMPlayerSlaveFaction")); });
			P("IsDOMSlaver", [A, in](C& c) { c.Return(in(A(c, 0), "DOMPlayerSlaverFaction")); });
			P("GetDOMPrice", [A](C& c) { c.Return(static_cast<std::int32_t>(Diary::ActorPrice(A(c, 0)))); });
			P("RegisterDrink", [](C& c) {  // API 179
				auto* drink = c.Arg<RE::TESForm*>(0);
				if (!drink) {
					ApiLog("[RegisterDrink] ERROR: Form passed to RegisterDrink cannot be None!", false);
					c.Return(false);
					return;
				}
				// DoM bug, fixed: DoM added "the_drink as Faction" (API 184), which is None for a drink, so nothing was ever registered
				if (auto* list = Forms::PropAs<RE::BGSListForm>("DOM_Core", "AlcoholicDrinksExtendedList"); list && !list->HasForm(drink)) {
					list->AddForm(drink);
				}
				c.Return(true);
			});
			const auto part = [](RE::Actor* a, std::size_t a_first) {
				const auto t = Traits(a);
				return std::vector<float>(t.begin() + static_cast<std::ptrdiff_t>(a_first), t.begin() + static_cast<std::ptrdiff_t>(a_first + 6));
			};
			P("GetHEXACO", [A, part](C& c) { c.Return(part(A(c, 0), 0)); });
			P("GetPRISM", [A, part](C& c) { c.Return(part(A(c, 0), 6)); });
			P("GetFACET", [A, part](C& c) { c.Return(part(A(c, 0), 6)); });  // API 213: backward compatibility
			P("GetAllTraits", [A](C& c) {
				const auto t = Traits(A(c, 0));
				c.Return(std::vector<float>(t.begin(), t.end()));
			});
			P("SetHEXACO", [A](C& c) { c.Return(SetSomeTraits(A(c, 0), c.Arg<std::vector<float>>(1), 0, 6, "SetHEXACO")); });
			P("SetPRISM", [A](C& c) { c.Return(SetSomeTraits(A(c, 0), c.Arg<std::vector<float>>(1), 6, 6, "SetPRISM")); });
			// DoM bug, fixed: SetFACET called SetPRISM and returned nothing (API 256), so it always answered false
			P("SetFACET", [A](C& c) { c.Return(SetSomeTraits(A(c, 0), c.Arg<std::vector<float>>(1), 6, 6, "SetFACET")); });
			// API 289: DoM waited up to 300 s for its own start; the native plugin is ready before any script runs
			P("SetAllTraits", [A](C& c) { c.Return(SetSomeTraits(A(c, 0), c.Arg<std::vector<float>>(1), 0, 12, "SetAllTraits")); });
			P("GetHEXACOValue", [](C& c) {  // API 197
				auto*     mind = Mind::Find(AliasActor(c, 0));
				const int i = c.Arg<std::int32_t>(1);
				// DoM bug, fixed: the test was index > n (API 199), so index n read past the end of the array
				if (!mind || i < 0 || i >= static_cast<int>(mind->HEXACO_Traits.size())) {
					ApiLog(std::format("GetHEXACOValue: Could not get value for index={}", i), true);
					c.Return(0.0f);
					return;
				}
				c.Return(mind->HEXACO_Traits[static_cast<std::size_t>(i)]);
			});
			P("SetHEXACOValue", [](C& c) {  // API 188
				auto*     mind = Mind::Find(AliasActor(c, 0));
				const int i = c.Arg<std::int32_t>(1);
				if (!mind || i < 0 || i >= static_cast<int>(mind->HEXACO_Traits.size())) {  // the same off-by-one fixed
					ApiLog(std::format("SetHEXACOValue: Could not set value for index={}", i), true);
					return;
				}
				mind->SetHEXACOValue(i, c.Arg<float>(2));
			});
			const auto mindOf = [](RE::Actor* a, const char* a_fn) {
				auto* mind = Mind::Find(a);
				if (!mind) {
					ApiLog(std::format("[{}] ERROR: a non-DOM actor cannot do this using {}! Sorry!", a_fn, a_fn), false);
				}
				return mind;
			};
			// BlockOrgasm / BlockPlayerOrgasm / TryOrgasm / InjectArousal are Sex.cpp's (the arousal layer)
			P("ForceOrgasm", [A](C& c) {  // API 392
				auto* actor = A(c, 0);
				auto* mind = Mind::Find(actor);
				if (!mind) {  // DoM bug, fixed: DoM read slave.mind before testing slave (API 394)
					ApiLog("[ForceOrgasm] Could not find a mind to orgasm with!", false);
					c.Return(false);
					return;
				}
				// slave.SexlabPlayOrgasm(true) (API 402) is not ported: no orgasm animation or sound
				float amount = mind->MOD_SocialBoldness() * 10.0f;
				const bool male = mind->actorSex % 2 == 0;
				if (male) {
					amount *= 0.20f;
				}
				Notification(std::format("{}'s mind melts as {} is overwhelmed by orgasm", Name(actor), male ? "he" : "she"), 5);
				mind->set_number_of_orgasm(mind->number_of_orgasm() + 1);
				amount *= 5.0f / (static_cast<float>(mind->number_of_orgasm()) + 5.0f);
				if (!Settings::Bool("StaticTraitsMode")) {
					auto t = Traits(actor);
					// DoM bug, fixed: DoM raised FACET[5] (smartness) as "submissivity" and FACET[3] (submissivity) as "sensuality"
					// (API 414-415); here submissivity (trait 9) and sensuality (trait 8), as its comments say
					t[9] += amount * Util::RandG1();
					t[8] += amount * Util::RandG1();
					t[5] += amount * Util::RandG1();  // openness
					SetTraits(actor, std::vector<float>(t.begin(), t.end()));
					mind->ResetModifiers();
				}
				c.Return(true);
			});
			P("CreateWheel", [](C& c) {  // API 431
				int n = c.Arg<std::int32_t>(0);
				if (n > 8) {
					ApiLog("[CreateWheel] WARNING: numEntries must be 8 or less! Only 8 entries will be placed on this wheel.", false);
					n = 8;
				}
				auto* menu = WheelMenu();
				if (!menu) {
					ApiLog("[CreateWheel] ERROR: UIExtensions' wheel menu was not found", false);
					c.ReturnDefault();
					return;
				}
				Vm::CallMethod(menu, "UIMenuBase", "ResetMenu", Vm::Callback{});  // UIExtensions.GetMenu(name, reset = true)
				for (int i = 0; i < n; ++i) {
					WheelSet(menu, i, "none", "none", true);
				}
				c.Return(menu);
			});
			P("SetWheelEntry", [](C& c) {  // API 448
				auto*     menu = c.Arg<RE::TESQuest*>(0);
				const int i = c.Arg<std::int32_t>(1);
				if (i > 7) {
					ApiLog("[SetWheelEntry] ERROR: menuIndex must be 7 or less!", false);
				} else if (menu) {
					WheelSet(menu, i, c.Arg<std::string>(2), c.Arg<std::string>(3), c.Arg<bool>(4));
				}
				c.Return(menu);
			});
			P("BatchSetupWheelEntries", [](C& c) {  // API 461
				auto*      menu = c.Arg<RE::TESQuest*>(0);
				const auto labels = c.Arg<std::vector<std::string>>(1);
				const auto texts = c.Arg<std::vector<std::string>>(2);
				const auto enabled = c.Arg<std::vector<bool>>(3);
				if (labels.size() != texts.size() || texts.size() != enabled.size()) {
					ApiLog("[BatchSetupWheelEntries] ERROR: all arrays passed to BatchSetupWheelEntries must be same length!", false);
				} else if (labels.size() > 8) {
					ApiLog("[BatchSetupWheelEntries] ERROR: all arrays passed to BatchSetupWheelEntries must be length 8 or shorter!", false);
				} else if (menu) {
					for (std::size_t i = 0; i < labels.size(); ++i) {
						WheelSet(menu, static_cast<int>(i), labels[i], texts[i], enabled[i]);
					}
				}
				c.Return(menu);
			});
			P("SetDOMMood", [A](C& c) {  // API 726
				auto*      actor = A(c, 0);
				const auto mood = c.Arg<std::string>(1);
				if (Mind::MoodFromName(mood) == Mind::Mood::unknown) {
					ApiLog(std::format("[SetDOMMood] ERROR: Failed to set mood on {}! You must pass in a valid mood value!", Name(actor)), false);
					return;
				}
				if (auto* mind = Mind::Find(actor)) {
					mind->set_mood(std::string_view(mood));
				} else {
					ApiLog(std::format("[SetDOMMood] ERROR: Failed to set mood on {} because they are not a slave or slaver!", Name(actor)), false);
				}
			});
			P("GetDOMMood", [A](C& c) {  // API 746
				auto* actor = A(c, 0);
				if (!Mind::Has(actor)) {
					ApiLog(std::format("[GetDOMMood] ERROR: Failed to get mood on {} because they are not a slave or slaver!", Name(actor)), false);
				}
				c.Return(Mind::MoodName(actor));
			});
			P("SendNotification", [](C& c) {  // API 757; the section and start_at_end belong to DoM's message widget, not ported
				Notification(c.Arg<std::string>(0), c.Arg<std::int32_t>(2));
			});
			// TrainX(DOM_Actor, amount) (API 773-848): the mind's own training
			struct Train
			{
				const char* fn;
				void (Mind::Mind::*train)(float);
			};
			static constexpr Train train[] = { { "TrainSubmission", &Mind::Mind::TrainSubmission }, { "TrainFear", &Mind::Mind::TrainFear },
				{ "TrainHumiliation", &Mind::Mind::TrainHumiliation }, { "TrainAnger", &Mind::Mind::TrainAnger }, { "TrainResignation", &Mind::Mind::TrainResignation },
				{ "TrainRespect", &Mind::Mind::TrainRespect }, { "TrainPose", &Mind::Mind::TrainPose }, { "TrainHouse", &Mind::Mind::TrainHouse },
				{ "TrainCombat", &Mind::Mind::TrainCombat }, { "TrainVaginal", &Mind::Mind::TrainVaginal }, { "TrainOral", &Mind::Mind::TrainOral },
				{ "TrainAnal", &Mind::Mind::TrainAnal }, { "TrainMasterTraining", &Mind::Mind::TrainSkillEnforcer } };
			for (const auto& t : train) {
				Shim::On("DOM_API", t.fn, [t](C& c) {
					if (auto* m = Mind::Find(AliasActor(c, 0))) {
						(m->*(t.train))(c.Arg<float>(1));
					}
				});
			}
			// API 828-848: as DoM - TrainCrime and TrainHouseMistress both train the house mistress, TrainSlaveTrainer the trainer
			struct Train0
			{
				const char* fn;
				void (Mind::Mind::*train)();
			};
			static constexpr Train0 train0[] = { { "TrainTrainer", &Mind::Mind::TrainTrainer }, { "TrainCrime", &Mind::Mind::TrainHouseMistress },
				{ "TrainSlaveTrainer", &Mind::Mind::TrainTrainer }, { "TrainSexTrainer", &Mind::Mind::TrainSexTrainer },
				{ "TrainHouseMistress", &Mind::Mind::TrainHouseMistress } };
			for (const auto& t : train0) {
				Shim::On("DOM_API", t.fn, [t](C& c) {
					if (auto* m = Mind::Find(AliasActor(c, 0))) {
						(m->*(t.train))();
					}
				});
			}
			// Force<X>Value(DOM_Actor, value) (API 850-912): the mind's value set directly
			struct Force
			{
				const char* fn;
				void (Mind::Mind::*set)(float);
				const char* what;
			};
			static constexpr Force force[] = { { "ForceSubmissionValue", &Mind::Mind::set_submission, "submission" },
				{ "ForceFearValue", &Mind::Mind::set_fear_training, "fear training" }, { "ForceHumiliationValue", &Mind::Mind::set_humiliation, "humiliation" },
				{ "ForceAngerValue", &Mind::Mind::set_anger_training, "anger training" }, { "ForceResignationValue", &Mind::Mind::set_resignation, "resignation" },
				{ "ForceRespectValue", &Mind::Mind::set_respect_training, "respect training" },
				{ "ForcePoseTrainingValue", &Mind::Mind::set_pose_training, "pose training" },
				{ "ForceHouseTrainingValue", &Mind::Mind::set_house_training, "house training" },
				{ "ForceCombatTrainingValue", &Mind::Mind::set_combat_training, "combat training" },
				{ "ForceVaginalTrainingValue", &Mind::Mind::set_vaginal_training, "vaginal training" },
				{ "ForceOraltrainingValue", &Mind::Mind::set_oral_training, "oral training" },
				{ "ForceAnalTrainingValue", &Mind::Mind::set_anal_training, "anal training" },
				{ "ForceMasterTrainingValue", &Mind::Mind::set_skill_enforcer, "master training (enforcer skill)" },
				{ "ForceCrimeTrainingValue", &Mind::Mind::set_skill_deceiver, "crime training (deceiver skill)" },
				{ "ForceEnforcerSkillValue", &Mind::Mind::set_skill_enforcer, "enforcer skill" },
				{ "ForcePredatorSkillValue", &Mind::Mind::set_skill_predator, "predator skill" },
				{ "ForceDepraverSkillValue", &Mind::Mind::set_skill_depraver, "depraver skill" },
				{ "ForcePersuaderSkillValue", &Mind::Mind::set_skill_persuader, "persuader skill" },
				{ "ForceSlaverSkillValue", &Mind::Mind::set_skill_slaver, "slaver skill" },
				{ "ForceDeceiverSkillValue", &Mind::Mind::set_skill_deceiver, "deceiver skill" } };
			for (const auto& f : force) {
				Shim::On("DOM_API", f.fn, [f](C& c) {
					auto* actor = AliasActor(c, 0);
					if (auto* m = Mind::Find(actor)) {
						(m->*(f.set))(c.Arg<float>(1));
						ApiLog(std::format("[{}] Set {}'s {} to {}", f.fn, Name(actor), f.what, c.Arg<float>(1)), true);
					}
				});
			}
			P("SetSendExternalEvents", [](C& c) { SetGlobal(0, c.Arg<bool>(0)); });
			P("SetSendExternalEventsExt", [](C& c) { SetGlobal(1, c.Arg<bool>(0)); });
			P("SetSendExternalEventsExt2", [](C& c) { SetGlobal(2, c.Arg<bool>(0)); });
			P("SetSendExternalEventsExt3", [](C& c) { SetGlobal(3, c.Arg<bool>(0)); });
		}
	}

	void SendModEvent(std::string a_name, std::vector<Arg> a_args)
	{
		auto name = std::make_shared<const std::string>(std::move(a_name));
		auto args = std::make_shared<const std::vector<Arg>>(std::move(a_args));
		if (Verbose()) {
			logger::info("api: mod event {} ({} argument(s))", *name, args->size());
		}
		const bool ok = Vm::CallStatic("ModEvent", "Create", Vm::OnResult([name, args](RE::BSScript::Variable a_handle) {
			const std::int32_t handle = a_handle.IsInt() ? a_handle.GetSInt() : 0;
			if (!handle) {
				logger::warn("api: ModEvent.Create({}) failed", *name);  // EV LogTrace "Create event FAILED"
				return;
			}
			PushFrom(handle, args, 0, name);
		}),
			RE::BSFixedString(*name));
		if (!ok) {
			logger::warn("api: ModEvent.Create({}) could not be called", *name);
		}
	}

	void ActorEvent(RE::Actor* a_actor, std::string_view a_sig, std::string_view a_event, std::vector<Arg> a_args)
	{
		if (!a_actor) {
			return;
		}
		const int level = LevelOf(a_sig);
		Global(a_sig, a_actor, a_event, a_args);
		auto* own = ActorSwitch(a_actor, kActor[level]);
		if (!own || !own->GetBool()) {
			return;
		}
		// DoM bug, fixed: the actor's own SASB event was sent as SSB (A 2141), without the other actor, so it never matched
		// the listener signature DOM_API documents (sender, abuser, type, flag); here the other actor is pushed
		PerActor(a_actor, a_event, std::move(a_args));
	}

	void OnCaptured(RE::Actor* a_actor)  // A 1502
	{
		auto* mind = Mind::Find(a_actor);
		ActorEvent(a_actor, "SSB", "Captured", { Arg::Of(Mind::MoodName(a_actor)), Arg::Of(mind ? mind->is_player_slave() : true) });
	}

	void OnReleased(RE::Actor* a_actor)  // A 1310-1336: obedient when devoted, broken to obey or fine with the player
	{
		auto* mind = Mind::Find(a_actor);
		const bool obedient = mind && (mind->IsDevoted() || mind->IsBrokenToObey() || mind->IsOkayWithPlayer());
		ActorEvent(a_actor, "SSB", "Released", { Arg::Of(Mind::MoodName(a_actor)), Arg::Of(obedient) });
	}

	void OnBehaviourChange(RE::Actor* a_actor)  // A 18223: not for running away
	{
		const auto behaviour = BehaviourName(a_actor);
		if (behaviour != "running_away") {
			ActorEvent(a_actor, "SS", "BehaviourChange", { Arg::Of(behaviour) });
		}
	}

	void Define()
	{
		DefineSendEvt();
		DefineActorEvents();
		DefineApi();
	}
}
