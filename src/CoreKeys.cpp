#include "CoreKeys.h"

#include "ActorAlias.h"
#include "Animations.h"
#include "Animator.h"
#include "Captivity.h"
#include "Clothes.h"
#include "CoreLib.h"
#include "Devices.h"
#include "Diary.h"
#include "Forms.h"
#include "Input.h"
#include "Interactions.h"
#include "MindState.h"
#include "Pah.h"
#include "Personality.h"
#include "Registry.h"
#include "Rest.h"
#include "Settings.h"
#include "Sex.h"
#include "Shim.h"
#include "Util.h"
#include "Vm.h"
#include "legacy/Prey.h"
#include "legacy/Pump.h"

#include <nlohmann/json.hpp>

// Diary of Mine 8.5.6f DOM_Keys.psc (K <line>): the hot keys (OnKeyDown 465), the menus (DOMDo*Menu / Show*Menu) and
// the orders the menus end in, for every DOM_Keys function no other module owns. Rules of the port:
//  * A menu is DoM's own: the UIExtensions wheel ("WheelIsDefaultMenu" / "WheelIsDefaultCall" and UIExtensions.esp
//    loaded) with DoM's option texts, or DoM's Message form of the same menu (a DOM_Keys property). DoM blocked in
//    Show() until a choice was made; here the choice arrives in a callback and continues on the main thread.
//  * An order DoM sent to another script (DOM_Actor of the slot, DOM_Interactor, DOM_PAH, DOM_Core, DOM_BurlapSack,
//    DOM_Keys functions owned by other modules) is a queued Papyrus call of that script's native: whichever module
//    handles it answers. Fire and forget, as DoM's calls whose result it did not read.
//  * The Show*Menu natives have no caller outside DOM_Keys (all of DOM_Keys is native): each one opens its menu and
//    runs the choice exactly as the DOMDo*Menu that called it in DoM did, and answers -1 to a Papyrus caller.
//  * DoM's own bugs are fixed and marked "DoM bug, fixed".
namespace CoD::CoreKeys
{
	namespace
	{
		using C = Shim::Call;
		using Var = RE::BSScript::Variable;
		using Vars = std::vector<Var>;
		using namespace std::chrono_literals;

		// ------------------------------------------------------------------------------------------------ basics
		RE::Actor* Player() { return RE::PlayerCharacter::GetSingleton(); }
		bool       Toggle(std::string_view a_key) { return Settings::Bool(a_key); }
		bool       DebugKeys() { return Toggle("DebugKeyMode"); }
		bool       Verbose() { return Toggle("VerboseMode"); }

		std::string Name(RE::TESObjectREFR* a_ref)
		{
			const char* n = a_ref ? a_ref->GetDisplayFullName() : nullptr;
			return n ? n : "";
		}

		void Hud(const std::string& a_msg)  // K 11358 HudNotification
		{
			Notify(a_msg);
			if (Verbose()) {
				logger::info("DOM_Keys: {}", a_msg);
			}
		}

		void DebugHud(const std::string& a_msg)  // the "if debugKeyMode HudNotification(...)" lines of DoM
		{
			if (DebugKeys()) {
				Hud(a_msg);
			}
		}

		RE::Actor* ActorById(RE::FormID a_id) { return a_id ? RE::TESForm::LookupByID<RE::Actor>(a_id) : nullptr; }
		RE::FormID IdOf(const RE::TESForm* a_form) { return a_form ? a_form->GetFormID() : 0; }

		bool In(RE::Actor* a, std::string_view f) { return a && Registry::In(a, f); }
		int  Rank(RE::Actor* a, std::string_view f) { return a ? Registry::Rank(a, f) : Registry::kNotMember; }

		bool IsSex(RE::Actor* a_actor, int a_sex)  // GetLeveledActorBase().GetSex() == a_sex
		{
			auto* base = a_actor ? a_actor->GetActorBase() : nullptr;
			return base && static_cast<int>(base->GetSex()) == a_sex;
		}
		int Sex(RE::Actor* a_actor) { return IsSex(a_actor, 0) ? 0 : 1; }

		// the DOM_Core predicates DOM_Keys asks (C 3553-3690), from the sheet
		bool Fleeing(RE::Actor* a) { return a && (In(a, "DOMActionFleeing") || In(a, "DOMMoodJustCaptured")); }  // C 3582 isFleeing
		bool IsDOMSlave(RE::Actor* a) { return In(a, "DOMPlayerSlaveFaction"); }                                  // K 764
		bool IsDOMSlaver(RE::Actor* a) { return In(a, "DOMPlayerSlaverFaction"); }
		bool IsDOMTrainer(RE::Actor* a) { return IsDOMSlaver(a) || Rank(a, "DOMPlayerSlaveFaction") == 2; }     // K 771
		bool IsDOMActor(RE::Actor* a) { return IsDOMSlave(a) || IsDOMSlaver(a); }                                // K 781
		bool IsPahSlave(RE::Actor* a) { return a && Pah::IsPlayerSlave(a); }
		// C 3664 isASlaver without the PAH / ZaZ slaver factions (their mods' factions are read by DOM_PAH / DOM_ZAZ only)
		bool IsASlaverNotPlayer(RE::Actor* a) { return a && !a->IsPlayerRef() && (IsDOMSlaver(a) || In(a, "DOMNotPlayerSlaverFaction")); }
		bool IsASlave(RE::Actor* a) { return a && (IsDOMSlave(a) || In(a, "DOMNotPlayerSlaveFaction") || IsPahSlave(a)); }
		bool HasFramework() { return Sex::HasSexLab() || Sex::HasOStim(); }  // DOM_HasSexlab == 1 || DOM_HasOstim == 1

		int RelationshipToPlayer(RE::Actor* a_actor)  // Actor.GetRelationshipRank(PlayerRef)
		{
			auto* npc = a_actor ? a_actor->GetActorBase() : nullptr;
			auto* player = Player();
			auto* pnpc = player ? player->GetActorBase() : nullptr;
			if (!npc || !pnpc) {
				return 0;
			}
			auto* rel = RE::BGSRelationship::GetRelationship(npc, pnpc);
			if (!rel) {
				rel = RE::BGSRelationship::GetRelationship(pnpc, npc);
			}
			return rel ? 4 - static_cast<int>(rel->level.get()) : 0;
		}

		bool IsInterior(RE::TESObjectREFR* a_ref)
		{
			auto* cell = a_ref ? a_ref->GetParentCell() : nullptr;
			return cell && cell->IsInteriorCell();
		}

		bool Together(RE::TESObjectREFR* a, RE::TESObjectREFR* b, float a_distance)  // DOM_Util.IsTogetherWithFast (U 11)
		{
			if (!a || !b) {
				return false;
			}
			if (IsInterior(b)) {
				return IsInterior(a) && a->GetParentCell() == b->GetParentCell() && a->GetPosition().GetDistance(b->GetPosition()) < a_distance;
			}
			if (IsInterior(a) || a->GetWorldspace() != b->GetWorldspace()) {
				return false;
			}
			return a->GetPosition().GetDistance(b->GetPosition()) < a_distance;
		}

		// a delayed main-thread step: the shared one (legacy\Pump.h), which drops it after a load (R8)
		void After(std::chrono::milliseconds a_delay, std::function<void()> a_fn) { DOMFW::After(a_delay, std::move(a_fn)); }

		// ---------------------------------------------------------------------------------- queued Papyrus calls
		class Args final : public RE::BSScript::IFunctionArguments
		{
		public:
			explicit Args(Vars a_args) : _args(std::move(a_args)) {}
			bool operator()(RE::BSScrapArray<Var>& a_dst) const override
			{
				a_dst.resize(static_cast<std::uint32_t>(_args.size()));
				for (std::size_t i = 0; i < _args.size(); ++i) {
					a_dst[static_cast<std::uint32_t>(i)] = _args[i];
				}
				return true;
			}

		private:
			Vars _args;
		};

		template <class T>
		Var V(T* a_form)
		{
			Var v;
			if (a_form) {
				v.Pack(a_form);
			} else {
				v.SetNone();
			}
			return v;
		}
		Var VS(std::string_view a_text)
		{
			Var v;
			v.SetString(a_text);
			return v;
		}
		Var VI(std::int32_t a_value)
		{
			Var v;
			v.SetSInt(a_value);
			return v;
		}
		Var VB(bool a_value)
		{
			Var v;
			v.SetBool(a_value);
			return v;
		}
		Var VF(float a_value)
		{
			Var v;
			v.SetFloat(a_value);
			return v;
		}
		Var VO(const RE::BSTSmartPointer<RE::BSScript::Object>& a_object)
		{
			Var v;
			if (a_object) {
				v.SetObject(a_object);
			} else {
				v.SetNone();
			}
			return v;
		}
		Var VNone()
		{
			Var v;
			v.SetNone();
			return v;
		}

		RE::BSTSmartPointer<RE::BSScript::Object> BoundObject(RE::VMHandle a_handle, const char* a_class)
		{
			RE::BSTSmartPointer<RE::BSScript::Object> object;
			if (auto* vm = Vm::Get(); vm && a_handle) {
				vm->FindBoundObject(a_handle, a_class, object);
			}
			return object;
		}

		// a function of a quest script (DOM_Keys, DOM_Core, DOM_Interactor, DOM_PAH ...) on its home quest
		bool Script(const char* a_script, const char* a_fn, Vars a_args, Vm::Callback a_then = {})
		{
			auto* vm = Vm::Get();
			auto* quest = Forms::Home(a_script);
			if (!vm || !quest) {
				logger::warn("keys: {}.{} - the script's quest is not loaded", a_script, a_fn);
				return false;
			}
			auto* args = new Args(std::move(a_args));
			return vm->DispatchMethodCall(Vm::HandleOf(quest), a_script, a_fn, args, a_then);
		}
		bool Keys(const char* a_fn, Vars a_args) { return Script("DOM_Keys", a_fn, std::move(a_args)); }
		bool Core(const char* a_fn, Vars a_args) { return Script("DOM_Core", a_fn, std::move(a_args)); }
		bool Interact(const char* a_fn, Vars a_args) { return Script("DOM_Interactor", a_fn, std::move(a_args)); }
		bool PahCall(const char* a_fn, Vars a_args) { return Script("DOM_PAH", a_fn, std::move(a_args)); }

		void Notification(RE::Actor* a_actor, const std::string& a_msg)  // DOMCore.SendNotification(name, msg)
		{
			Core("SendNotification", { VS(Name(a_actor)), VS(a_msg), VB(false), VB(false) });  // C 7174: all 4 (no defaults from native)
		}

		// --- the DOM_Actor alias of a captive (DOM02 slot) or of a slaver (DOM01 slot): DOMCore.GetActor -------------
		RE::BGSRefAlias* AliasById(RE::TESQuest* a_quest, std::int32_t a_id)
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

		RE::BGSRefAlias* AliasOf(RE::Actor* a_actor)
		{
			if (!a_actor) {
				return nullptr;
			}
			if (auto* p = Registry::Find(a_actor); p && p->Is(Registry::kCaptive) && p->aliasID >= 0) {
				if (auto* alias = AliasById(RE::TESForm::LookupByID<RE::TESQuest>(p->aliasQuest), p->aliasID); alias && alias->GetActorReference() == a_actor) {
					return alias;
				}
			}
			for (const auto& slots : Forms::AliasSlots("DOM_Actor")) {
				for (const auto id : slots.aliases) {
					auto* alias = AliasById(slots.quest, static_cast<std::int32_t>(id));
					if (alias && alias->GetActorReference() == a_actor) {
						return alias;
					}
				}
			}
			return nullptr;
		}

		RE::VMHandle AliasHandle(RE::BGSRefAlias* a_alias)
		{
			auto* vm = Vm::Get();
			auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
			return policy && a_alias ? policy->GetHandleForObject(RE::BGSRefAlias::VMTYPEID, a_alias) : RE::VMHandle{};
		}

		RE::BSTSmartPointer<RE::BSScript::Object> ActorScript(RE::Actor* a_actor, const char* a_class = "DOM_Actor")
		{
			auto* alias = AliasOf(a_actor);
			return alias ? BoundObject(AliasHandle(alias), a_class) : nullptr;
		}

		bool HasAlias(RE::Actor* a_actor) { return AliasOf(a_actor) != nullptr; }  // DOMCore.GetActor(akTarget) != None

		bool IsFamilyTmp(RE::Actor* a_actor)  // DOM02.family_tmp.GetRef() == akTarget: the family member of a slave in dialogue
		{
			auto* quest = Forms::Home("DOM_SlaveManager");
			for (const auto id : Forms::PropAliasIDs("DOM_SlaveManager", "family_tmp")) {
				if (auto* alias = AliasById(quest, id); a_actor && alias && alias->GetActorReference() == a_actor) {
					return true;
				}
			}
			return false;
		}

		// sl_alias.<fn>(args): a function of the DOM_Actor (or DOM_Mind) script of the actor's slot
		bool ActorCall(RE::Actor* a_actor, const char* a_fn, Vars a_args, const char* a_class = "DOM_Actor")
		{
			auto object = ActorScript(a_actor, a_class);
			auto* vm = Vm::Get();
			if (!object || !vm) {
				return false;
			}
			auto*        args = new Args(std::move(a_args));  // freed by the VM, as RE::MakeFunctionArguments
			Vm::Callback none;
			return vm->DispatchMethodCall(object, a_fn, args, none);
		}

		Mind::Mind* MindOf(RE::Actor* a_actor) { return a_actor && Registry::IsCaptive(a_actor) ? Mind::Find(a_actor) : nullptr; }

		// a DOM_Actor / DOM_BurlapSack argument: the actor of that alias, or the reference the script sits on
		RE::TESObjectREFR* ScriptRef(C& a_call, std::size_t a_index)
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
			const auto handle = object->GetHandle();
			if (auto* alias = static_cast<RE::BGSRefAlias*>(policy->GetObjectForHandle(RE::BGSRefAlias::VMTYPEID, handle))) {
				return alias->GetActorReference();
			}
			return static_cast<RE::TESObjectREFR*>(policy->GetObjectForHandle(static_cast<RE::VMTypeID>(RE::FormType::Reference), handle));
		}
		RE::Actor* ScriptActor(C& a_call, std::size_t a_index)
		{
			auto* ref = ScriptRef(a_call, a_index);
			return ref ? ref->As<RE::Actor>() : nullptr;
		}

		// the actors of the slaver slots (DOM01 = DOM_SlaverManager's quest)
		std::vector<RE::Actor*> Slavers()
		{
			std::vector<RE::Actor*> out;
			auto* home = Forms::Home("DOM_SlaverManager");
			for (const auto& slots : Forms::AliasSlots("DOM_Actor")) {
				if (!home || slots.quest != home) {
					continue;
				}
				for (const auto id : slots.aliases) {
					if (auto* alias = AliasById(slots.quest, static_cast<std::int32_t>(id))) {
						if (auto* a = alias->GetActorReference()) {
							out.push_back(a);
						}
					}
				}
			}
			return out;
		}

		std::vector<RE::Actor*> Captives()  // DOM02's actorArray
		{
			std::vector<RE::Actor*> out;
			for (const auto id : Registry::Captives()) {
				if (auto* a = ActorById(id); a && !Forms::IsDeadState(a)) {
					out.push_back(a);
				}
			}
			return out;
		}

		// ----------------------------------------------------------------------------------------- the menus
		struct Opt
		{
			std::string text;
			bool        on{ false };
		};
		using Wheel = std::array<Opt, 8>;
		using Pick = std::function<void(int)>;

		void Set(Wheel& w, int i, std::string_view a_text, bool a_on = true)
		{
			if (i >= 0 && i < 8) {
				w[static_cast<std::size_t>(i)] = { std::string(a_text), a_on };
			}
		}
		void Off(Wheel& w, int i)
		{
			if (i >= 0 && i < 8) {
				w[static_cast<std::size_t>(i)].on = false;
			}
		}

		struct MenuState
		{
			bool                                  open{ false };
			std::chrono::steady_clock::time_point since;
			std::uint64_t                         generation{ 0 };
		} g_menu;

		bool HasWheel()
		{
			auto* data = RE::TESDataHandler::GetSingleton();
			return data && data->LookupModByName("UIExtensions.esp") != nullptr;
		}

		void Finish(std::uint64_t a_generation, Pick a_then, int a_choice)
		{
			SKSE::GetTaskInterface()->AddTask([a_generation, then = std::move(a_then), a_choice] {
				if (a_generation != g_menu.generation) {
					return;  // a load happened while the menu was open
				}
				g_menu.open = false;
				if (DebugKeys()) {
					logger::info("keys: menu choice {}", a_choice);
				}
				then(a_choice);
			});
		}

		enum class Mode
		{
			Menu,       // wheelIsDefaultMenu: the wheel, else the message
			Call,       // wheelIsDefaultCall (the four call menus)
			WheelOnly   // DoM answered -1 without the wheel (punishment / praise reason menus)
		};

		// DoM's Show*Menu: the wheel with these options, or the Message form named by a DOM_Keys property. a_offset is
		// what DoM added to the message's answer (ShowDOMInsultMenu +1, ShowDOMDrinkMenu +3 ...); a_arg the message's
		// first number (DOMNPCRecruitMessage shows the fee).
		void Show(const char* a_message, const Wheel& a_wheel, Pick a_then, Mode a_mode = Mode::Menu, int a_offset = 0, float a_arg = 0.0f)
		{
			if (g_menu.open && std::chrono::steady_clock::now() - g_menu.since < 60s) {
				logger::info("keys: a menu is already open - {} not shown", a_message ? a_message : "wheel");
				return;
			}
			const bool wheelSetting = a_mode == Mode::Call ? Toggle("WheelIsDefaultCall") : a_mode == Mode::WheelOnly ? true : Toggle("WheelIsDefaultMenu");
			const bool wheel = wheelSetting && HasWheel();
			if (!wheel && a_mode == Mode::WheelOnly) {
				a_then(-1);
				return;
			}
			g_menu.open = true;
			g_menu.since = std::chrono::steady_clock::now();
			const auto gen = g_menu.generation;
			if (!wheel) {
				auto* message = a_message ? Forms::PropAs<RE::BGSMessage>("DOM_Keys", a_message) : nullptr;
				if (!message) {
					logger::warn("keys: message {} not found - menu skipped", a_message ? a_message : "?");
					g_menu.open = false;
					return;
				}
				Vm::CallNative(message, "Show", Vm::OnResult([gen, a_then, a_offset](Var a_result) {
					const int idx = a_result.IsInt() ? a_result.GetSInt() : -1;
					Finish(gen, a_then, idx >= 0 ? idx + a_offset : -1);
				}),
					a_arg, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
				return;
			}
			// UIExtensions.GetMenu("UIWheelMenu", reset = true), then one SetPropertyIndex* per option, then OpenMenu.
			// The calls are queued in this order on the menu object and run in it.
			const Wheel options = a_wheel;
			const bool  queued = Vm::CallStatic("UIExtensions", "GetMenu", Vm::OnResult([gen, a_then, options](Var a_menu) {
				auto* vm = Vm::Get();
				auto  object = a_menu.IsObject() ? a_menu.GetObject() : nullptr;
				if (!vm || !object) {
					logger::warn("keys: UIExtensions' wheel menu was not found");
					Finish(gen, a_then, -1);
					return;
				}
				Vm::Callback none;
				for (int i = 0; i < 8; ++i) {
					const auto& o = options[static_cast<std::size_t>(i)];
					for (const char* prop : { "optionText", "optionLabelText" }) {
						auto* a = new Args({ VS(prop), VI(i), VS(o.text) });
						vm->DispatchMethodCall(object, "SetPropertyIndexString", a, none);
					}
					auto* b = new Args({ VS("optionEnabled"), VI(i), VB(o.on && !o.text.empty()) });
					vm->DispatchMethodCall(object, "SetPropertyIndexBool", b, none);
				}
				auto*        open = new Args({ VNone(), VNone() });
				Vm::Callback chosen = Vm::OnResult([gen, a_then](Var a_result) { Finish(gen, a_then, a_result.IsInt() ? a_result.GetSInt() : -1); });
				vm->DispatchMethodCall(object, "OpenMenu", open, chosen);
			}),
				RE::BSFixedString("UIWheelMenu"), true);
			if (!queued) {
				g_menu.open = false;
			}
		}

		// a continuation that finds the actor again (it may have been unloaded while the menu was open)
		Pick For(RE::Actor* a_actor, std::function<void(RE::Actor*, int)> a_fn)
		{
			const auto id = IdOf(a_actor);
			return [id, fn = std::move(a_fn)](int a_choice) {
				if (auto* a = ActorById(id)) {
					fn(a, a_choice);
				}
			};
		}

		// --------------------------------------------------------------------------- selections (K 9152-10010)
		std::array<RE::FormID, 8>  g_select{};         // selectArray (the DOM_Actor of each wheel option, as the actor)
		std::array<std::string, 8> g_selectPunish{};  // selectPunishmentReason
		std::array<std::string, 8> g_selectPraise{};  // selectPraiseReason
		std::string                g_extraTags;       // DOMSexlab.DefaultSexlabExtraTags, as the kinky menus build it
		RE::FormID                 g_previousTarget{ 0 };  // K 6569 previous_target
		int                        g_currentKey{ -1 };     // K 465 current_keypressed

		bool Selected(RE::Actor* a)  // K 9162 IsAlreadySelected
		{
			const auto id = IdOf(a);
			return id && std::ranges::find(g_select, id) != g_select.end();
		}

		RE::Actor* SelectedAt(int a_index)
		{
			return a_index >= 0 && a_index < 8 ? ActorById(g_select[static_cast<std::size_t>(a_index)]) : nullptr;
		}

		// the SlaveSelectTarget aliases the message version of a select menu names (K 9123)
		void FillSelectAliases()
		{
			auto*      quest = Forms::Home("DOM_Keys");
			const auto ids = Forms::PropAliasIDs("DOM_Keys", "SlaveSelectTarget");
			for (std::size_t i = 0; i < ids.size() && i < 8; ++i) {
				auto* alias = AliasById(quest, ids[i]);
				if (!alias) {
					continue;
				}
				if (auto* a = ActorById(g_select[i])) {
					alias->ForceRefTo(a);
				} else {
					Vm::CallNative(alias, "Clear", Vm::Callback{});
				}
			}
		}

		// K 9174 ShowDOMSlaveSelectMenu and its variants: the captives near a_near (10 m first, then 28 m), without the
		// excluded ones; a_slavers adds the slavers (ShowDOMActorSelectMenu, 4 of each within 10 m first)
		void SelectMenu(RE::Actor* a_near, std::vector<RE::Actor*> a_exclude, bool a_slavers, std::function<bool(RE::Actor*)> a_filter, Pick a_then)
		{
			g_select.fill(0);
			if (!a_near) {
				a_then(-1);
				return;
			}
			const auto excluded = [&](RE::Actor* a) { return !a || std::ranges::find(a_exclude, a) != a_exclude.end() || (a_filter && !a_filter(a)); };
			std::size_t k = 0;
			const auto  add = [&](const std::vector<RE::Actor*>& a_list, float a_distance, std::size_t a_max) {
				for (auto* a : a_list) {
					if (k >= a_max || k >= 8) {
						return;
					}
					if (!excluded(a) && !Selected(a) && Together(a, a_near, a_distance)) {
						g_select[k++] = a->GetFormID();
					}
				}
			};
			const auto slaves = Captives();
			if (a_slavers) {
				const auto slavers = Slavers();
				add(slaves, 750.0f, 4);
				add(slavers, 750.0f, 8);
				add(slaves, 1000.0f, 8);
				add(slavers, 1000.0f, 8);
				add(slaves, 2000.0f, 8);
				add(slavers, 2000.0f, 8);
			} else {
				add(slaves, 750.0f, 8);
				add(slaves, 2000.0f, 8);
			}
			if (k < 1) {
				a_then(-1);
				return;
			}
			Wheel w;
			for (std::size_t i = 0; i < k; ++i) {
				Set(w, static_cast<int>(i), Name(ActorById(g_select[i])) + " ");
			}
			FillSelectAliases();
			Show("DOMSlaveSelectMessage", w, std::move(a_then));
		}

		void SlaveSelect(RE::Actor* a_target, RE::Actor* a_self, Pick a_then, std::vector<RE::Actor*> a_more = {})  // K 9174 / 9420 / 9518
		{
			a_more.push_back(a_self);
			SelectMenu(a_target, std::move(a_more), false, nullptr, std::move(a_then));
		}

		void NPCSlaveSelect(RE::Actor* a_npc, Pick a_then, std::vector<RE::Actor*> a_more = {})  // K 9616 / 9717 / 9815
		{
			a_more.push_back(a_npc);
			SelectMenu(a_npc, std::move(a_more), false, nullptr, std::move(a_then));
		}

		// ======================================================================================== orders (K)
		void TieUpChoice(RE::Actor* a, bool a_gag, bool a_blind);
		void ChainsChoice(RE::Actor* a, bool a_gag, bool a_blind);
		void PostChoice(RE::Actor* a, bool a_gag, bool a_blind);
		void CageChoice(RE::Actor* a, bool a_gag, bool a_blind);
		void CrossChoice(RE::Actor* a, bool a_gag, bool a_blind);
		void PilloryChoice(RE::Actor* a, bool a_gag, bool a_blind);
		void WheelChoice(RE::Actor* a, bool a_gag, bool a_blind);
		void TieUpMenu(RE::Actor* a);
		void RestrainMenu(RE::Actor* a);
		void PlugsMenu(RE::Actor* a);
		void BlindfoldMenu(RE::Actor* a);
		void CuffsMenu(RE::Actor* a);
		void StatusMenu(RE::Actor* a);
		void OrderMenu(RE::Actor* a);
		void AbuseMenu(RE::Actor* a);
		void TrainingMenu(RE::Actor* a);
		void NPCMenu(RE::Actor* a);
		void NPCSlaveMenu(RE::Actor* a);
		void NPCAbuseMenu(RE::Actor* a);
		void NPCTrainingMenu(RE::Actor* a);
		void ClothesMenu(RE::Actor* a);
		void FollowMenu(RE::Actor* a);
		void FollowMenu2(RE::Actor* a);
		void WaitMenu(RE::Actor* a);
		void WaitMenu2(RE::Actor* a);
		void StandMenu(RE::Actor* a);
		void LeashMenu(RE::Actor* a);
		void UpkeepingMenu(RE::Actor* a);
		void TrainerManagementMenu(RE::Actor* a);
		void TrainerAbuseMenu(RE::Actor* a);
		void SackMenu(RE::TESObjectREFR* a_sack);
		void AllOrderMenu();
		void AllStatusMenu();
		void AllAbuseMenu();
		void AllTrainingMenu();
		void AllClothesMenu();
		void AllUpkeepingMenu();
		void AllAttentionMenu();
		void AllPoseMenu();
		void AllSexyPoseMenu();
		void AllTieUpMenu(bool a_gag, bool a_blind);
		void AllRestrainMenu(bool a_gag, bool a_blind);
		void CallGroupMenu();
		void TakeOutOfBag(RE::Actor* a_abuser, RE::TESObjectREFR* a_sack, bool a_tieup, bool a_animAbuser);
		void PutInBagActor(RE::Actor* a_target, RE::Actor* a_other, bool a_alert, bool a_inPlace);
		void DoLeash(RE::Actor* a_target, int a_type, RE::Actor* a_holder);
		void Unleash(RE::Actor* a_target);
		void BagOrder(RE::Actor* a);
		bool HasLeash();

		// --- the crosshair (K 426 / 453) -------------------------------------------------------------------------
		RE::TESObjectREFR* CrosshairRef()
		{
			auto* pick = RE::CrosshairPickData::GetSingleton();
			auto  ref = pick ? pick->GetActiveTarget().get() : nullptr;
			return ref.get();
		}

		RE::Actor* CrosshairActor()  // K 426 GetCurrentCrosshairActor
		{
			auto*      ref = CrosshairRef();
			auto*      target = ref ? ref->As<RE::Actor>() : nullptr;
			const int  actionKey = Settings::Int("actionkey");
			const bool action = actionKey > 0 && g_currentKey == actionKey;
			if (target) {
				if (action) {
					Hud(Toggle("ActionGroup") ? "Action key target: Group" : "Action key target: " + Name(target));
				} else {
					Hud("Menu target: " + Name(target));
				}
			} else if (action) {
				target = ActorById(g_previousTarget);
				if (Toggle("ActionGroup")) {
					Hud("Action key target: Group");
				} else if (target) {
					Hud("Action key target: " + Name(target));
				}
			} else {
				Hud("Menu target: Group");
			}
			return target;
		}

		bool IsSack(RE::TESObjectREFR* a_ref)  // the ref carries DOM_BurlapSack (a placed DOMBurlapSack)
		{
			return a_ref && BoundObject(Vm::HandleOf(a_ref), "DOM_BurlapSack") != nullptr;
		}

		RE::TESObjectREFR* CrosshairSack()  // K 453 GetCurrentCrosshairBurlapSack
		{
			auto* ref = CrosshairRef();
			if (!IsSack(ref)) {
				ref = nullptr;
			}
			Hud(ref ? "Wheel menu target: " + Name(ref) : std::string("Wheel menu target: Group"));
			return ref;
		}

		// the menus' "akTarget == None" branch (K 1307 ...): the sack under the crosshair, else the group menu
		bool NoTarget(RE::Actor* a_target, void (*a_group)())
		{
			if (a_target) {
				return false;
			}
			if (auto* sack = CrosshairSack()) {
				SackMenu(sack);
			} else if (Toggle("GroupIsDefaultMenu") && a_group) {
				a_group();
			}
			return true;
		}

		// --- strangers (K 4434-4524 and the stranger branches): DOM_Interactor / the follower values ----------------
		bool IsFollower(RE::Actor* a)
		{
			auto* pff = RE::TESForm::LookupByEditorID<RE::TESFaction>("PlayerFollowerFaction");
			auto* cff = RE::TESForm::LookupByEditorID<RE::TESFaction>("CurrentFollowerFaction");
			return a && ((pff && Forms::InFaction(a, pff)) || (cff && Forms::FactionRank(a, cff).value_or(-1) >= 0));
		}

		void SetFollowerSandbox(RE::Actor* a_target, bool a_wait)  // K 10925 DOMSetFollowerSandbox
		{
			if (!a_target || !IsFollower(a_target)) {
				return;  // not a follower
			}
			a_target->AsActorValueOwner()->SetActorValue(RE::ActorValue::kWaitingForPlayer, a_wait ? -1.0f : 0.0f);  // -1 = relax
			// Amazing Follower Tweaks (soft, as DoM: Initialize 223)
			auto* data = RE::TESDataHandler::GetSingleton();
			if (!data || !data->LookupModByName("AmazingFollowerTweaks.esp")) {
				return;
			}
			auto* waiting = data->LookupForm<RE::TESFaction>(0x032CCB, "AmazingFollowerTweaks.esp");
			auto* posed = data->LookupForm<RE::TESFaction>(0x02142B, "AmazingFollowerTweaks.esp");
			auto* sandbox = data->LookupForm<RE::TESFaction>(0x03D3F3, "AmazingFollowerTweaks.esp");
			if (!waiting) {
				return;
			}
			if (a_wait) {
				Forms::SetFaction(a_target, waiting, 1);
				if (sandbox) {
					Forms::SetFaction(a_target, sandbox, 1);
				}
			} else {
				Forms::RemoveFaction(a_target, waiting);
				if (sandbox) {
					Forms::RemoveFaction(a_target, sandbox);
				}
				if (posed) {
					Forms::RemoveFaction(a_target, posed);
				}
			}
		}

		// --- small orders ------------------------------------------------------------------------------------------
		void Drink(RE::Actor* a, const std::string& a_type)  // K 4526
		{
			Interact("Interact_Drink", { V(a), VNone(), V(Player()), VNone(), VS(a_type) });
		}

		void Grab(RE::Actor* a, const std::string& a_type)  // K 5099
		{
			Interact("Interact_Grab", { V(a), VNone(), V(Player()), VNone(), VS(a_type) });
		}

		void Kiss(RE::Actor* a, const std::string& a_type) { Keys("DOMDoKiss", { V(a), VS(a_type) }); }  // K 5103 (ActorExtras)

		void VampireKiss(RE::Actor* a) { Interact("Interact_VampireKiss", { V(a), V(Player()) }); }  // K 5107

		void PunishWith(RE::Actor* a, const std::string& a_type)  // K 5091 / 5095: the stranger branch of Interact_Punish
		{
			Interact("Interact_Punish", { V(a), VNone(), V(Player()), VNone(), VS(""), VS(a_type) });
		}

		void Hug(RE::Actor* a)  // K 4327 DOMDoNPCPlayerHug
		{
			if (!a) {
				return;
			}
			const auto name = Name(a);
			Notification(a, name + " gives a hug to player");
			Util::CalmActorFast(a);
			Util::CalmActorFast(Player());
			if (auto* hug = Forms::PropAs<RE::TESIdleForm>("DOM_Core", "pa_HugA"); hug && Animations::Allowed(a, "pa_HugA") && Animations::Allowed(Player(), "pa_HugA")) {
				const auto slave = a->GetHandle();
				Util::AfterSheathe(Player(), "pa_HugA", [slave, hug] {  // the player's weapon away first (18.12)
					if (auto s = slave.get()) {
						RE::Actor* player = Player();
						Vm::CallNative(s.get(), "PlayIdleWithTarget", Vm::Callback{}, hug, static_cast<RE::TESObjectREFR*>(player));
					}
				});
			}
			Interact("TrainNb", { V(a), V(Forms::PropAs<RE::TESFaction>("DOM_Core", "DOMNbComfort")) });
			logger::info("keys: {} {:08X} hugs the player", name, a->GetFormID());
		}

		void FavorOrder(RE::Actor* a)  // K 6547 DOMDoFavor
		{
			if (!a || Fleeing(a) || Sex::IsAnimating(a)) {
				return;
			}
			DebugHud("Order do favor to " + Name(a));
			if (IsDOMActor(a)) {
				ActorCall(a, "DoFavor", { V(Player()) });
			} else if (IsPahSlave(a)) {
				PahCall("DoFavor", { V(a) });
			}
		}

		// K 6666-6750: undress / strip a captive (Clothes), a PAH slave (DOM_PAH), or a stranger
		void RipOff(RE::Actor* a)  // K 6666 DOMDoRipOff
		{
			if (!a) {
				return;
			}
			DebugHud("Ripping-off clothes of " + Name(a));
			if (IsDOMActor(a)) {
				if (Registry::IsCaptive(a)) {
					Clothes::RipOff(a, false);
				} else {
					ActorCall(a, "Interact_Undress", { V(Player()) });
				}
			} else if (IsPahSlave(a)) {
				PahCall("DoStrip", { V(a) });
			} else {
				Keys("DOMDoNPCUnDress", { V(a) });
			}
		}

		void Undress(RE::Actor* a, bool a_all)  // K 6684 / 6703
		{
			if (!a || Fleeing(a)) {
				return;
			}
			DebugHud(std::string(a_all ? "Order undress all to " : "Order undress to ") + Name(a));
			if (Registry::IsCaptive(a)) {
				Clothes::RipOff(a, a_all);
			} else if (HasAlias(a)) {
				ActorCall(a, a_all ? "Interact_UndressAll" : "Interact_Undress", { V(Player()) });
			} else if (!a_all && IsPahSlave(a)) {
				PahCall("DoStrip", { V(a) });
			}
		}

		void Strip(RE::Actor* a, bool a_all)  // K 6718 / 6737
		{
			if (!a || Fleeing(a)) {
				return;
			}
			DebugHud(std::string(a_all ? "Order strip all to " : "Order strip to ") + Name(a));
			if (Registry::IsCaptive(a)) {
				Clothes::OrderStrip(a, a_all);
			} else if (HasAlias(a)) {
				ActorCall(a, a_all ? "Interact_StripAll" : "Interact_Strip", { V(Player()) });
			} else if (!a_all && IsPahSlave(a)) {
				PahCall("DoStrip", { V(a) });
			}
		}

		void BeNaked(RE::Actor* a)  // K 6752 DOMDoBeNaked
		{
			if (!a || Fleeing(a)) {
				return;
			}
			if (auto* m = MindOf(a)) {
				const bool naked = !m->should_be_naked();
				Clothes::SetNaked(a, naked);
				DebugHud(std::string(naked ? "Be naked " : "Don't be naked ") + Name(a));
			} else if (HasAlias(a)) {
				ActorCall(a, In(a, "DOMShouldBeNaked") ? "UnsetShouldBeNaked" : "SetShouldBeNaked", { V(Player()) });
			}
		}

		void WearAll(RE::Actor* a)  // K 6776 DOMDoWearAll
		{
			if (!a || Fleeing(a)) {
				return;
			}
			if (Registry::IsCaptive(a)) {
				Clothes::WearAll(a);
			} else if (HasAlias(a)) {
				ActorCall(a, "SetWearAll", { V(Player()) });
			}
		}

		void HoldWeapons(RE::Actor* a)  // K 6790 DOMDoHoldWeapons
		{
			if (!a || Fleeing(a)) {
				return;
			}
			if (auto* m = MindOf(a)) {
				// the notifications DoM gave a fighter (6805 / 6810); the order itself is Clothes'
				if (m->should_fight_for_player()) {
					Hud(Name(a) + (m->GetShouldHoldWeaponsOverride() ? " will only carry weapons when set to assist the player." : " will always carry weapons."));
				}
				Clothes::ToggleWeapons(a);
			} else if (HasAlias(a)) {
				ActorCall(a, In(a, "DOMShouldHoldWeapons") ? "HoldNoWeapons" : "HoldWeapons", In(a, "DOMShouldHoldWeapons") ? Vars{} : Vars{ V(Player()) });
			}
		}

		void WearArmor(RE::Actor* a)  // K 6816 DOMDoWearArmor
		{
			if (!a || Fleeing(a)) {
				return;
			}
			if (Registry::IsCaptive(a)) {
				Clothes::ToggleArmor(a);
			} else if (HasAlias(a)) {
				ActorCall(a, In(a, "DOMShouldWearArmor") ? "WearNoArmor" : "WearArmor", In(a, "DOMShouldWearArmor") ? Vars{} : Vars{ V(Player()) });
			}
		}

		// --- info (K 6341-6417) --------------------------------------------------------------------------------------
		// DoM bug, fixed: DOMDoNPCTraitsVerbose / DOMDoNPCTraits asked isADOMSlave and gave a slaver (a DOM actor) the
		// stranger's text (K 6347). The verbose and short texts are one native text (Diary), as DOM_Core's are.
		void Traits(RE::Actor* a, bool a_verbose)
		{
			if (a) {
				DebugHud(std::string(a_verbose ? "Get personality traits for " : "Get personality values for ") + Name(a));
				Diary::ShowTraits(a);
			}
		}

		void Feelings(RE::Actor* a, bool a_verbose)
		{
			if (a) {
				DebugHud(std::string(a_verbose ? "Get feelings for " : "Get feelings values for ") + Name(a));
				Diary::ShowFeelings(a);
			}
		}

		// --- K 6570 DOMDoAction: DoM's MCM "action" (name, type, flag) on the target or on the group --------------
		void AllOrderSlaves(const std::string& a_order, const std::string& a_reason = "", bool a_flag = false, float a_distance = 3000.0f, bool a_send = true);
		void AllOrderSlavers(const std::string& a_order, const std::string& a_reason, bool a_flag, float a_distance, bool a_send);
		void AllOrderSlavesAndSlavers(const std::string& a_order, const std::string& a_reason = "", bool a_flag = false, float a_distance = 10000.0f);
		void AllOrderBags(const std::string& a_order, const std::string& a_reason = "", bool a_flag = false, float a_distance = 3000.0f, bool a_send = true);

		void ActionActor(RE::Actor* a, const std::string& a_event, const std::string& a_type, bool a_flag)  // K 6589
		{
			if (Fleeing(a)) {
				return;
			}
			if (a) {
				DebugHud("Order " + a_event + " " + a_type + " to " + Name(a));
				if (HasAlias(a)) {
					ActorCall(a, "DoOrder", { V(Player()), VS(a_event), VS(a_type), VB(a_flag) });
				}
				return;
			}
			AllOrderSlaves(a_event, a_type, a_flag);
		}

		void Action(RE::Actor* a)  // K 6570
		{
			const auto name = Settings::Text("ActionName");
			const auto type = Settings::Text("ActionType");
			const bool flag = Toggle("ActionFlag");
			if (Toggle("ActionGroup")) {
				AllOrderSlaves(name, type, flag);  // K 6610 DOMDoActionGroup
				return;
			}
			if (!a) {
				a = ActorById(g_previousTarget);
				if (!a || !a->Is3DLoaded()) {
					return;
				}
			} else {
				g_previousTarget = a->GetFormID();
			}
			ActionActor(a, name, type, flag);
		}

		// --- K 6637 SpecialReset / 6655 DOMDoFixMe for an actor without a slot ------------------------------------
		void SpecialReset(RE::Actor* a)
		{
			if (!a) {
				return;
			}
			Vm::CallNative(a, "Disable", Vm::Callback{}, false);
			Vm::CallNative(a, "Enable", Vm::Callback{}, false);
			Vm::CallNative(a, "SetAlpha", Vm::Callback{}, 1.0f, false);
			Util::CalmActorFast(a);
			a->Update3DModel();  // QueueNiNodeUpdate
			Vm::CallNative(a, "AllowPCDialogue", Vm::Callback{}, true);
			Vm::CallNative(a, "AllowBleedoutDialogue", Vm::Callback{}, true);
			Registry::Remove(a, "DOMActionFleeing");
			Registry::Remove(a, "DOMDrunkLevel");
			if (auto* idle = Forms::PropAs<RE::TESIdleForm>("DOM_Core", "IdleDrunkStop")) {
				Vm::CallNative(a, "PlayIdle", Vm::Callback{}, idle);
			}
			a->NotifyAnimationGraph("IdleForceDefaultState");
			logger::info("keys: special reset of {} {:08X}", Name(a), a->GetFormID());
		}

		// --- K 10268-10449: witnesses, alarms, the unaware / overwhelmed rolls ---------------------------------------
		bool ActorAlarm(RE::Actor* a)  // K 10363 TryActorSendAssaultAlarm
		{
			auto* cell = a ? a->GetParentCell() : nullptr;
			if (!cell) {
				return false;
			}
			Vm::CallNative(a, "SendAssaultAlarm", Vm::Callback{});
			return true;
		}

		bool FactionAlarm(RE::TESFaction* a_faction)  // K 10374 TryFactionSendAssaultAlarm
		{
			auto* player = Player();
			if (!a_faction || !player || !player->GetParentCell()) {
				return false;
			}
			Vm::CallNative(a_faction, "SendAssaultAlarm", Vm::Callback{});
			return true;
		}

		// K 10343-10347: the witness found yells for help - the assault alarm from the witness (K 10363), DoM's line
		bool WitnessYells(RE::Actor* a_witness, RE::Actor* a_victim)
		{
			if (!a_witness || !a_victim || !ActorAlarm(a_witness)) {
				return false;
			}
			Hud(Name(a_witness) + " saw you assaulting " + Name(a_victim) + " and yells for help!");
			logger::info("keys: {} {:08X} witnessed the assault on {:08X}", Name(a_witness), a_witness->GetFormID(), a_victim->GetFormID());
			return true;
		}

		// K 10268 isRescuedByWitness: a lover who was submitted before is not rescued; else the witness search of the
		// predator's eye (the victim's crime faction and family who see the player) raises the alarm
		bool RescuedByWitness(RE::Actor* a_victim, bool a_check)
		{
			if (!a_victim) {
				return false;
			}
			if (RelationshipToPlayer(a_victim) >= 4 && Rank(a_victim, "DOMTrainSubmission") >= 84) {
				return false;
			}
			if (!a_check) {
				return false;
			}
			return WitnessYells(DOMFW::Prey::Witness(a_victim), a_victim);
		}

		bool Overwhelmed(RE::Actor* a)  // K 10385 isOverwhelmed
		{
			const auto name = Name(a);
			if (RelationshipToPlayer(a) >= 4) {
				Notification(a, name + (IsSex(a, 0) ? " trustfully lets you close your hands around his neck" : " trustfully lets you close your hands around her neck"));
				return true;
			}
			const auto t = Personality::Ensure(a);
			int        x = static_cast<int>(Mind::RandomInt(34, 100));
			if (RelationshipToPlayer(a) > 1 && static_cast<float>(x) < t[0]) {  // honesty
				Notification(a, name + " should not have trusted your friendship");
				return true;
			}
			if (a->IsInCombat()) {
				x -= 34;  // malus in combat
			}
			if (static_cast<float>(x) < t[6]) {
				Notification(a, name + " is too wilful to let you have it your way");
				return false;
			}
			if (static_cast<float>(x) < t[7]) {
				Notification(a, name + " is too tough to let you have it your way");
				return false;
			}
			x += 34;
			if (static_cast<float>(x) < t[11]) {
				Notification(a, name + " is too smart to let you have it your way");
				return false;
			}
			if (static_cast<float>(x) < t[9]) {
				Notification(a, name + " is not going to let you have it your way");
				return false;
			}
			Notification(a, "You grab an unwary " + name);
			return true;
		}

		bool Unaware(RE::Actor* a)  // K 10427 isUnaware
		{
			const auto name = Name(a);
			if (RelationshipToPlayer(a) >= 4) {
				Notification(a, name + (IsSex(a, 0) ? " would let you do anything to him" : " would let you do anything to her"));
				return true;
			}
			const auto* state = a->AsActorState();
			if (state && state->IsBleedingOut()) {
				Notification(a, name + " is wounded and unaware of your attack");
				return true;
			}
			auto* player = RE::PlayerCharacter::GetSingleton();
			if (player && a->RequestDetectionLevel(player) <= 0) {
				Notification(a, "You succesfully sneak behind " + name + "'s back");
				return true;
			}
			const auto skills = Mind::Mind::player_GetSkills();
			if (Mind::RandomFloat() * 100.0f < skills[3]) {  // GetSkillPredator
				Notification(a, "You deceitfully approach an unwary " + name);
				return true;
			}
			return Overwhelmed(a);
		}

		// --- K 10453-10537, 10909: the animations of the aggressor and the victim -----------------------------------
		void SetRestrained(RE::Actor* a, bool a_on)  // setRestrained / setDontMove
		{
			Vm::CallNative(a, "SetRestrained", Vm::Callback{}, a_on);
			Vm::CallNative(a, "SetDontMove", Vm::Callback{}, a_on);
		}

		void AggressorAnim(RE::Actor* a, const std::string& a_anim)  // K 10453 Anim_AggressorByString
		{
			if (!a || !Animations::Allowed(a, a_anim)) {
				return;
			}
			if (a->IsPlayerRef()) {
				if (Toggle("doPlayerIdle")) {
					Util::StandUpActorFast(a);
					Util::CalmActorFast(a);
					auto* camera = RE::PlayerCamera::GetSingleton();
					if (camera && camera->IsInFirstPerson()) {
						camera->ForceThirdPerson();
					}
					// CalmActorFast only queues the sheathe; DoM waited 1 s after it (18.12)
					Util::AfterSheathe(a, a_anim.c_str(), [anim = a_anim] { Player()->NotifyAnimationGraph(RE::BSFixedString(anim)); });
				}
				return;
			}
			Util::StandUpActorFast(a);
			Util::CalmActorFast(a);
			SetRestrained(a, true);
			a->NotifyAnimationGraph(RE::BSFixedString(a_anim));
		}

		void AggressorReset(RE::Actor* a)  // K 10476
		{
			// always released: the 2 s release of AggressorTieUpAnim must not be lost if a scene took the actor meanwhile
			// (SexLab restores SetRestrained, not SetDontMove; OStim restores neither) - no animation event is sent here
			if (a && !a->IsPlayerRef()) {
				SetRestrained(a, false);
			}
		}

		// K 10488 / 10498: the binding (lockpick idle) or cutting animation, released after 2 s
		void AggressorTieUpAnim(RE::Actor* a, bool a_untie)
		{
			const char* anim = a_untie ? "BoundStandingCutNPC" : "IdleLockpick";
			// in a scene neither the animation nor the restrain / release around it (SetRestrained(false) would free an
			// actor the scene holds)
			if (!a || (a->IsPlayerRef() && !Toggle("DoAnimPlayerTieup")) || !Animations::Allowed(a, anim)) {
				return;
			}
			Util::CalmActorFast(a);
			AggressorAnim(a, anim);
			const auto id = a->GetFormID();
			After(2000ms, [id] { AggressorReset(ActorById(id)); });
		}

		void VictimTieUpAnim(RE::Actor* a, int a_type, std::string a_pose)  // K 10909 Anim_VictimTieUp
		{
			if (!a) {
				return;
			}
			if (a_pose.empty()) {
				const char* key = a_type == 1 ? "DOMTiedUpKneeling" : a_type == 2 ? "DOMTiedUpInBed" : "DOMTiedUpLaying";
				a_pose = Animator::PoseFromList(key, -1, a_type == 2 ? "DOMZapBedTied" : a_type == 1 ? "DOMZapWriPose06" : "DOMZapWriPose14");
			}
			if (Animations::Allowed(a, a_pose)) {
				a->NotifyAnimationGraph(RE::BSFixedString(a_pose));
			}
		}

		void Knockout(RE::Actor* a)  // K 10508 AnimKnockout
		{
			if (!a) {
				return;
			}
			Vm::CallNative(a, "SetUnconscious", Vm::Callback{}, true);
			a->StopCombat();
			Forms::StopCombatAlarm(a);
			const auto* state = a->AsActorState();
			if (state && (state->GetSitSleepState() != RE::SIT_SLEEP_STATE::kNormal)) {
				Util::StandUpActorFast(a);
				Util::CalmActorFast(a);
			}
			auto anims = Animator::List("DOMKnockout");
			if (anims.empty()) {
				anims = { "DOMBaboDefeatKnockOutStart", "DOMBaboDefeatKnockOutLoop" };
			}
			const auto id = a->GetFormID();
			for (std::size_t i = 0; i < anims.size(); ++i) {
				const std::string anim = anims[i];
				After(std::chrono::milliseconds(4000 * i), [id, anim] {
					if (auto* t = ActorById(id); t && Animations::Allowed(t, anim)) {
						t->NotifyAnimationGraph(RE::BSFixedString(anim));
					}
				});
			}
		}

		// K 10983 / 11024 and the events 11008 / 11049: tie-up and untie animation of the one who does it
		void OnTieupAnim(RE::Actor* a, const std::string& a_msg, bool a_untie)
		{
			if (!a || Forms::IsDeadState(a)) {
				return;
			}
			const auto* state = a->AsActorState();
			if (!a_untie && state && state->IsUnconscious()) {
				return;
			}
			if (!a_msg.empty()) {
				Notification(a, a_msg);
			}
			AggressorTieUpAnim(a, a_untie);
		}

		void SendTieupAnim(RE::Actor* a, const std::string& a_msg, bool a_untie)
		{
			// DoM sent the mod event DOM_TieupAnimation / DOM_UntieAnimation when sendDOMCaptureEvent was on and its own
			// OnTieupAnimation received it; here the animation runs directly and the event still goes out for other mods
			if (Toggle("sendDOMCaptureEvent")) {
				if (auto* source = SKSE::GetModCallbackEventSource()) {
					SKSE::ModCallbackEvent event{ a_untie ? "DOM_UntieAnimation" : "DOM_TieupAnimation", RE::BSFixedString(a_msg), 0.0f, a };
					source->SendEvent(&event);
				}
			}
			OnTieupAnim(a, a_msg, a_untie);
		}

		void CaptureAnim(RE::Actor* a, const std::string& a_msg, bool a_behind, bool a_unconscious)  // K 10948
		{
			if (!a || Forms::IsDeadState(a)) {
				return;
			}
			if (!a_msg.empty()) {
				Notification(a, a_msg);
			}
			Script("DOM_Dialogue", "ChooseAttackAnswer", { V(a), V(Player()) });
			// akPlayer.SendOrderAnimateAbduction*: the player's DOM_Actor (the player alias of DOM01)
			if (auto* player = Player()) {
				const char* fn = a_unconscious ? "SendOrderAnimateAbductionFloor" : a_behind ? "SendOrderAnimateAbductionBack" : "SendOrderAnimateAbductionFront";
				ActorCall(player, fn, { V(a) });
			}
			const auto* state = a->AsActorState();
			if (state && state->IsUnconscious()) {
				Vm::CallNative(a, "SetUnconscious", Vm::Callback{}, false);
			}
		}

		void CaptureFront(RE::Actor* a, const std::string& a_msg)  // K 10539 DOMActorCaptureFront
		{
			if (!a) {
				return;
			}
			CaptureAnim(a, a_msg, false, false);
			const auto& anims = Animator::List("DOMCaptureStandingFront", 1);
			const std::string last = anims.empty() ? std::string("DOMBabo_ChokeRape03_A1_S2") : anims.back();
			const auto        id = a->GetFormID();
			// DOM02.Capture (Captivity), then the fear boost of an abduction (the circumstances note is the capture's own)
			Script("DOM_SlaveManager", "Capture", { V(a), VS(last) }, Vm::OnResult([id](Var) {
				SKSE::GetTaskInterface()->AddTask([id] {
					if (auto* m = MindOf(ActorById(id))) {
						m->TrainFear(20.0f);
					}
				});
			}));
		}

		// --- K 10860 / 10893: hands and feet, equip -----------------------------------------------------------------
		void UnequipFeetAndHands(RE::Actor* a)
		{
			if (!a) {
				return;
			}
			auto* mgr = RE::ActorEquipManager::GetSingleton();
			const auto unequip = [&](RE::TESBoundObject* a_item) {
				if (a_item && mgr) {
					mgr->UnequipObject(a, a_item, nullptr, 1, nullptr, true, false, false, true);
				}
			};
			for (const auto slot : { RE::BIPED_MODEL::BipedObjectSlot::kFeet, RE::BIPED_MODEL::BipedObjectSlot::kShield, RE::BIPED_MODEL::BipedObjectSlot::kHands }) {
				unequip(a->GetWornArmor(slot));
			}
			for (const bool left : { false, true }) {
				auto* obj = a->GetEquippedObject(left);
				unequip(obj ? obj->As<RE::TESBoundObject>() : nullptr);
			}
			if (auto* ammo = a->GetCurrentAmmo()) {
				unequip(ammo);
			}
		}

		void AddAndEquip(RE::Actor* a, RE::TESObjectARMO* a_item)  // K 10893 AddAndEquipItem
		{
			if (!a || !a_item) {
				return;
			}
			const auto counts = a->GetInventoryCounts();
			if (const auto it = counts.find(a_item); it == counts.end() || it->second <= 0) {
				a->AddObjectToContainer(a_item, nullptr, 1, nullptr);
			}
			// EquipItemTight for a device (cannot be taken off by hand), EquipItemLoose otherwise; silent either way
			const bool tight = Devices::IsItemDevice(a_item);
			Vm::CallNative(a, "EquipItem", Vm::Callback{}, static_cast<RE::TESForm*>(a_item), tight, true);
		}

		// --- K 11299 / 11328: spells ----------------------------------------------------------------------------------
		int ClearSpells(RE::Actor* a, bool a_base)
		{
			if (!a) {
				return -1;
			}
			std::vector<RE::SpellItem*> spells;
			if (a_base) {
				auto* base = a->GetActorBase();
				auto* data = base ? base->GetSpellList() : nullptr;
				if (!data || !data->spells) {
					return 0;
				}
				for (std::uint32_t i = 0; i < data->numSpells; ++i) {
					if (data->spells[i]) {
						spells.push_back(data->spells[i]);
					}
				}
			} else {
				for (auto* s : a->GetActorRuntimeData().addedSpells) {
					if (s) {
						spells.push_back(s);
					}
				}
			}
			for (auto* s : spells) {
				a->RemoveSpell(s);
			}
			logger::info("keys: {} spell(s) removed from {} {:08X}", spells.size(), Name(a), a->GetFormID());
			return static_cast<int>(spells.size());
		}

		// ================================================================================ the menus (K 793-10264)
		// --- the call menus (K 793-1140) ---
		void CallSlaveMenu(RE::Actor* a)  // K 859
		{
			if (!a || a->IsPlayerRef() || Fleeing(a) || !IsDOMSlave(a)) {
				return;
			}
			Wheel w;
			for (int i = 0; const char* t : { "Status ", "Order ", "Abuse ", "Training ", "Restrain ", "Clothes " }) {
				Set(w, i++, t);
			}
			Show("DOMWheelSlaveMessage", w, For(a, [](RE::Actor* t, int idx) {
				DebugHud("Call slave menu: " + std::to_string(idx));  // DoM always showed it: a debug leftover
				switch (idx) {
				case 0: StatusMenu(t); break;
				case 1: OrderMenu(t); break;
				case 2: AbuseMenu(t); break;
				case 3: TrainingMenu(t); break;
				case 4: TieUpMenu(t); break;
				case 5: ClothesMenu(t); break;
				default: break;
				}
			}), Mode::Call);
		}

		void CallTrainerMenu(RE::Actor* a)  // K 923
		{
			if (!a || a->IsPlayerRef() || Fleeing(a)) {
				return;
			}
			Wheel w;
			for (int i = 0; const char* t : { "Status ", "Order ", "Abuse ", "Training ", "Management ", "Trainees " }) {
				Set(w, i++, t);
			}
			Show("DOMWheelTrainerMessage", w, For(a, [](RE::Actor* t, int idx) {
				DebugHud("Call trainer menu: " + std::to_string(idx));
				switch (idx) {
				case 0: StatusMenu(t); break;
				case 1: OrderMenu(t); break;
				case 2: AbuseMenu(t); break;
				case 3: TrainingMenu(t); break;
				case 4: TrainerManagementMenu(t); break;
				case 5: TrainerAbuseMenu(t); break;
				default: break;
				}
			}), Mode::Call);
		}

		void CallSlaverMenu(RE::Actor* a)  // K 984
		{
			if (!a || a->IsPlayerRef() || Fleeing(a)) {
				return;
			}
			Wheel w;
			for (int i = 0; const char* t : { "Status ", "Order ", "Speech ", "Physical ", "Management ", "Trainees " }) {
				Set(w, i++, t);
			}
			Show("DOMWheelSlaverMessage", w, For(a, [](RE::Actor* t, int idx) {
				DebugHud("Call slaver menu: " + std::to_string(idx));
				switch (idx) {
				case 0: NPCMenu(t); break;
				case 1: OrderMenu(t); break;
				case 2: NPCAbuseMenu(t); break;
				case 3: TrainingMenu(t); break;
				case 4: TrainerManagementMenu(t); break;
				case 5: TrainerAbuseMenu(t); break;
				default: break;
				}
			}), Mode::Call);
		}

		void CallNPCMenu(RE::Actor* a)  // K 1049
		{
			if (!a || a->IsPlayerRef() || Fleeing(a)) {
				return;
			}
			Wheel w;
			for (int i = 0; const char* t : { "Status ", "Services ", "Abuse ", "Training ", "Restrain ", "Clothes ", "Abduction " }) {
				Set(w, i++, t);
			}
			Show("DOMWheelNPCMessage", w, For(a, [](RE::Actor* t, int idx) {
				DebugHud("Call NPC menu: " + std::to_string(idx));
				switch (idx) {
				case 0: NPCMenu(t); break;
				case 1: NPCSlaveMenu(t); break;
				case 2: NPCAbuseMenu(t); break;
				case 3: NPCTrainingMenu(t); break;
				case 4: TieUpMenu(t); break;
				case 5: ClothesMenu(t); break;
				case 6: Keys("DOMActorAbduction", { V(t) }); break;
				default: break;
				}
			}), Mode::Call);
		}

		void CallGroupMenu()  // K 1120
		{
			Wheel w;
			for (int i = 0; const char* t : { "Status ", "Order ", "Abuse ", "Training ", "Pose ", "Restrain ", "Attention ", "Clothes " }) {
				Set(w, i++, t);
			}
			Show("DOMWheelGroupMessage", w, [](int idx) {
				DebugHud("Call group menu: " + std::to_string(idx));
				switch (idx) {
				case 0: AllStatusMenu(); break;
				case 1: AllOrderMenu(); break;
				case 2: AllAbuseMenu(); break;
				case 3: AllTrainingMenu(); break;
				case 4: AllPoseMenu(); break;
				case 5: AllTieUpMenu(true, true); break;
				case 6: AllAttentionMenu(); break;
				case 7: AllClothesMenu(); break;
				default: break;
				}
			},
				Mode::Call);
		}

		void CallMenu(RE::Actor* a)  // K 793 DOMDoCallMenu
		{
			if (!a || a->IsPlayerRef()) {
				if (auto* sack = CrosshairSack()) {
					SackMenu(sack);
				} else if (Toggle("GroupIsDefaultMenu")) {
					CallGroupMenu();
				}
				return;
			}
			if (Fleeing(a)) {
				return;
			}
			if (IsDOMSlaver(a)) {
				CallSlaverMenu(a);
			} else if (IsPahSlave(a) || IsDOMSlave(a)) {
				Rank(a, "DOMPlayerSlaveFaction") == 2 ? CallTrainerMenu(a) : CallSlaveMenu(a);
			} else {
				CallNPCMenu(a);
			}
		}

		// --- K 1142 DOMDoOrderMenu / 1199 ShowDOMOrderMenu ---
		std::string Behaviour(RE::Actor* a)  // sl_alias.behaviour as DoM spelled it
		{
			auto* p = Registry::Find(a);
			if (!p || !p->Is(Registry::kCaptive)) {
				return "";
			}
			if (const auto s = ActorAlias::StateName(a); !s.empty()) {
				return s;
			}
			switch (p->behaviour) {
			case Registry::Behaviour::Follow: return "follow_player";
			case Registry::Behaviour::Wait: return "wait";
			case Registry::Behaviour::Sandbox: return "wait_sandbox";
			case Registry::Behaviour::Fleeing: return "flee_and_cower";
			case Registry::Behaviour::None: return "do_nothing";
			default: return Registry::Name(p->behaviour);
			}
		}

		bool Restrained(RE::Actor* a) { return Rank(a, "DOMActionTied") > 0; }  // sl_alias.is_restrained

		void OrderMenu(RE::Actor* a)
		{
			if (Fleeing(a) || NoTarget(a, AllOrderMenu)) {
				return;
			}
			if (IsDOMActor(a)) {
				const bool duty = In(a, "DOMActionOnDuty");
				const auto beh = Behaviour(a);
				const bool slot = HasAlias(a);
				auto*      m = MindOf(a);
				Wheel      w;
				Set(w, 0, "Inventory ");
				if (slot && beh != "follow_player") {
					Set(w, 1, "Follow me ");
				} else if (!duty) {
					Set(w, 1, "Follow mode ");
				}
				if (duty) {
					Set(w, 1, "On duty ", false);
					Off(w, 2);
					Off(w, 3);
					if (slot && ActorAlias::CanMove(a)) {
						Set(w, 5, "Put in bag ");
					}
				} else {
					Set(w, 2, slot && beh != "wait" ? "Stand still " : "Stand mode ");
					Set(w, 3, slot && beh != "wait_sandbox" ? "Wait here " : "Wait mode ");
					if (m && m->is_slave()) {
						if (Restrained(a)) {
							Set(w, 5, "Untie ");
						} else if (ActorAlias::CanMove(a)) {
							Set(w, 5, "Put in bag ");
						}
						Set(w, 6, "Tie up ");
					} else if (Restrained(a)) {
						Set(w, 5, "Untie ");
					}
					Set(w, 7, "Pose for me ");
				}
				// DoM bug, fixed: "!sl_alias.is_restrained" read a None alias for a DOM actor without a slot (K 1295)
				if (!Restrained(a)) {
					Set(w, 4, "Order to ");
				}
				Show("DOMSlaveOrderMessage", w, For(a, [](RE::Actor* t, int idx) {
					const bool onDuty = In(t, "DOMActionOnDuty");
					if (idx == 0) {
						Keys("DOMDoOpenInventory", { V(t) });
					} else if (idx == 1) {
						Keys("DOMDoFollowMe", { V(t) });
					} else if (idx == 2) {
						Keys("DOMDoStandStill", { V(t) });
					} else if (onDuty) {
						if (idx == 5 && IsDOMSlave(t)) {
							BagOrder(t);
						} else if (idx == 4) {
							FavorOrder(t);
						}
					} else if (idx == 3) {
						Keys("DOMDoWaitSandbox", { V(t) });
					} else if (idx == 5) {
						if (Restrained(t)) {
							Keys("DOMDoUntie", { V(t) });
						} else if (IsDOMSlave(t)) {
							BagOrder(t);
						}
					} else if (idx == 6) {
						if (IsDOMSlave(t)) {
							TieUpMenu(t);
						}
					} else if (idx == 7) {
						Keys("DOMDoPoseMenu", { V(t) });
					} else if (idx == 4) {
						FavorOrder(t);
					}
				}));
			} else if (IsPahSlave(a)) {
				PahCall("DoOrderMenu", { V(a) });
			} else {
				NPCSlaveMenu(a);
			}
		}

		// --- K 1303 DOMDoAbuseMenu / 1424 ShowDOMAbuseMenu ---
		void PunishingMenu(RE::Actor* a);
		void PraisingMenu(RE::Actor* a);
		void InsultMenu(RE::Actor* a);
		void ThreatenMenu(RE::Actor* a);
		void ComfortMenu(RE::Actor* a);
		void FlatterMenu(RE::Actor* a);
		void PromiseMenu(RE::Actor* a);

		void AbuseMenu(RE::Actor* a)
		{
			if (Fleeing(a) || NoTarget(a, AllAbuseMenu)) {
				return;
			}
			if (IsDOMActor(a)) {
				int         nScold = 1, nPraise = 1;
				std::string pshReason, prsReason;
				const bool  busy = Toggle("SingleTellToggle") && Animator::Busy(a);
				auto*       m = MindOf(a);
				if (m) {
					nScold = m->GetNumberOfNextPunishmentReasons();
					if (nScold == 1) {
						if (m->GetNumberOfExtraPunishmentReasons() == 0) {
							pshReason = m->GetNextPunishmentReason(0);
						}
					} else if (nScold == 0) {
						if (m->HasExtraPunishmentForCrying()) {
							++nScold;
							pshReason = "crying";
						}
						if (m->HasExtraPunishmentForAngry()) {
							++nScold;
							pshReason = "angry";
						}
						if (m->HasExtraPunishmentForPosture()) {
							++nScold;
							pshReason = "pose";
						}
					}
					nPraise = m->GetNumberOfNextPraiseReasons();
					if (nPraise == 1) {
						if (m->GetNumberOfExtraPraiseReasons() == 0) {
							prsReason = m->GetNextPraiseReason(0);
						}
					} else if (nPraise == 0 && m->HasExtraPraiseForCrying()) {
						++nPraise;
						prsReason = "crying";
					}
				}
				Wheel w;
				if (m && m->is_slave()) {
					if (m->whipping_active) {
						Set(w, 0, "Whipping ", false);
					} else {
						Set(w, 0, nScold == 1 ? "Punish " + pshReason : "Punish ");
					}
					Set(w, 2, "Insult ", !busy);
					Set(w, 3, "Threaten ", !busy);
				}
				Set(w, 1, "Upkeeping ");
				if (!busy) {
					Set(w, 4, nPraise == 1 ? "Praise " + prsReason : "Praise ");
					Set(w, 5, "Comfort ", In(a, "DOMTobeComfortedFaction"));
					Set(w, 6, "Flatter");
					Set(w, 7, "Promise ");
				} else {
					Set(w, 4, "Busy ", false);
					Set(w, 5, "Comfort ", false);
					Set(w, 6, "Flatter", false);
					Set(w, 7, "Promise ", false);
				}
				Show("DOMSlaveAbuseMessage", w, For(a, [](RE::Actor* t, int idx) {
					switch (idx) {
					case 0: PunishingMenu(t); break;
					case 1: UpkeepingMenu(t); break;
					case 2: InsultMenu(t); break;
					case 3: ThreatenMenu(t); break;
					case 4: PraisingMenu(t); break;
					case 5: ComfortMenu(t); break;
					case 6: FlatterMenu(t); break;
					case 7: PromiseMenu(t); break;
					default: break;
					}
				}));
			} else if (IsPahSlave(a)) {
				PahCall("DoAbuseMenu", { V(a) });
			} else {
				NPCAbuseMenu(a);
			}
		}

		void NPCAbuseMenu(RE::Actor* a)  // K 1346 / 1370
		{
			if (!a || a->IsChild()) {
				return;
			}
			Wheel w;
			for (int i = 0; const char* t : { "Punish ", "Upkeeping ", "Insult ", "Feed ", "Praise ", "Hug ", "Flatter " }) {
				Set(w, i++, t);
			}
			if (!In(a, "DOMShouldWalkOnFour")) {
				if (In(a, "DOMShouldBeRespectful") && a->HasKeywordString("ActorTypeNPC") && !Devices::HasCuffs(a)) {
					Set(w, 7, "Walk on 4 ");
				}
			} else {
				Set(w, 7, "Walk Normal ");
			}
			Show("DOMNPCAbuseMessage", w, For(a, [](RE::Actor* t, int idx) {
				switch (idx) {
				case 0: PunishingMenu(t); break;
				case 1: UpkeepingMenu(t); break;
				case 2: InsultMenu(t); break;
				case 3: VampireKiss(t); break;
				case 4: PraisingMenu(t); break;
				// "Hug": DoM's comfort menu, which for an NPC without a slot is the hug itself (K 5705)
				case 5: ComfortMenu(t); break;
				case 6: FlatterMenu(t); break;
				case 7: Keys("DOMDoWalkOnFour", { V(t) }); break;
				default: break;
				}
			}));
		}

		// --- K 1573 DOMDoStatusMenu / 1626 / 1699 ShowDOMTaskMenu ---
		Wheel TaskWheel(RE::Actor* a)
		{
			Wheel      w;
			const bool slot = a && HasAlias(a);
			const auto beh = slot ? Behaviour(a) : std::string();
			const int  mode = slot ? Rank(a, "DOMWorkMode") : -1;
			const bool male = a && IsSex(a, 0);
			Set(w, 0, slot && beh == "clean_house" ? (male ? "Be my servant " : "Be my maid ") : "Sweeping ");
			static constexpr const char* names[] = { "Mining ", "Cut wood ", "Cook ", "Forage ", "Harvest ", "Create " };
			for (int i = 1; i <= 6; ++i) {
				const bool working = slot && beh == "work" && mode == i;
				const bool on = (i == 3 || i == 6) ? working : true;  // cook and create only when already at it (K 1770 / 1812)
				Set(w, i, working ? "Working " : names[i - 1], on);
			}
			Set(w, 7, "Go to jail ");
			return w;
		}

		void TaskMenu(RE::Actor* a)  // K 1609-1616
		{
			Show("DOMSlaveTaskMessage", TaskWheel(a), For(a, [](RE::Actor* t, int idx) {
				if (idx == 0) {
					Keys("DOMDoCleanTheMess", { V(t) });
				} else if (idx >= 1 && idx < 7) {
					Keys("DOMDoWork", { V(t), VI(idx) });
				} else if (idx == 7) {
					Keys("DOMDoJail", { V(t) });
				}
			}));
		}

		void StatusMenu(RE::Actor* a)
		{
			if (Fleeing(a) || NoTarget(a, AllStatusMenu)) {
				return;
			}
			if (IsDOMActor(a)) {
				auto* m = MindOf(a);
				Wheel w;
				Set(w, 0, "Personality ");
				Set(w, 1, "Feelings ");
				Set(w, 2, "Mood ");
				Set(w, 3, "Status ");
				Set(w, 4, m && m->should_be_respectful() ? "No need to be respectful " : "Be respectful ");
				Set(w, 6, m && m->should_fight_for_player() ? "Don't fight " : "Fight for me ");
				if (m && m->is_slave()) {
					Set(w, 5, m->should_be_silent() ? "Don't be silent " : "Be silent ");
					if (!In(a, "DOMActionOnDuty")) {
						Set(w, 7, "Task ");
					}
				}
				Show("DOMSlaveStatusMessage", w, For(a, [](RE::Actor* t, int idx) {
					switch (idx) {
					case 0: Diary::ShowTraits(t); break;    // DOMCore.DOMWheelTraits
					case 1: Diary::ShowFeelings(t); break;  // DOMCore.NPCWheelFeelings
					case 2: Keys("DOMDOMood", { V(t) }); break;
					case 3: Keys("DOMDoStatus", { V(t) }); break;
					case 4: Keys("DOMDoBeRespectful", { V(t) }); break;
					case 6: Keys("DOMDoFightForMe", { V(t) }); break;
					default: break;
					}
					if (IsDOMSlave(t)) {
						if (idx == 5) {
							Keys("DOMDoBeSilent", { V(t) });
						} else if (idx == 7 && !In(t, "DOMActionOnDuty")) {
							TaskMenu(t);
						}
					}
				}));
			} else if (IsPahSlave(a)) {
				PahCall("DoStatusMenu", { V(a) });
			} else {
				NPCMenu(a);
			}
		}

		// --- K 1830 DOMDoTrainingMenu / 1876 / 1902 ---
		void SexMenu(RE::Actor* a);
		void RapeMenu(RE::Actor* a);
		void KissMenu(RE::Actor* a);
		void AttentionMenu(RE::Actor* a);
		void InspectMenu(RE::Actor* a);

		Wheel TrainingWheel(RE::Actor* a)
		{
			const bool slot = HasAlias(a);
			auto*      m = MindOf(a);
			const bool canAnimate = !slot || (a->Is3DLoaded() && !Animator::Busy(a) && !Sex::IsAnimating(a));
			Wheel      w;
			if (!m || m->is_slave()) {
				if (HasFramework()) {
					Set(w, 1, "Rape ", !(m && !canAnimate));
				}
				Set(w, 3, In(a, "DOMShouldBeNoOrgasm") ? "Free orgasm " : "Control orgasm ");
				Set(w, 4, "Attention ");
				Set(w, 6, "Inspect ");
			}
			Set(w, 0, "Clothes ", !(Registry::IsCaptive(a) && Clothes::Busy(a)));
			if (HasFramework()) {
				Set(w, 2, "Sex ", canAnimate);
			}
			Set(w, 5, "Kiss ");
			Set(w, 7, In(a, "DOMActionMasturbating") ? "Masturbate harder " : "Masturbate ", !In(a, "DOMActionOnDuty"));
			return w;
		}

		void ExtraTags(const std::string& a_tags)  // DOMSexlab.DefaultSexlabExtraTags = ...
		{
			g_extraTags = a_tags;
			auto* home = Forms::Home("DOM_Sexlab");
			auto* vm = Vm::Get();
			if (auto object = home && vm ? BoundObject(Vm::HandleOf(home), "DOM_Sexlab") : nullptr) {
				Var v = VS(a_tags);
				vm->SetPropertyValue(object, "DefaultSexlabExtraTags", v);
			}
		}

		void TrainingMenu(RE::Actor* a)
		{
			if (Fleeing(a) || NoTarget(a, AllTrainingMenu)) {
				return;
			}
			if (IsDOMActor(a)) {
				Show("DOMSlaveTrainingMessage", TrainingWheel(a), For(a, [](RE::Actor* t, int idx) {
					if (idx == 0) {
						ClothesMenu(t);
					} else if (idx == 2) {
						ExtraTags("");
						SexMenu(t);
					} else if (idx == 5) {
						KissMenu(t);
					} else if (idx == 7 && !In(t, "DOMActionOnDuty")) {
						Keys("DOMDoMasturbateMenu", { V(t) });
					}
					if (IsDOMSlave(t)) {
						if (idx == 1) {
							ExtraTags("");
							RapeMenu(t);
						} else if (idx == 3) {
							Keys("DOMDoSetOrgasmStatus", { V(t) });
						} else if (idx == 4) {
							AttentionMenu(t);
						} else if (idx == 6) {
							InspectMenu(t);
						}
					}
				}));
			} else if (IsPahSlave(a)) {
				PahCall("DoTrainingMenu", { V(a) });
			} else {
				NPCTrainingMenu(a);
			}
		}

		void NPCTrainingMenu(RE::Actor* a)
		{
			// Deviation (owner, 09.12): DoM opened the training wheel (rape, sex, clothes, kiss, inspect, masturbate) on any
			// NPC under the crosshair; it opens on slaves only, a free NPC is captured first
			if (!a || a->IsChild() || !IsASlave(a)) {
				return;
			}
			Show("DOMSlaveTrainingMessage", TrainingWheel(a), For(a, [](RE::Actor* t, int idx) {
				switch (idx) {
				case 0: ClothesMenu(t); break;
				case 1: ExtraTags(""); RapeMenu(t); break;
				case 2: ExtraTags(""); SexMenu(t); break;
				case 3: Keys("DOMDoSetOrgasmStatus", { V(t) }); break;
				case 4: AttentionMenu(t); break;
				case 5: KissMenu(t); break;
				case 6: InspectMenu(t); break;
				case 7:
					if (!In(t, "DOMActionOnDuty")) {
						Keys("DOMDoMasturbateMenu", { V(t) });
					}
					break;
				default: break;
				}
			}));
		}

		// --- the group menus (K 1987-2410) ---
		std::string JailOrderType(int a_choice) { return std::to_string(a_choice); }

		void JailMenu(RE::Actor* a, Pick a_then)  // K 7325 ShowJailMenu
		{
			Wheel w;
			for (int i = 0; const char* t : { "Standstill ", "Wait around ", "Tied-up ", "Cuffed back", "Cuffed front", "Cuffed crossed", "Cuffed crossed" }) {
				Set(w, i++, t);
			}
			(void)a;
			Show("DOMSlaveJailMessage", w, std::move(a_then));
		}

		void AllStatusMenu()  // K 1987
		{
			Wheel w;
			for (int i = 0; const char* t : { "All no orgasm ", "All free orgasm ", "All don't fight ", "All jail ", "All respectful ", "All be silent ", "All fight for me ",
					 "All task " }) {
				Set(w, i++, t);
			}
			Show("DOMGroupStatusMessage", w, [](int idx) {
				switch (idx) {
				case 0: AllOrderSlaves("NoOrgasm"); break;
				case 1: AllOrderSlaves("FreeOrgasm"); break;
				case 2:
					AllOrderSlavesAndSlavers("DontFightForMe");
					if (Toggle("menuPAH")) {
						PahCall("AllDontFightForMe", {});
					}
					break;
				case 3:
					JailMenu(nullptr, [](int j) {
						const int jmenu = j + 1;
						if (j >= 0 && jmenu > 0 && jmenu <= 6) {
							AllOrderSlaves("GoToJail", JailOrderType(jmenu));
						}
					});
					break;
				case 4: AllOrderSlaves("BeRespectful"); break;
				case 5: AllOrderSlaves("BeSilent"); break;
				case 6:
					AllOrderSlavesAndSlavers("FightForMe");
					if (Toggle("menuPAH")) {
						PahCall("AllFightForMe", {});
					}
					break;
				case 7:
					Show("DOMSlaveTaskMessage", TaskWheel(nullptr), [](int j) {
						// DoM bug, fixed: "All task" sent the cancelled menu as Work -1 and "Go to jail" as Work 7 (K 2015);
						// 0 sweeping and 1..6 the works stay Work, 7 is the jail order (stand)
						if (j == 0) {
							AllOrderSlaves("Work", "0");
						} else if (j >= 1 && j < 7) {
							AllOrderSlaves("Work", std::to_string(j));
						} else if (j == 7) {
							AllOrderSlaves("GoToJail", "1");
						}
					});
					break;
				default: break;
				}
			});
		}

		void AllOrderMenu()  // K 2058
		{
			Wheel w;
			for (int i = 0; const char* t : { "All out of bag", "All follow me ", "All stand still ", "All wait here ", "Get all bags ", "All put in bag ", "All tie up ",
					 "All pose " }) {
				Set(w, i++, t);
			}
			Show("DOMGroupOrderMessage", w, [](int idx) {
				const bool pah = Toggle("menuPAH");
				switch (idx) {
				case 0: AllOrderBags("OutBag"); break;
				case 1:
					AllOrderSlavesAndSlavers("Follow");
					if (pah) {
						PahCall("AllFollow", {});
					}
					break;
				case 2:
					AllOrderSlavesAndSlavers("StandStill");
					if (pah) {
						PahCall("AllStandstill", {});
					}
					break;
				case 3:
					AllOrderSlavesAndSlavers("WaitHere");
					if (pah) {
						PahCall("AllWaitHere", {});
					}
					break;
				case 4: AllOrderBags("GatherBag"); break;
				case 5: AllOrderSlaves("InBag"); break;
				case 6: AllTieUpMenu(false, false); break;
				case 7: AllPoseMenu(); break;
				default: break;
				}
			});
		}

		void AllThreatenMenu();
		void AllPromiseMenu();

		void AllAbuseMenu()  // K 2129
		{
			Wheel w;
			Set(w, 0, "All scold ");
			Set(w, 1, "All upkeeping ");
			Set(w, 2, "All insult ");
			Set(w, 3, "All threaten ");
			Set(w, 4, "All praise ");
			Set(w, 6, "All flatter ");
			Set(w, 7, "All promise ");
			Show("DOMGroupAbuseMessage", w, [](int idx) {
				switch (idx) {
				case 0: AllOrderSlaves("Scold"); break;
				case 1: AllUpkeepingMenu(); break;
				case 2: AllOrderSlaves("Insult"); break;
				case 3: AllThreatenMenu(); break;
				case 4: AllOrderSlavesAndSlavers("Praise"); break;
				case 6: AllOrderSlaves("Flatter"); break;
				case 7: AllPromiseMenu(); break;
				default: break;
				}
			});
		}

		void AllTrainingMenu()  // K 2189
		{
			Wheel w;
			Set(w, 0, "All clothes ");
			Set(w, 4, "All attention ");
			Set(w, 7, "All masturbate ");
			Show("DOMGroupTrainingMessage", w, [](int idx) {
				if (idx == 0) {
					AllClothesMenu();
				} else if (idx == 4) {
					AllAttentionMenu();
				} else if (idx == 7) {
					AllOrderSlaves("Masturbate");
				}
			});
		}

		Wheel AttentionWheel(bool a_all)  // K 2330 / 2413
		{
			Wheel w;
			if (a_all) {
				Set(w, 4, "All display ");
				Set(w, 5, "All hands behind head");
				Set(w, 6, "All kneel");
				Set(w, 7, "All stand ");
			} else {
				Set(w, 4, "Pose ");
				Set(w, 5, "Display ");
				Set(w, 6, "Kneel ");
				Set(w, 7, "Stand ");
			}
			return w;
		}

		void AttentionMenu(RE::Actor* a)  // K 2245
		{
			if (Fleeing(a)) {
				return;
			}
			Show("DOMSlaveAttentionMessage", AttentionWheel(false), For(a, [](RE::Actor* t, int idx) {
				if (idx == 4 || idx == 0) {
					Keys("DOMDoDisplay", { V(t) });
				} else if (idx == 5 || idx == 1) {
					Keys("DOMDoSalute", { V(t) });
				} else if (idx == 6 || idx == 2) {
					Keys("DOMDoKneel", { V(t) });
				} else if (idx == 7 || idx == 3) {
					Keys("DOMDoAttention", { V(t) });
				}
			}));
		}

		void AllAttentionMenu()  // K 2261
		{
			Show("DOMGroupAttentionMessage", AttentionWheel(true), [](int idx) {
				if (idx == 4 || idx == 0) {
					AllOrderSlaves("Display");
				} else if (idx == 5 || idx == 1) {
					AllOrderSlaves("Salute");
				} else if (idx == 6 || idx == 2) {
					AllOrderSlaves("Kneel");
				} else if (idx == 7 || idx == 3) {
					AllOrderSlaves("Attention");
				}
			});
		}

		void AllUpkeepingMenu()  // K 2274 / 2369
		{
			Wheel w;
			for (int i = 0; const char* t : { "Shower ", "Look at me ", "Turn around ", "Come here ", "Drink potion ", "Drink alcohol ", "Mark slaves ", "Brand slaves " }) {
				Set(w, i++, t);
			}
			Show("DOMGroupUpkeepingMessage", w, [](int idx) {
				switch (idx) {
				case 0: AllOrderSlaves("Shower"); break;
				case 1: AllOrderSlaves("LookAtMe"); break;
				case 2: AllOrderSlaves("TurnAround"); break;
				case 3: AllOrderSlaves("ComeHere"); break;
				case 4: AllOrderSlaves("DrinkThis", "potion"); break;
				case 5: AllOrderSlaves("DrinkThis", "alcohol"); break;
				case 6: AllOrderSlaves("MarkMe"); break;
				case 7: AllOrderSlaves("BrandMe"); break;
				default: break;
				}
			});
		}

		void AllGagAndBlindfoldMenu()  // K 8730 / 2295 ShowDoDOMMenuGagAndBlindfold
		{
			Wheel w;
			Set(w, 0, "All wear gag ");
			Set(w, 1, "All wear blindfold ");
			Set(w, 2, "All wear both ");
			Set(w, 4, "All remove gag ");
			Set(w, 5, "All remove blindfold ");
			Set(w, 6, "All remove both ");
			Show("DOMSlaveGagAndBlindfoldMessage", w, [](int idx) {
				switch (idx) {
				case 0: AllOrderSlaves("AddGag"); break;
				case 1: AllOrderSlaves("AddBlindfold"); break;
				case 2: AllOrderSlaves("AddGagAndBlindfold"); break;
				case 4: AllOrderSlaves("RemoveGag"); break;
				case 5: AllOrderSlaves("RemoveBlindfold"); break;
				case 6: AllOrderSlaves("RemoveGagAndBlindfold"); break;
				default: break;
				}
			});
		}

		// --- punishment / praise (K 2444-2775, 3877-3982) ---
		void PunishmentReasonMenu(RE::Actor* a, Pick a_then)  // K 2562 ShowDOMPunishmentMenu
		{
			g_selectPunish.fill("");
			auto* m = MindOf(a);
			int   n = m ? std::min(m->GetNumberOfNextPunishmentReasons(), 8) : 0;
			int   i = 0;
			Wheel w;
			const auto add = [&](const std::string& a_reason) {
				g_selectPunish[static_cast<std::size_t>(i)] = a_reason;
				Set(w, i, a_reason + " ");
				++i;
			};
			const auto already = [&](const std::string& r) { return std::ranges::find(g_selectPunish, r) != g_selectPunish.end(); };
			for (; i < n;) {
				add(m->GetNextPunishmentReason(i));
			}
			const int sex = m ? m->actorSex : 1;
			if (m && i < 8 && m->HasExtraPunishmentForCrying()) {
				if (const auto r = Mind::Mind::core_GetJSONPunishmentReasonNameByIndex(4, sex); !already(r)) {
					add(r);
				}
			}
			if (m && i < 8 && m->HasExtraPunishmentForAngry()) {
				if (const auto r = Mind::Mind::core_GetJSONPunishmentReasonNameByIndex(12, sex); !already(r)) {
					add(r);
				}
			}
			if (m && i < 8 && m->HasExtraPunishmentForPosture()) {
				// DoM bug, fixed: "posture correction" was added without the AlreadyInPunishmentReasons test (K 2627)
				if (const auto r = Mind::Mind::core_GetJSONPunishmentReasonNameByIndex(8, sex); !already(r)) {
					add(r);
				}
			}
			if (m && i <= 0) {
				if (const int k = m->HasExtraPunishmentForBad(); k >= 0) {
					add(Mind::Mind::core_GetJSONPunishmentReasonNameByIndex(k, sex));
				}
			}
			if (i == 1) {
				a_then(0);
				return;
			}
			if (i == 0) {
				a_then(-1);
				return;
			}
			Show(nullptr, w, std::move(a_then), Mode::WheelOnly);
		}

		void PraiseReasonMenu(RE::Actor* a, Pick a_then)  // K 2699 ShowDOMPraiseMenu
		{
			g_selectPraise.fill("");
			auto* m = MindOf(a);
			int   n = m ? std::min(m->GetNumberOfNextPraiseReasons(), 8) : 0;
			int   i = 0;
			Wheel w;
			const auto add = [&](const std::string& a_reason) {
				g_selectPraise[static_cast<std::size_t>(i)] = a_reason;
				Set(w, i, a_reason + " ");
				++i;
			};
			for (; i < n;) {
				add(m->GetNextPraiseReason(i));
			}
			const int sex = m ? m->actorSex : 1;
			if (m && i < 8 && m->HasExtraPraiseForCrying()) {
				if (const auto r = Mind::Mind::core_GetJSONPraisingReasonNameByIndex(4, sex); std::ranges::find(g_selectPraise, r) == g_selectPraise.end()) {
					add(r);
				}
			}
			if (m && i <= 0) {
				if (const int k = m->HasExtraPraiseForGood(); k >= 0) {
					add(Mind::Mind::core_GetJSONPraisingReasonNameByIndex(k, sex));
				}
			}
			if (i == 1) {
				a_then(0);
				return;
			}
			if (i == 0) {
				a_then(-1);
				return;
			}
			Show(nullptr, w, std::move(a_then), Mode::WheelOnly);
		}

		std::string TypeName(bool a_punish, int a_index)  // DOMCore.GetJSONPunishmentTypeNameByIndex / GetJSONPraisingTypeNameByIndex
		{
			const auto types = Interactions::JsonTypes(a_punish);
			if (a_index >= 0 && a_index < static_cast<int>(types.size())) {
				return types[static_cast<std::size_t>(a_index)].name;
			}
			return types.empty() ? std::string() : types.front().name;
		}

		void TypeMenu(bool a_punish, bool a_slot, Pick a_then, int a_from = 0)  // K 2444 / 2475 / 2501
		{
			const auto types = Interactions::JsonTypes(a_punish);
			const int  n = static_cast<int>(types.size());
			if (n <= 1) {
				a_then(0);
				return;
			}
			Wheel w;
			if (a_from > 0) {  // ShowDOMPraiseKissMenu: the praise types after the seventh
				for (int i = 0; i + a_from < n && i < 8; ++i) {
					Set(w, i, types[static_cast<std::size_t>(i + a_from)].name);
				}
			} else {
				const int last = a_punish ? 8 : 7;
				for (int i = 0; i < n && i < last; ++i) {
					const auto& name = types[static_cast<std::size_t>(i)].name;
					if (a_slot || name != (a_punish ? "pain" : "tell")) {
						Set(w, i, name);
					}
				}
				if (!a_punish) {
					Set(w, 7, "Kiss ");
				}
			}
			Show(a_punish ? "DOMSlavePunishMessage" : "DOMSlavePraiseMessage", w, std::move(a_then));
		}

		void PunishingMenu(RE::Actor* a)  // K 3877 DOMDoPunishingMenu
		{
			if (!a || Fleeing(a)) {
				return;
			}
			const bool slot = HasAlias(a);
			const auto id = a->GetFormID();
			const auto withReason = [id, slot](const std::string& a_reason) {
				const auto run = [id, a_reason](const std::string& a_type) {
					if (auto* t = ActorById(id)) {
						Interact("Interact_Punish", { V(t), VNone(), V(Player()), VNone(), VS(a_reason), VS(a_type) });
					}
				};
				if (Toggle("WheelUsesDefaultPunishmentType")) {
					run(Settings::Text("DefaultWheelPunishmentType"));
					return;
				}
				TypeMenu(true, slot, [run](int i) {
					if (i >= 0) {
						run(TypeName(true, i));
					}
				});
			};
			if (!slot) {
				withReason("");
				return;
			}
			PunishmentReasonMenu(a, [withReason](int i) {
				std::string reason = i >= 0 && i < 8 ? g_selectPunish[static_cast<std::size_t>(i)] : "";
				if (i >= 0 && reason.empty()) {
					logger::info("keys: WARNING: Wheel menu returned invalid punishment reason");
				}
				withReason(reason);
			});
		}

		void PraiseReasonThen(RE::Actor* a, std::function<void(RE::Actor*, const std::string&)> a_fn)
		{
			if (!HasAlias(a)) {
				a_fn(a, "");
				return;
			}
			const auto id = a->GetFormID();
			PraiseReasonMenu(a, [id, a_fn](int i) {
				std::string reason = i >= 0 && i < 8 ? g_selectPraise[static_cast<std::size_t>(i)] : "";
				if (i >= 0 && reason.empty()) {
					logger::info("keys: WARNING: Wheel menu returned invalid praise reason");
				}
				if (auto* t = ActorById(id)) {
					a_fn(t, reason);
				}
			});
		}

		void PraisingMenu(RE::Actor* a)  // K 3915 DOMDoPraisingMenu
		{
			if (!a || Fleeing(a)) {
				return;
			}
			const bool slot = HasAlias(a);
			PraiseReasonThen(a, [slot](RE::Actor* t, const std::string& a_reason) {
				const auto id = t->GetFormID();
				const auto run = [id, a_reason](const std::string& a_type) {
					if (auto* x = ActorById(id)) {
						Interact("Interact_Praise", { V(x), VNone(), V(Player()), VNone(), VS(a_reason), VS(a_type) });
					}
				};
				if (ActorAlias::SceneBusy(t)) {  // K 3937: DOMAnimatingFaction or a SexLab / OStim scene
					run("tell");
				} else if (!Toggle("WheelUsesDefaultPraiseType")) {
					TypeMenu(false, slot, [run](int i) {
						if (i < 0) {
							return;
						}
						if (i == 7) {
							TypeMenu(false, true, [run, i](int j) { run(TypeName(false, i + std::max(j, 0))); }, 7);
						} else {
							run(TypeName(false, i));
						}
					});
				} else {
					run(Settings::Text("DefaultWheelPraiseType"));
				}
			});
		}

		std::string ThreatenReason(int a_index, int a_sex)  // K 2777 GetThreatenReasonByIndex
		{
			static constexpr int reasons[] = { 25, 12, 13, 4, 14, 15, 19, 2 };
			return a_index >= 0 && a_index < 8 ? Mind::Mind::core_GetJSONPunishmentReasonNameByIndex(reasons[a_index], a_sex) : std::string();
		}

		void ThreatenWheel(int a_sex, Pick a_then)  // K 2798 ShowDOMDoThreatenMenu
		{
			Wheel w;
			for (int i = 0; i < 8; ++i) {
				Set(w, i, ThreatenReason(i, a_sex));
			}
			Show("DOMSlaveThreatMessage", w, std::move(a_then));
		}

		void ThreatenMenu(RE::Actor* a)  // K 5594
		{
			if (!a || !HasAlias(a)) {
				return;
			}
			const int sex = Sex(a);
			ThreatenWheel(sex, For(a, [sex](RE::Actor* t, int idx) {
				if (const auto reason = ThreatenReason(idx, sex); !reason.empty()) {
					if (Registry::IsCaptive(t)) {
						Interactions::Threaten(t, Player(), reason);
					} else {
						ActorCall(t, "StartThreatening", { V(Player()), VS(reason) });
					}
				}
			}));
		}

		void AllThreatenMenu()  // K 5609
		{
			ThreatenWheel(1, [](int idx) {
				if (const auto reason = ThreatenReason(idx, 1); !reason.empty()) {
					AllOrderSlaves("Threaten", reason);
				}
			});
		}

		void PromiseWheel(RE::Actor* a, Pick a_then)  // K 5661 ShowDOMDoPromiseMenu (the message answers + 1)
		{
			Wheel w;
			if (!a || IsDOMSlave(a)) {
				Set(w, 1, "Pain ");
				Set(w, 3, "Sacrifice ");
				Set(w, 5, "Freedom ");
				Set(w, 6, "Be gentle ");
			}
			Set(w, 2, "Rapture ");
			Set(w, 4, "Money ");
			Show("DOMSlavePromiseMessage", w, std::move(a_then), Mode::Menu, 1);
		}

		const char* PromiseOath(int a_index)
		{
			switch (a_index) {
			case 1: return "pain";
			case 2: return "rapture";
			case 3: return "to be sacrificed";
			case 4: return "money";
			case 5: return "freedom";
			case 6: return "to be gentle";
			default: return nullptr;
			}
		}

		void PromiseMenu(RE::Actor* a)  // K 5617
		{
			if (!a || !HasAlias(a)) {
				return;
			}
			PromiseWheel(a, For(a, [](RE::Actor* t, int idx) {
				const char* oath = PromiseOath(idx);
				auto*       m = MindOf(t);
				const bool  slave = m ? m->is_slave() : IsDOMSlave(t);
				if (!oath || ((idx == 1 || idx == 3 || idx == 5 || idx == 6) && !slave)) {
					return;
				}
				if (Registry::IsCaptive(t)) {
					Interactions::Promise(t, Player(), oath);
				} else {
					ActorCall(t, "StartPromising", { V(Player()), VS(oath) });
				}
			}));
		}

		void AllPromiseMenu()  // K 5644
		{
			PromiseWheel(nullptr, [](int idx) {
				if (const char* oath = PromiseOath(idx)) {
					AllOrderSlaves("Promise", oath);
				}
			});
		}

		void ComfortMenu(RE::Actor* a)  // K 5699 / 5726
		{
			if (!a) {
				return;
			}
			if (!HasAlias(a)) {
				Hug(a);
				return;
			}
			const bool slaver = IsDOMSlaver(a);
			Wheel      w;
			Set(w, 0, "Care ");
			Set(w, 1, "Guilt ");
			if (HasFramework()) {
				Set(w, 2, "Sex ");
			}
			if (!slaver) {
				if (HasFramework()) {
					Set(w, 3, "Rape ");
				}
				Set(w, 4, "Punish ");
				Set(w, 5, "Threaten ");
				Set(w, 6, "Insult ");
			}
			Show(slaver ? "DOMSlaverComfortMessage" : "DOMSlaveComfortMessage", w, For(a, [](RE::Actor* t, int idx) {
				static constexpr const char* types[] = { "care", "guilt", "sex", "rape", "pain", "threat", "insult" };
				if (idx < 0 || idx > 6) {
					return;
				}
				if (Registry::IsCaptive(t)) {
					Interactions::Comfort(t, Player(), types[idx]);
				} else {
					ActorCall(t, "StartComfortingWith", { V(Player()), VS(types[idx]) });
				}
			}));
		}

		void FlatterMenu(RE::Actor* a)  // K 5820 / 5849
		{
			if (!a) {
				return;
			}
			Wheel w;
			Set(w, 0, "Sexy talk ");
			Set(w, 1, "Dirty talk ");
			Set(w, 6, "Friendly talk ");
			Set(w, 7, "Romance ");
			Show("DOMSlaveFlatterMessage", w, For(a, [](RE::Actor* t, int idx) {
				const char* type = idx == 0 ? "sexy" : idx == 1 ? "dirty" : (idx == 6 || idx == 2) ? "praise" : (idx == 7 || idx == 3) ? "romance" : nullptr;
				if (!type) {
					return;
				}
				if (Registry::IsCaptive(t)) {
					Interactions::Flatter(t, Player(), type);
				} else if (HasAlias(t)) {
					ActorCall(t, "StartFlatteringWith", { V(Player()), VS(type) });
				} else {
					Keys("DOMDoFlatter", { V(t), VS(type) });  // the stranger branch (Interactions)
				}
			}));
		}

		void InsultMenu(RE::Actor* a)  // K 5881 / 5918 (the message answers + 1)
		{
			if (!a) {
				return;
			}
			Wheel w;
			for (int i = 1; const char* t : { "dominate ", "Useless ", "Degrade ", "Demean ", "Disgrace ", "Worthless " }) {
				Set(w, i++, t);
			}
			Show("DOMSlaveInsultMessage", w, For(a, [](RE::Actor* t, int idx) {
				static constexpr const char* types[] = { nullptr, "dominating", "useless", "degrading", "demeaning", "disgrace", "worthless" };
				if (idx < 1 || idx > 6) {
					return;
				}
				if (Registry::IsCaptive(t)) {
					Interactions::Insult(t, Player(), types[idx]);
				} else if (HasAlias(t)) {
					ActorCall(t, "StartInsultingWith", { V(Player()), VS(types[idx]) });
				} else {
					Keys("DOMDoInsult", { V(t), VS(types[idx]) });
				}
			}), Mode::Menu, 1);
		}

		// --- K 2825-2994: poses, inspection, masturbation ---
		Wheel PoseWheel(bool a_sexy)
		{
			Wheel w;
			const std::initializer_list<const char*> plain{ "Chair ", "Light ", "Flowers ", "Drinks ", "Cute ", "Dance ", "Music ", "Others " };
			const std::initializer_list<const char*> sexy{ "Submissive ", "Ass ", "Breasts ", "Pussy ", "Cute ", "Dance ", "Music ", "Others " };
			for (int i = 0; const char* t : a_sexy ? sexy : plain) {
				Set(w, i++, t);
			}
			return w;
		}

		void InspectMenu(RE::Actor* a)  // K 5804 / 2934
		{
			if (!a) {
				return;
			}
			Wheel w;
			Set(w, 0, "Front ");
			Set(w, 1, "Back ");
			Set(w, 2, "Floor ");
			Set(w, 5, "Display ");
			Show("DOMSlaveInspectMessage", w, For(a, [](RE::Actor* t, int idx) {
				if (idx == 0) {
					Grab(t, "Front");
				} else if (idx == 1) {
					Grab(t, "Back");
				} else if (idx == 2) {
					Grab(t, "Floor");
				} else if (idx == 5 || idx == 3) {
					Keys("DOMDoDisplay", { V(t) });
				}
			}));
		}

		void MasturbateWheel(RE::Actor* a)  // K 2966 ShowDOMMasturbateMenu, as DOMDoMasturbateMenu (5779) uses it
		{
			Wheel w;
			Set(w, 0, "Standing ");
			Set(w, 1, "Kneeling ");
			Set(w, 2, "Laying ");
			Show("DOMSlaveMasturbateMessage", w, For(a, [](RE::Actor* t, int idx) {
				static constexpr const char* types[] = { "stand", "kneel", "lay" };
				if (idx >= 0 && idx <= 2) {
					Keys("DOMDoMasturbate", { V(t), VS(types[idx]) });
				}
			}));
		}

		// --- K 6180 DOMDoClothesMenu / 2996 ---
		void ClothesMenu(RE::Actor* a)
		{
			if (!a || Fleeing(a)) {
				return;
			}
			if (Registry::IsCaptive(a) && Clothes::Busy(a)) {
				Hud(Name(a) + "'s inventory is busy");
				return;
			}
			const bool weapons = In(a, "DOMShouldHoldWeapons");
			const bool armor = In(a, "DOMShouldWearArmor");
			const bool clothes = !In(a, "DOMShouldBeNaked");
			const bool naked = In(a, "DOMIsNaked");
			auto*      m = MindOf(a);
			Wheel      w;
			if (!naked) {
				if (m && m->is_slave()) {
					Set(w, 0, "Rip-off ");
					Set(w, 1, "Rip-off everything ");
				}
				if (Restrained(a)) {
					Set(w, 2, "Restrained... ", false);
					Set(w, 3, "Restrained... ", false);
				} else {
					Set(w, 2, "Order to strip ");
					Set(w, 3, "Strip entirely ");
				}
			}
			Set(w, 4, clothes ? "Be naked " : "Wear clothes ");
			Set(w, 5, "Get Equipped ");
			Set(w, 6, weapons ? "No weapons " : "Hold weapons ");
			Set(w, 7, armor ? "No armor " : (clothes ? "Wear armor " : "Use shield "));
			Show("DOMSlaveClothesMessage", w, For(a, [](RE::Actor* t, int idx) {
				switch (idx) {
				case 0: Undress(t, false); break;
				case 1: Undress(t, true); break;
				case 2: Strip(t, false); break;
				case 3: Strip(t, true); break;
				case 4: BeNaked(t); break;
				case 5: WearAll(t); break;
				case 6: HoldWeapons(t); break;
				case 7: WearArmor(t); break;
				default: break;
				}
			}));
		}

		void AllClothesMenu()  // K 6212 / 3079
		{
			Wheel w;
			for (int i = 0; const char* t : { "Re-equip inventory ", "Always be naked", "Order to strip ", "Strip entirely ", "Wear clothes", "Wear all ", "No weapons",
					 "No armor" }) {
				Set(w, i++, t);
			}
			Show("DOMGroupClothesMessage", w, [](int idx) {
				switch (idx) {
				case 0: AllOrderSlavesAndSlavers("EquipInventoryForced", "", false); break;  // do not animate
				case 1: AllOrderSlaves("BeNaked"); break;
				case 2: AllOrderSlaves("Strip"); break;
				case 3: AllOrderSlaves("StripAll"); break;
				case 4: AllOrderSlaves("DontBeNaked"); break;
				case 5: AllOrderSlaves("WearAll"); break;
				case 6: AllOrderSlaves("StripWeapons"); break;
				case 7: AllOrderSlaves("StripArmor"); break;
				default: break;
				}
			});
		}

		// --- K 3119 ShowDOMSexMenu, 5331 DOMDoRapeMenu, 5401 DOMDoSexMenu, 5111-5329 the kinky menus ---
		Wheel SexWheel(RE::Actor* a, bool a_aggro)
		{
			Wheel w;
			Set(w, 0, "Vaginal ");
			Set(w, 1, "Oral ");
			Set(w, 2, "Anal ");
			Set(w, 3, "Kinky ");
			if (In(a, "DOMActorFaction")) {
				Set(w, 4, a_aggro ? "Rape slave " : "Sex with ");
				Set(w, 5, "Player 3some ");
				Set(w, 6, "Threesome ");
				Set(w, 7, "Player 4some ");
			}
			return w;
		}

		std::string AddTag(const std::string& a_tags, const std::string& a_tag) { return a_tags.empty() ? a_tag : a_tags + "," + a_tag; }  // DOM_Util.AddTag
		std::string WithKinks(const std::string& a_act) { return a_act.empty() ? g_extraTags : AddTag(g_extraTags, a_act); }  // the act + the kinky tags

		// The kinky tags. DoM bug, fixed: each kink was a list of synonyms ("Doggy,Doggystyle", "Handjob,Hands",
		// "Rough,Forced,Aggressive"...), but SexLab requires every tag given, so a kink only matched animations
		// carrying all its synonyms ("Hands" is on none). One tag per kink now - the one most animation packs use.
		// Port bug, fixed: the chosen tags were kept (g_extraTags, DOMSexlab.DefaultSexlabExtraTags) but never reached
		// the scene; the sex and rape wheels now add them to the act (WithKinks).
		std::string KnownKinkTags(RE::Actor* a)  // K 5207 FillKnownKinkTags
		{
			auto* m = MindOf(a);
			if (!m || m->GetNumberOfKnownKinks() <= 0) {
				return "";
			}
			std::string tags;
			static constexpr std::pair<int, const char*> kinks[] = { { 53, "Doggy" }, { 52, "Cowgirl" }, { 54, "Standing" }, { 51, "Holding" }, { 32, "Rough" },
				{ 33, "Bound" }, { 40, "Handjob" }, { 42, "Boobjob" }, { 44, "Creampie" }, { 45, "Facial" }, { 46, "CumInMouth" }, { 41, "Footjob" }, { 49, "Fisting" } };
			for (const auto& [kink, tag] : kinks) {
				if (m->HasKnownKink(kink)) {
					tags = AddTag(tags, tag);
				}
			}
			return tags;
		}

		void KinkyJobsMenu(RE::Actor* a_alias, bool a_aggro);

		void KinkyMenu(RE::Actor* a_alias, bool a_aggro)  // K 5262 / 5111 (a_alias: the actor of the DOM_Actor)
		{
			if (!a_alias) {
				return;
			}
			Wheel w;
			Set(w, 0, "Doggy ");
			Set(w, 1, Sex(a_alias) == 1 ? "Cowgirl " : "Cowboy ");
			Set(w, 2, "Standing ");
			Set(w, 3, "Holding ");
			Set(w, 4, "Rough ");
			Set(w, 5, "Bound ");
			Set(w, 6, "Done ");
			Set(w, 7, "More ");
			Show("DOMSlaveKinkyMessage", w, For(a_alias, [a_aggro](RE::Actor* t, int idx) {
				static constexpr const char* tags[] = { "Doggy", "Cowgirl", "Standing", "Holding", "Rough", "Bound" };  // one tag per kink: see KnownKinkTags
				if (idx >= 0 && idx < 6) {
					ExtraTags(AddTag(g_extraTags, tags[idx]));
					Hud("Kink tags=" + g_extraTags);
					KinkyMenu(t, a_aggro);
				} else if (idx == 6) {
					if (g_extraTags.empty()) {
						ExtraTags(KnownKinkTags(t));
						Hud(g_extraTags.empty() ? std::string("No known sex kinks") : "Kink tags=" + g_extraTags);
					}
					// the player's own DOM_Actor stands for "no slave" (DOMPlayerAlias.actor_alias): the scene is the
					// player's, with the target of the menu that opened the kinky one
					a_aggro ? RapeMenu(t) : SexMenu(t);
				} else if (idx == 7) {
					KinkyJobsMenu(t, a_aggro);
				}
			}));
		}

		void KinkyJobsMenu(RE::Actor* a_alias, bool a_aggro)  // K 5303 / 5162
		{
			if (!a_alias) {
				return;
			}
			Wheel w;
			for (int i = 0; const char* t : { "Handjob ", "Boobjob ", "Creampie ", "Facial ", "In Mouth ", "Footjob ", "Fisting ", "Back " }) {
				Set(w, i++, t);
			}
			Show("DOMSlaveKinkyMessage", w, For(a_alias, [a_aggro](RE::Actor* t, int idx) {
				static constexpr const char* tags[] = { "Handjob", "Boobjob", "Creampie", "Facial", "CumInMouth", "Footjob", "Fisting" };
				if (idx >= 0 && idx < 7) {
					ExtraTags(AddTag(g_extraTags, tags[idx]));
					Hud("Kink tags=" + g_extraTags);
					KinkyJobsMenu(t, a_aggro);
				} else if (idx == 7) {
					KinkyMenu(t, a_aggro);
				}
			}));
		}

		// sl_alias.StartSex*(...) with the selected DOM_Actor(s): the slot scripts of the chosen actors
		void SexWithSelected(RE::Actor* a_self, const char* a_fn, std::vector<RE::Actor*> a_partners, Vars a_tail)
		{
			Vars args;
			for (auto* p : a_partners) {
				args.push_back(VO(ActorScript(p)));
			}
			for (auto& v : a_tail) {
				args.push_back(std::move(v));
			}
			ActorCall(a_self, a_fn, std::move(args));
		}

		// the "with other slaves" options 4..7 of the sex and rape menus (K 5350-5393 / 5419-5463)
		void SexWithOthers(RE::Actor* a, int a_choice, bool a_aggro)
		{
			const auto        id = a->GetFormID();
			const std::string kinks = g_extraTags;  // the kinky choices, as the slave selection answers later
			ExtraTags("");
			if (a_choice == 4) {
				SlaveSelect(a, a, [id, a_aggro, kinks](int i) {
					auto* t = ActorById(id);
					auto* s = SelectedAt(i);
					if (!t || !s) {
						return;
					}
					if (a_aggro) {
						SexWithSelected(t, "StartPunishmentOn", { s }, { VS(""), VS("rape"), VS(kinks) });
					} else {
						SexWithSelected(t, "StartSexOnActor", { s }, { VS(kinks), VB(false) });
					}
				});
			} else if (a_choice == 5) {
				SlaveSelect(a, a, [id, a_aggro, kinks](int i) {
					auto* t = ActorById(id);
					if (auto* s = SelectedAt(i); t && s) {
						SexWithSelected(t, "StartSexOnActor3AAP", { s }, { VS(kinks), VB(a_aggro) });
					}
				});
			} else if (a_choice == 6 || a_choice == 7) {
				const char* fn = a_choice == 6 ? "StartSexOnActor3AAA" : "StartSexOnActor4AAAP";
				SlaveSelect(a, a, [id, a_aggro, fn, kinks](int i) {
					auto* t = ActorById(id);
					auto* s1 = SelectedAt(i);
					if (!t || !s1) {
						return;
					}
					const auto id1 = s1->GetFormID();
					SlaveSelect(t, t, [id, id1, a_aggro, fn, kinks](int j) {
						auto* t2 = ActorById(id);
						auto* x1 = ActorById(id1);
						if (auto* x2 = SelectedAt(j); t2 && x1 && x2) {
							SexWithSelected(t2, fn, { x1, x2 }, { VS(kinks), VB(a_aggro) });
						}
					}, { s1 });
				});
			}
		}

		void RapeMenu(RE::Actor* a)  // K 5331
		{
			if (!a) {
				return;
			}
			Show("DOMSlaveSexMessage", SexWheel(a, true), For(a, [](RE::Actor* t, int idx) {
				static constexpr const char* tags[] = { "Vaginal", "Oral", "Anal" };
				if (idx >= 0 && idx <= 2) {
					const std::string tag = WithKinks(tags[idx]);
					ExtraTags("");  // used: the next wheel starts without them
					Interact("Interact_PunishWithTag", { V(t), VO(ActorScript(t)), V(Player()), VNone(), VS(""), VS("rape"), VS(tag) });
				} else if (idx == 3) {
					KinkyMenu(t, true);
				} else if (idx >= 4 && HasAlias(t)) {
					SexWithOthers(t, idx, true);
				}
			}));
		}

		void SexMenu(RE::Actor* a)  // K 5401
		{
			if (!a) {
				return;
			}
			Show("DOMSlaveSexMessage", SexWheel(a, false), For(a, [](RE::Actor* t, int idx) {
				static constexpr const char* tags[] = { "Vaginal", "Oral", "Anal" };
				if (idx >= 0 && idx <= 2) {
					const std::string tag = WithKinks(tags[idx]);
					ExtraTags("");  // used: the next wheel starts without them
					// K 5408-5412 (reason = "" is Papyrus's default; a call from native code must pass all 7 arguments, the VM
					// fills no defaults - with 6 the call failed and no scene started, owner 19.12)
					Interact("Interact_Sex", { V(t), VO(ActorScript(t)), V(Player()), VNone(), VS(tag), VB(false), VS("") });
				} else if (idx == 3) {
					KinkyMenu(t, false);
				} else if (idx >= 4 && HasAlias(t)) {  // DoM bug, fixed: 4..7 called slot functions on a None alias (K 5420)
					SexWithOthers(t, idx, false);
				}
			}));
		}

		// --- K 3171 / 3984 DOMDoNPCMenu ---
		void Recruit(RE::Actor* a);
		void RansomManage(RE::Actor* a);
		void Dismiss(RE::Actor* a);

		void NPCMenu(RE::Actor* a)
		{
			if (!a || Fleeing(a)) {
				return;
			}
			auto* base = a->GetActorBase();
			if (!(base && base->IsUnique()) && !In(a, "DOMTrainSubmission") && !IsDOMSlave(a)) {
				return;  // K 3990: a generic NPC that DoM never trained
			}
			const bool slaver = IsDOMSlaver(a);
			Wheel      w;
			Set(w, 0, "Personality ");
			Set(w, 1, "Feelings ");
			Set(w, 2, "Mood ");
			Set(w, 3, "Status ");
			if (HasAlias(a)) {
				Set(w, 4, "Open Inventory ");
				auto* m = Mind::Find(a);
				Set(w, 5, "Praise ", m && m->GetNumberOfNextPraiseReasons() > 0);
				Set(w, 6, In(a, "DOMTobeComfortedFaction") ? "Comfort " : "Flatter");
				Set(w, 7, "Dismiss slaver ");
			} else {
				Set(w, 4, "Open Inventory ", RelationshipToPlayer(a) >= 4 || IsFollower(a) || IsASlave(a));
				Set(w, 5, "Ransom slave ", IsFamilyTmp(a));
				if (!a->IsChild()) {
					Set(w, 6, "Abduction ");
					if (In(a, "DOMPotentialSlaverFaction")) {
						Set(w, 7, "Recruit slaver ");
					}
				}
			}
			Show(slaver ? "DOMSlaverStatusMessage" : "DOMNPCStatusMessage", w, For(a, [](RE::Actor* t, int idx) {
				switch (idx) {
				case 0: Diary::ShowTraits(t); break;    // DOMCore.NPCWheelTraits
				case 1: Diary::ShowFeelings(t); break;  // DOMCore.NPCWheelFeelings
				case 2: Keys("DOMDOMood", { V(t) }); break;
				case 3: Keys("DOMDoStatus", { V(t) }); break;
				case 4: Keys("DOMDoOpenInventory", { V(t) }); break;
				default: break;
				}
				if (t->IsChild()) {
					return;
				}
				if (IsDOMSlaver(t)) {
					if (idx == 5) {
						Keys("DOMDoPraisingTell", { V(t) });
					} else if (idx == 6) {
						In(t, "DOMTobeComfortedFaction") ? ComfortMenu(t) : FlatterMenu(t);
					} else if (idx == 7) {
						Dismiss(t);
					}
				} else if (idx == 5) {
					RansomManage(t);
				} else if (idx == 6) {
					Keys("DOMActorAbduction", { V(t) });
				} else if (idx == 7) {
					Recruit(t);
				}
			}));
		}

		// --- K 3257 / 4046 DOMDoNPCSlaveMenu: an NPC with the player's slaves ---
		void NPCSexWithSlaves(RE::Actor* a_npc, int a_choice)
		{
			const auto npc = a_npc->GetFormID();
			NPCSlaveSelect(a_npc, [npc, a_choice](int i) {
				auto* n = ActorById(npc);
				auto* s1 = SelectedAt(i);
				if (!n || !s1) {
					return;
				}
				// DOMGenerator.IsWillingToHaveSexWith (the other agent's DOM_Generator) decides; its answer arrives later
				const auto id1 = s1->GetFormID();
				const auto then = [npc, id1, a_choice](int a_accept, RE::Actor* a_s2, RE::Actor* a_s3) {
					auto* n2 = ActorById(npc);
					auto* x1 = ActorById(id1);
					if (!n2 || !x1 || a_accept < 1) {
						return;
					}
					const bool full = a_accept >= 2;
					switch (a_choice) {
					case 0: Interact("Interact_Sex", { V(x1), VO(ActorScript(x1)), V(n2), VNone(), VS(full ? "" : "Missionary"), VB(true), VS("") }); break;
					case 1: Interact("Interact_Sex", { V(x1), VO(ActorScript(x1)), V(n2), VNone(), VS(""), VB(full), VS("") }); break;
					case 2: ActorCall(x1, "StartSexWith3ANP", { V(n2), VS(""), VB(full) }); break;
					case 3: SexWithSelected(x1, "StartSexWith3AAN", { a_s2 }, { V(n2), VS(""), VB(full) }); break;
					case 4: SexWithSelected(x1, "StartSexWith4AANP", { a_s2 }, { V(n2), VS(""), VB(full) }); break;
					case 5: SexWithSelected(x1, "StartSexWith4AAAN", { a_s2, a_s3 }, { V(n2), VS(""), VB(full) }); break;
					default: break;
					}
				};
				const auto ask = [npc, id1, then](RE::Actor* a_s2, RE::Actor* a_s3) {
					auto*      n2 = ActorById(npc);
					auto*      x1 = ActorById(id1);
					const auto s2 = IdOf(a_s2), s3 = IdOf(a_s3);
					if (!n2 || !x1) {
						return;
					}
					Script("DOM_Generator", "IsWillingToHaveSexWith", { V(n2), VO(ActorScript(x1)) }, Vm::OnResult([then, s2, s3](Var a_result) {
						const int accept = a_result.IsInt() ? a_result.GetSInt() : 0;
						SKSE::GetTaskInterface()->AddTask([then, accept, s2, s3] { then(accept, ActorById(s2), ActorById(s3)); });
					}));
				};
				if (a_choice <= 2) {
					ask(nullptr, nullptr);
					return;
				}
				NPCSlaveSelect(n, [npc, id1, a_choice, ask](int j) {
					auto* n2 = ActorById(npc);
					auto* x1 = ActorById(id1);
					auto* s2 = SelectedAt(j);
					if (!n2 || !x1 || !s2) {
						return;
					}
					if (a_choice != 5) {
						ask(s2, nullptr);
						return;
					}
					const auto id2 = s2->GetFormID();
					NPCSlaveSelect(n2, [id2, ask](int k) {
						if (auto* s3 = SelectedAt(k)) {
							ask(ActorById(id2), s3);
						}
					}, { x1, s2 });
				}, { s1 });
			});
		}

		void NPCSlaveMenu(RE::Actor* a)
		{
			if (!a || a->IsChild()) {
				return;
			}
			Wheel w;
			if (HasFramework()) {
				for (int i = 0; const char* t : { "Rape slave ", "Sex with ", "Player 3some", "Threesome ", "Player 4some", "Foursome " }) {
					Set(w, i++, t);
				}
			}
			// Deviation (owner, 09.12): DoM offered to strip / re-dress any NPC here; only a slave is stripped or dressed
			const bool slave = IsASlave(a);
			if (slave) {
				Set(w, 6, "Re-equip inventory ");
				Set(w, 7, "Equip no clothes ");
			}
			Show("DOMNPCSexMessage", w, For(a, [](RE::Actor* t, int idx) {
				if (idx >= 0 && idx <= 5) {
					NPCSexWithSlaves(t, idx);
				} else if (idx == 6 && IsASlave(t)) {
					Keys("DOMDoNPCDressUp", { V(t) });
				} else if (idx == 7 && IsASlave(t)) {
					Keys("DOMDoNPCUnDress", { V(t) });
				}
			}));
		}

		// --- K 3332 / 6235 kiss, K 5954-6178 upkeeping, bathing, drinks ---
		void KissMenu(RE::Actor* a)
		{
			if (!a) {
				return;
			}
			Wheel w;
			for (int i = 0; const char* t : { "Short Kiss", "Loving kiss ", "Long kiss ", "Forced kiss ", "Dominant kiss ", "Side kiss " }) {
				Set(w, i++, t);
			}
			auto* player = Player();
			if (player && player->HasKeywordString("Vampire")) {  // DOMCore.IsVampire(PlayerRef)
				Set(w, 6, "Vampire ");
			}
			Show("DOMSlaveKissMessage", w, For(a, [](RE::Actor* t, int idx) {
				static constexpr const char* types[] = { "Short", "Love", "Long", "Forced", "Dominant", "Side" };
				if (idx >= 0 && idx <= 5) {
					Kiss(t, types[idx]);
				} else if (idx == 6) {
					VampireKiss(t);
				}
			}));
		}

		void BathingMenu(RE::Actor* a)  // K 5954 ShowDOMBathingMenu, as DOMDoUpkeeping uses it
		{
			if (!a) {
				return;
			}
			Wheel w;
			if (IsDOMSlave(a)) {
				Set(w, 0, "Bathing ");
			}
			auto* m = MindOf(a);
			Set(w, 1, std::string("Bath ") + (m && m->is_slave() ? "slave " : "actor "));
			Set(w, 2, "Bath " + Mind::Mind::player_GetPlayerTitle() + " ");
			Show("DOMSlaveBathingMessage", w, For(a, [](RE::Actor* t, int idx) {
				if (idx == 0) {
					Keys("DOMDoNPCShower", { V(t) });
				} else if (idx == 1) {
					Interact("Interact_BathActor", { V(t), VNone(), V(Player()), VNone() });
				} else if (idx == 2) {
					Interact("Interact_BathClient", { V(t), VNone(), V(Player()), VNone() });
				}
			}));
		}

		int SkoomaCount()
		{
			auto* player = Player();
			if (!player) {
				return 0;
			}
			int        n = 0;
			const auto counts = player->GetInventoryCounts();
			for (const char* prop : { "Skooma", "WindhelmDoubleDistilledSkooma", "FreeformAngasMillKordirsSkooma", "TGTQ02BalmoraBlue", "DLC1RedwaterDenSkooma",
					 "dunSleepingTreeCampSap" }) {
				auto* form = Forms::PropAs<RE::TESBoundObject>("DOM_Core", prop);
				if (const auto it = form ? counts.find(form) : counts.end(); it != counts.end()) {
					n += it->second;
				}
			}
			return n;
		}

		int PlayerCount(const char* a_prop)
		{
			auto*      player = Player();
			auto*      form = Forms::PropAs<RE::TESBoundObject>("DOM_Core", a_prop);
			const auto counts = player && form ? player->GetInventoryCounts() : decltype(player->GetInventoryCounts()){};
			const auto it = form ? counts.find(form) : counts.end();
			return it != counts.end() ? it->second : 0;
		}

		void DrinkMenu(RE::Actor* a)  // K 6160 / 6100 (the message answers + 3)
		{
			if (!a) {
				return;
			}
			Wheel w;
			Set(w, 2, "Skooma ", SkoomaCount() > 0);
			Set(w, 3, "Drink alcohol ");
			Set(w, 4, "Love Potion ", PlayerCount("DOMLovePotion") > 0);
			Set(w, 5, "Lust Potion ", PlayerCount("DOMLustPotion") > 0);
			Set(w, 6, "Lash Potion ", PlayerCount("DOMPainPotion") > 0);
			Set(w, 7, "Mind-breaking Potion ", PlayerCount("DOMBrokenPotion") > 0);
			Show("DOMSlavePotionMessage", w, For(a, [](RE::Actor* t, int idx) {
				static constexpr const char* types[] = { nullptr, nullptr, "narcotic", "alcohol", "love", "lust", "lash", "mind" };
				if (idx >= 2 && idx <= 7) {
					Drink(t, types[idx]);
				}
			}), Mode::Menu, 3);
		}

		void FollowTarget(RE::Actor* a)  // K 7654 DOMDoFollowTarget (the selection of the other slave)
		{
			if (!a || Fleeing(a) || !HasAlias(a)) {
				return;
			}
			DebugHud("Order " + Name(a) + " to follow another slave");
			const auto id = a->GetFormID();
			SlaveSelect(a, a, [id](int i) {
				auto* t = ActorById(id);
				if (auto* s = SelectedAt(i); t && s) {
					ActorCall(t, "EnterFollowTarget", { V(s) });  // K 7668 sl_alias.EnterFollowTarget(aSlave.akRef)
				}
			});
		}

		void UpkeepingMenu(RE::Actor* a)  // K 6055 / 6002
		{
			if (!a || Fleeing(a)) {
				return;
			}
			Wheel w;
			Set(w, 0, "Bathing ");
			if (IsDOMSlave(a)) {
				Set(w, 6, In(a, "DOMActorHasTatsMarks") ? "Unmark " : "Mark slave ");
				Set(w, 7, In(a, "DOMActorHasTatsBrand") ? "Unbrand " : "Brand slave ");
			}
			Set(w, 1, "Look at me ");
			Set(w, 2, "Turn around ");
			Set(w, 3, "Come here ");
			Set(w, 4, "Follow actor ");
			Set(w, 5, "Drink this ");
			Show("DOMSlaveUpkeepingMessage", w, For(a, [](RE::Actor* t, int idx) {
				const auto slot = VO(ActorScript(t));
				switch (idx) {
				case 0: BathingMenu(t); break;
				case 1: Interact("Interact_LookAtMe", { V(t), slot, V(Player()) }); break;
				case 2: Interact("Interact_TurnAround", { V(t), slot, V(Player()) }); break;
				case 3: Interact("Interact_ComeHere", { V(t), slot, V(Player()) }); break;
				case 4: FollowTarget(t); break;
				case 5: DrinkMenu(t); break;
				case 6:
				case 7:
					if (IsDOMSlave(t)) {
						const bool brand = idx == 7;
						const bool has = In(t, brand ? "DOMActorHasTatsBrand" : "DOMActorHasTatsMarks");
						ActorCall(t, brand ? (has ? "Interact_Unbrand" : "Interact_Brand") : (has ? "Interact_Unmark" : "Interact_Mark"), has ? Vars{} : Vars{ V(Player()) });
					}
					break;
				default: break;
				}
			}));
		}

		// --- K 3371-3844, 7751-8204: tie-up, restrain, the choice menus, gags, blindfolds, cuffs ---
		std::vector<std::string> Descriptions(std::string_view a_key)  // DOM_Animator.Get<kind>Descriptions: Animations.json "descriptions"
		{
			static std::unordered_map<std::string, std::vector<std::string>> cache;
			static bool                                                      loaded = false;
			if (!loaded) {
				loaded = true;
				try {
					std::ifstream in(std::filesystem::current_path() / L"Data" / L"SKSE" / L"Plugins" / L"StorageUtilData" / L"Diary Of Mine" / L"Animations.json");
					const auto    doc = nlohmann::json::parse(in, nullptr, false, true);
					const auto    it = doc.is_object() ? doc.find("animationsList") : doc.end();
					if (doc.is_object() && it != doc.end() && it->is_object()) {
						for (const auto& [key, entry] : it->items()) {
							if (!entry.is_object()) {
								continue;
							}
							const auto d = entry.find("descriptions");
							if (d == entry.end() || !d->is_array()) {
								continue;
							}
							auto& list = cache[Lower(key)];
							for (const auto& s : *d) {
								list.push_back(s.is_string() ? s.get<std::string>() : std::string());
							}
						}
					}
				} catch (const std::exception& e) {
					logger::error("keys: Animations.json descriptions could not be read ({})", e.what());
				}
			}
			const auto it = cache.find(Lower(a_key));
			return it == cache.end() ? std::vector<std::string>{} : it->second;
		}

		// K 7833-8096 Show<kind>ChoiceMenu: the descriptions of the pose list (7 + the 8th, or "Randomize")
		void PoseChoice(const char* a_message, std::string_view a_key, bool a_random, Pick a_then)
		{
			const auto desc = Descriptions(a_key);
			const int  n = static_cast<int>(desc.size());
			if (n <= 0) {
				a_then(-1);
				return;
			}
			Wheel w;
			for (int i = 0; i < n && i < 7; ++i) {
				Set(w, i, desc[static_cast<std::size_t>(i)]);
			}
			if ((!a_random || !Toggle("GroupChoiceRandom")) && n > 7) {
				Set(w, 7, desc[7]);
			} else {
				Set(w, 7, "Randomize ");
			}
			Show(a_message, w, std::move(a_then));
		}

		void TieUpChoiceWheel(bool a_random, Pick a_then)  // K 7791 ShowDOMTieUpChoiceMenu
		{
			Wheel w;
			for (int i = 0; const char* t : { "Tie-up kneeling ", "Tie-up standing ", "Tie-up laying ", "Hogtied ", "Struggle rope ", "Hands behind back ", "Head down " }) {
				Set(w, i++, t);
			}
			if (a_random) {
				Set(w, 7, "Randomize ");
			}
			Show("DOMSlaveRopesMessage", w, std::move(a_then));
		}

		// the DOM<kind>ByIndex orders (Captivity) with the chosen index
		void ByIndex(const char* a_fn, RE::Actor* a, int a_index, bool a_gag, bool a_blind)
		{
			if (a_index >= 0 && a) {
				Keys(a_fn, { V(a), VI(a_index), VB(a_gag), VB(a_blind) });
			}
		}

		Pick ByIndexThen(const char* a_fn, RE::Actor* a, bool a_gag, bool a_blind)
		{
			return For(a, [a_fn, a_gag, a_blind](RE::Actor* t, int idx) { ByIndex(a_fn, t, idx, a_gag, a_blind); });
		}

		void TieUpChoice(RE::Actor* a, bool g, bool b) { TieUpChoiceWheel(false, ByIndexThen("DOMTiedUpByIndex", a, g, b)); }                       // K 7751
		void ChainsChoice(RE::Actor* a, bool g, bool b) { PoseChoice("DOMSlaveChainsMessage", "DOMTiedUpChained", false, ByIndexThen("DOMChainsByIndex", a, g, b)); }  // K 8098
		void PostChoice(RE::Actor* a, bool g, bool b) { PoseChoice("DOMSlavePostMessage", "DOMTiedUpPost", false, ByIndexThen("DOMPostByIndex", a, g, b)); }       // K 8140
		void CageChoice(RE::Actor* a, bool g, bool b) { PoseChoice("DOMSlaveCageMessage", "DOMTiedUpCaged", false, ByIndexThen("DOMCageByIndex", a, g, b)); }      // K 8173
		void CrossChoice(RE::Actor* a, bool g, bool b) { PoseChoice("DOMSlaveCrossMessage", "DOMTiedUpCross", false, ByIndexThen("DOMCrossByIndex", a, g, b)); }    // K 3722
		void PilloryChoice(RE::Actor* a, bool g, bool b) { PoseChoice("DOMSlavePilloryMessage", "DOMTiedUpPillory", false, ByIndexThen("DOMPilloryByIndex", a, g, b)); }  // K 3755
		void WheelChoice(RE::Actor* a, bool g, bool b) { PoseChoice("DOMSlaveWheelMessage", "DOMTiedUpWheel", false, ByIndexThen("DOMWheelByIndex", a, g, b)); }    // K 3788

		void TieUpMenu(RE::Actor* a)  // K 3649 / 3371
		{
			if (!a) {
				return;
			}
			Wheel w;
			for (int i = 0; const char* t : { "Tie-up ", "Chains ", "Post ", "Cage ", "Restrain ", "Gag/Plug ", "Blindfold ", "Cuffs " }) {
				Set(w, i++, t);
			}
			Show("DOMSlaveTieupMessage", w, For(a, [](RE::Actor* t, int idx) {
				switch (idx) {
				case 0: TieUpChoice(t, false, false); break;
				case 1: ChainsChoice(t, false, false); break;
				case 2: PostChoice(t, false, false); break;
				case 3: CageChoice(t, false, false); break;
				case 4: RestrainMenu(t); break;
				case 5: PlugsMenu(t); break;
				case 6: BlindfoldMenu(t); break;
				case 7: CuffsMenu(t); break;
				default: break;
				}
			}));
		}

		void RestrainMenu(RE::Actor* a)  // K 3673 / 3410
		{
			if (!a) {
				return;
			}
			Wheel w;
			for (int i = 0; const char* t : { "Tie-up ", "Chains ", "Post ", "Cage ", "Cross ", "Pillory ", "Wheel ", "Go back " }) {
				Set(w, i++, t);
			}
			Show("DOMSlaveRestrainMessage", w, For(a, [](RE::Actor* t, int idx) {
				switch (idx) {
				case 0: TieUpChoice(t, false, false); break;
				case 1: ChainsChoice(t, false, false); break;
				case 2: PostChoice(t, false, false); break;
				case 3: CageChoice(t, false, false); break;
				case 4: CrossChoice(t, false, false); break;
				case 5: PilloryChoice(t, false, false); break;
				case 6: WheelChoice(t, false, false); break;
				case 7: TieUpMenu(t); break;
				default: break;
				}
			}));
		}

		void PlugsMenu(RE::Actor* a)  // K 3796 / 3564
		{
			if (!a) {
				return;
			}
			auto*       worn = Devices::HasMouthGag(a) ? Devices::EquippedGag(a) : nullptr;
			const char* gagNames[] = { "Gag ", "Ball gag ", "Ring gag ", "Log bit " };
			Wheel       w;
			for (int i = 0; i < 4; ++i) {
				Set(w, i, worn && worn == Devices::Gag(i + 1) ? "Remove gag " : gagNames[i]);
			}
			Set(w, 4, Devices::HasPlug(a, true) ? "Remove plug" : "Vaginal plug");
			Set(w, 5, Devices::HasPlug(a, false) ? "Remove anal" : "Anal plug");
			Show("DOMSlavePlugsMessage", w, For(a, [](RE::Actor* t, int idx) {
				if (idx >= 0 && idx <= 3) {
					// K 3865 DOMDoGag (Devices): a worn gag comes off, else this one goes on
					if (Fleeing(t)) {
						return;
					}
					if (Devices::HasMouthGag(t)) {
						Devices::TakeGag(t, Player());
					} else {
						Devices::PutGag(t, Devices::Gag(idx + 1), Player());
					}
				} else if (idx == 4 || idx == 5) {
					Devices::TogglePlug(t, idx == 4);
				}
			}));
		}

		void BlindfoldMenu(RE::Actor* a)  // K 3813 / 3524
		{
			if (!a || Fleeing(a)) {
				return;
			}
			Wheel w;
			for (int i = 0; const char* t : { "Blindfold ", "Blindfold ", "Blindfold ", "Hood ", "Hood ", "Hood " }) {
				Set(w, i++, t);
			}
			if (!HasAlias(a) || Devices::HasBlindfold(a)) {
				Set(w, 6, "Remove ");
			}
			Set(w, 7, "Random ");
			Show("DOMSlaveBlindfoldMessage", w, For(a, [](RE::Actor* t, int idx) {
				if (idx >= 0 && idx < 6) {
					Devices::PutBlindfold(t, Devices::Blindfold(idx + 1), Player());
				} else if (idx == 6) {
					Devices::TakeBlindfold(t, Player());
				} else if (idx == 7) {
					Devices::PutBlindfold(t, Devices::Blindfold(static_cast<int>(Mind::RandomInt(1, 6))), Player());
				}
			}));
		}

		void CuffsMenu(RE::Actor* a)  // K 3830 / 3449
		{
			if (!a || Fleeing(a) || !HasAlias(a)) {
				return;
			}
			const auto cuffs = Devices::CuffsOf(a);
			const bool can = ActorAlias::CanMove(a);
			Wheel      w;
			static constexpr const char* names[] = { "Cuffs back ", "Cuffs front ", "Cuffs crossed ", "Cuffs boxtied ", "Yoke ", "Armbinder " };
			static constexpr const char* off[] = { "UnCuff ", "UnCuff ", "UnCuff ", "UnCuff ", "Remove yoke ", "Remove binder " };
			for (int i = 0; i < 6; ++i) {
				if (static_cast<int>(cuffs) == i) {
					Set(w, i, off[i]);
				} else if (can) {
					Set(w, i, names[i]);
				}
			}
			if (Devices::HasCuffs(a)) {
				Set(w, 6, "Uncuff ");
			}
			Show("DOMSlaveCuffsMessage", w, For(a, [](RE::Actor* t, int idx) {
				if (idx >= 0 && idx <= 5) {
					Keys("DOMDoWearCuffs", { V(t), VI(idx) });
				} else if (idx == 6) {
					Keys("DOMDoUncuff", { V(t) });
				}
			}));
		}

		// --- K 6913-7617: following, waiting, standing, leash ---
		void Mobility(Wheel& w, RE::Actor* a, bool a_leash)  // the options 4..7 every follow / wait / stand menu ends with
		{
			if (HasAlias(a)) {
				Set(w, 4, "Cuffing ");
				if (Devices::HasCuffs(a)) {
					Set(w, 5, "Uncuff ");
				}
				Set(w, 6, In(a, "DOMShouldWalkOnFour") ? "Walk Normal " : "Walk on 4 ");
			}
			if (a_leash && HasLeash()) {
				Set(w, 7, "Leash ");
			}
		}

		bool Mobile(RE::Actor* t, int idx)  // 4 cuffs menu, 5 uncuff, 6 walk on four, 7 leash; true = handled
		{
			switch (idx) {
			case 4: CuffsMenu(t); return true;
			case 5: Keys("DOMDoUncuff", { V(t) }); return true;
			case 6: Keys("DOMDoWalkOnFour", { V(t) }); return true;
			case 7: LeashMenu(t); return true;
			default: return false;
			}
		}

		void SetMode(RE::Actor* t, bool a_follow, int a_mode)  // sl_alias.SetFollowMode / SetWaitMode, else the faction
		{
			if (HasAlias(t)) {
				ActorCall(t, a_follow ? "SetFollowMode" : "SetWaitMode", { VI(a_mode) });
			} else {
				Registry::SetRank(t, a_follow ? "DOMFollowMode" : "DOMWaitMode", a_mode);
			}
		}

		// the menu of a DOM actor, or what DoM gave anybody else (the order menu of a PAH slave, else the NPC menu)
		bool Dispatch(RE::Actor* a, void (*a_group)())
		{
			if (Fleeing(a) || NoTarget(a, a_group)) {
				return false;
			}
			if (IsDOMActor(a)) {
				return true;
			}
			IsPahSlave(a) ? OrderMenu(a) : NPCMenu(a);
			return false;
		}

		void ModeWheel(Wheel& w, int a_rank, int a_first, std::initializer_list<const char*> a_names)
		{
			for (int i = 0; const char* n : a_names) {
				Set(w, i, n, a_rank != a_first + i);
				++i;
			}
		}

		void FollowMenu(RE::Actor* a)  // K 7406 / 6989
		{
			if (!Dispatch(a, AllOrderMenu)) {
				return;
			}
			Wheel w;
			ModeWheel(w, Rank(a, "DOMFollowMode"), 0, { "Tight ", "Close ", "Near ", "Long " });
			Mobility(w, a, true);
			Show("DOMSlaveFollowMessage", w, For(a, [](RE::Actor* t, int idx) {
				if (idx == 3) {
					FollowMenu2(t);
				} else if (!Mobile(t, idx) && idx >= 0) {
					SetMode(t, true, idx);
				}
			}));
		}

		void FollowMenu2(RE::Actor* a)  // K 7450 / 7063
		{
			if (!Dispatch(a, AllOrderMenu)) {
				return;
			}
			Wheel w;
			ModeWheel(w, Rank(a, "DOMFollowMode"), 2, { "Near ", "Long ", "Far ", "Very far " });
			Mobility(w, a, true);
			Show("DOMSlaveFollow2Message", w, For(a, [](RE::Actor* t, int idx) {
				if (idx == 0) {
					FollowMenu(t);
				} else if (!Mobile(t, idx) && idx >= 0) {
					SetMode(t, true, idx + 2);
				}
			}));
		}

		void StandWheel(RE::Actor* a, bool a_leash, Pick a_then)  // K 7137 ShowDOMStandingMenu (the message answers + 4)
		{
			Wheel w;
			Mobility(w, a, a_leash);
			Show("DOMSlaveStandMessage", w, std::move(a_then), Mode::Menu, 4);
		}

		void StandMenu(RE::Actor* a)  // K 7495
		{
			if (!Dispatch(a, AllOrderMenu)) {
				return;
			}
			StandWheel(a, true, For(a, [](RE::Actor* t, int idx) { Mobile(t, idx); }));
		}

		void WaitMenu(RE::Actor* a)  // K 7530 / 7177
		{
			if (!Dispatch(a, AllOrderMenu)) {
				return;
			}
			Wheel w;
			ModeWheel(w, Rank(a, "DOMWaitMode"), 2, { "Near ", "Long ", "Far ", "Very far " });
			Mobility(w, a, true);
			Show("DOMSlaveWaitMessage", w, For(a, [](RE::Actor* t, int idx) {
				if (idx == 0) {
					WaitMenu2(t);
				} else if (!Mobile(t, idx) && idx >= 0) {
					SetMode(t, false, idx + 2);
				}
			}));
		}

		void WaitMenu2(RE::Actor* a)  // K 7575 / 7251
		{
			if (!Dispatch(a, AllOrderMenu)) {
				return;
			}
			Wheel w;
			ModeWheel(w, Rank(a, "DOMWaitMode"), 0, { "Tight ", "Close ", "Near ", "Long " });
			Mobility(w, a, true);
			Show("DOMSlaveWait2Message", w, For(a, [](RE::Actor* t, int idx) {
				if (idx == 3) {
					// DoM bug, fixed: "Long" opened this same menu again (K 7595) where the first wait menu goes on
					// to the longer distances (7550): it opens the first wait menu
					WaitMenu(t);
				} else if (!Mobile(t, idx) && idx >= 0) {
					SetMode(t, false, idx);
				}
			}));
		}

		// --- K 4831-5016: Leash Framework (soft: Leash.esm / Leash.esp, DOMCore.DOM_HasLeash) ---
		bool HasLeash()
		{
			auto* data = RE::TESDataHandler::GetSingleton();
			return data && (data->LookupModByName("Leash.esm") || data->LookupModByName("Leash.esp"));
		}

		// one choice of the leash wheel (K 4831): 0 my leash, 1 neck chain, 2 neck rope, 3 neck runic, 4 body rope, 5 leash
		// to another actor (the slave selection), 6 tie to the spot (the placement wheel), 7 unleash
		void LeashChoice(RE::Actor* t, int itype)
		{
			if (!t || itype < 0) {
				return;
			}
			if (itype == 6) {
				Wheel p;
				for (int i = 0; const char* n : { "Left ", "Back ", "Front ", "Floor ", "Right " }) {
					Set(p, i++, n);
				}
				Show("DOMSlaveLeashPlacementMessage", p, For(t, [](RE::Actor* x, int imenu) { DoLeash(x, imenu >= 0 ? 10 + imenu : 6, nullptr); }));
				return;
			}
			if (itype == 5 && HasAlias(t)) {  // leash to another actor
				SelectMenu(t, { t }, true, nullptr, For(t, [](RE::Actor* x, int i) {
					auto* holder = SelectedAt(i);
					DoLeash(x, 5, holder);
				}));
				return;
			}
			DoLeash(t, itype, nullptr);
		}

		void LeashMenu(RE::Actor* a)  // K 4831 / 6913 / 6957
		{
			if (!a) {
				return;
			}
			Wheel w;
			for (int i = 0; const char* t : { "My Leash ", "Neck chain ", "Neck rope ", "Neck runic ", "Body rope ", "Leash To ", "Tie To ", "Unleash " }) {
				Set(w, i++, t);
			}
			Show("DOMSlaveLeashMessage", w, For(a, [](RE::Actor* t, int itype) { LeashChoice(t, itype); }));
		}

		// K 4859 DOMDoAttachLeash: the leash collar (DOM_ZAZ.GetLeashCollarByType), then LeashFramework
		void AttachLeash(RE::Actor* a, int a_type, RE::Actor* a_holder)
		{
			if (!a || !HasLeash()) {
				return;
			}
			const auto id = a->GetFormID();
			const auto holder = IdOf(a_holder);
			Script("DOM_ZAZ", "GetLeashCollarByType", { V(a), VI(a_type) }, Vm::OnResult([id, holder, a_type](Var a_leash) {
				RE::TESForm* leash = a_leash.IsObject() ? a_leash.Unpack<RE::TESForm*>() : nullptr;
				const auto   leashId = IdOf(leash);
				SKSE::GetTaskInterface()->AddTask([id, holder, a_type, leashId] {
					auto* t = ActorById(id);
					auto* leash = leashId ? RE::TESForm::LookupByID(leashId) : nullptr;
					if (!t) {
						return;
					}
					if (auto* item = Devices::EquippedCollar(t); item && item != leash) {
						Vm::CallStatic("DOM_EquipUtil", "UnEquipItemTight", Vm::Callback{}, t, item);
					}
					if (leash) {
						Vm::CallStatic("DOM_EquipUtil", "AddItemNoChange", Vm::Callback{}, t, leash);
						Vm::CallStatic("DOM_EquipUtil", "EquipItemTight", Vm::Callback{}, t, leash);
					}
					const auto  editor = leash ? Forms::NameOf(leash) : std::string_view{};
					std::string target = "NPC Spine2 [Spn2]";
					if (editor == "DOMLeashNeckChain" || editor == "DOMLeashNeckRope" || editor == "DOMLeashNeckRunic") {
						target = "NPC Neck [Neck]";
					} else if (editor == "DOMLeashBodyRope") {
						target = "NPC Spine1 [Spn1]";
					}
					auto* h = ActorById(holder);
					const auto done = Vm::OnResult([id](Var a_ok) {
						const bool ok = a_ok.IsBool() && a_ok.GetBool();
						SKSE::GetTaskInterface()->AddTask([id, ok] {
							if (auto* x = ActorById(id)) {
								if (ok) {
									Registry::SetRank(x, "DOMIsLeashed", 1);
								}
								logger::info("keys: leash on {} {:08X} {}", Name(x), id, ok ? "attached" : "failed");
							}
						});
					});
					if (!h) {  // to the wall or the floor
						auto* cell = t->GetParentCell();
						auto  pos = t->GetPosition();
						const float a = t->GetAngleZ();
						float       hgt = 100.0f;
						const float d = 50.0f;
						if (a_type == 10) {
							pos.x += d * std::cos(a);
							pos.y -= d * std::sin(a);
						} else if (a_type == 11) {
							pos.x -= d * std::sin(a);
							pos.y -= d * std::cos(a);
						} else if (a_type == 12) {
							pos.x += d * std::sin(a);
							pos.y += d * std::cos(a);
						} else if (a_type == 14) {
							pos.x -= d * std::cos(a);
							pos.y += d * std::sin(a);
						} else {
							hgt = 1.0f;  // floor
						}
						pos.z += hgt;
						Vm::CallStatic("LeashFramework", "ApplyLeashAtPosition", done, t, cell, pos.x, pos.y, pos.z, RE::BSFixedString(target), RE::BSFixedString("Leash1"),
							50.0f, 300.0f, true);
						if (HasAlias(t)) {
							ActorCall(t, a_type == 13 || a_type == 0 ? "EnterWaitSandbox" : "EnterWait", {});
						}
					} else if (IsASlave(h) && Rank(h, "DOMPlayerSlaveFaction") <= 1) {  // a slave that is not a trainer
						Vm::CallStatic("LeashFramework", "ApplyLeashToBone", done, h, t, RE::BSFixedString("NPC Neck [Neck]"), RE::BSFixedString(target),
							RE::BSFixedString("Leash1"), 50.0f, 300.0f, true);
					} else {  // owner, slaver or trainer
						Vm::CallStatic("LeashFramework", "ApplyLeashToHand", done, h, t, RE::BSFixedString(target), RE::BSFixedString("Leash1"), 50.0f, 300.0f, true, false);
					}
				});
			}));
		}

		void DoLeash(RE::Actor* a, int a_type, RE::Actor* a_holder)  // K 4983 DOMDoLeash
		{
			if (!a) {
				return;
			}
			if (a_type == 5) {
				a_type = 0;
			} else if (a_type == 7) {
				Unleash(a);
				return;
			}
			if (a_type >= 6) {
				a_holder = nullptr;  // to the wall or the floor
			} else if (!a_holder) {
				a_holder = Player();
			}
			AttachLeash(a, a_type, a_holder);
			if (HasAlias(a)) {
				// DoM bug, fixed: a leash to the wall or the floor also sent EnterFollowTarget(None) (K 5002), which undid
				// the wait AttachLeash had just ordered
				if (a_holder) {
					// the follow order itself (K 7668 EnterFollowTarget): DOMDoFollowTarget takes one argument and opens the
					// slave selection menu - called with two from here it failed (Papyrus "Expected 1, got 2", COD-LEASH-ARGS-1)
					ActorCall(a, "EnterFollowTarget", { V(a_holder) });
				}
			}
		}

		// DoM bug, fixed (K 5006): the unleash only cut the Leash Framework line; the leash collar DoM equips with it (the
		// rope or chain model: DOMLeash*, or Leash.esm's own pieces) stayed on the slave (owner, 05.12). Every leash piece
		// she wears or carries goes with the leash - taken off and removed
		void RemoveLeashItems(RE::Actor* a)
		{
			static constexpr std::array<std::string_view, 4> kOwn{ "DOMLeashNeckChain", "DOMLeashNeckRope", "DOMLeashNeckRunic", "DOMLeashBodyRope" };
			const auto leashKeyword = [](RE::TESForm* a_form) {
				auto* keywords = a_form ? a_form->As<RE::BGSKeywordForm>() : nullptr;
				for (std::uint32_t i = 0; keywords && i < keywords->numKeywords; ++i) {
					const auto* kw = keywords->keywords[i];
					const std::string_view id = kw ? kw->GetFormEditorID() : "";
					if (_stricmp(std::string(id).c_str(), "lf_leash") == 0 || _stricmp(std::string(id).c_str(), "DOMWornLeash") == 0) {
						return true;
					}
				}
				return false;
			};
			for (const auto& [object, data] : a->GetInventory([](RE::TESBoundObject& a_obj) { return a_obj.IsArmor(); })) {
				if (!leashKeyword(object) && std::ranges::find(kOwn, Forms::NameOf(object)) == kOwn.end()) {
					continue;
				}
				a->RemoveItem(object, data.first, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
				logger::info("keys: leash piece {:08X} ({}) removed from {} {:08X}", object->GetFormID(), object->GetName(), Name(a), a->GetFormID());
			}
		}

		void Unleash(RE::Actor* a)  // K 5006 DOMDoUnleash
		{
			if (!a || !HasLeash()) {
				return;
			}
			const auto id = a->GetFormID();
			Vm::CallStatic("LeashFramework", "IsLeashed", Vm::OnResult([id](Var a_leashed) {
				const bool leashed = a_leashed.IsBool() && a_leashed.GetBool();
				SKSE::GetTaskInterface()->AddTask([id, leashed] {
					auto* t = ActorById(id);
					if (!t) {
						return;
					}
					// a leash piece left over from before (the line already cut) goes too
					RemoveLeashItems(t);
					if (leashed) {
						Vm::CallStatic("LeashFramework", "UnleashAll", Vm::Callback{}, t);
						Registry::Remove(t, "DOMIsLeashed");
						return;
					}
					Vm::CallStatic("LeashFramework", "IsLeashHolder", Vm::OnResult([id](Var a_holder) {
						if (a_holder.IsBool() && a_holder.GetBool()) {
							SKSE::GetTaskInterface()->AddTask([id] {
								if (auto* x = ActorById(id)) {
									Vm::CallStatic("LeashFramework", "UnleashAll", Vm::Callback{}, x);
								}
							});
						}
					}),
						t);
				});
			}),
				a);
		}

		void UnLeashMe(RE::Actor* a)  // K 4930 DOMDoUnLeashMe
		{
			if (!HasLeash()) {
				return;
			}
			RE::Actor* who = a ? a : Player();
			const auto id = IdOf(who);
			const bool player = !a;
			Vm::CallStatic("LeashFramework", "IsLeashed", Vm::OnResult([id, player](Var a_leashed) {
				const bool leashed = a_leashed.IsBool() && a_leashed.GetBool();
				SKSE::GetTaskInterface()->AddTask([id, player, leashed] {
					auto* t = ActorById(id);
					if (!t) {
						return;
					}
					if (!leashed) {
						if (player) {
							DoLeash(t, 6, nullptr);
						}
						return;
					}
					Vm::CallStatic("LeashFramework", "GetLeashHolder", Vm::OnResult([id](Var a_holder) {
						RE::Actor* holder = a_holder.IsObject() ? a_holder.Unpack<RE::Actor*>() : nullptr;
						const auto hid = IdOf(holder);
						SKSE::GetTaskInterface()->AddTask([id, hid] {
							auto* x = ActorById(id);
							auto* h = ActorById(hid);
							if (!x) {
								return;
							}
							Vm::CallStatic("LeashFramework", "DisconnectLeash", Vm::Callback{}, h, x);
							Registry::Remove(x, "DOMIsLeashed");
							if (h && !x->IsPlayerRef() && HasAlias(x)) {
								ActorCall(x, "EnterFollowTarget", { V(h) });  // K 7668 (see AttachLeash)
							}
						});
					}),
						t);
				});
			}),
				who);
		}

		void LeashMe(RE::Actor* a)  // K 4953 DOMDoLeashMe
		{
			if (!HasLeash()) {
				return;
			}
			if (!a) {  // every actor the player holds goes to the floor
				Vm::CallStatic("LeashFramework", "GetLeashedActors", Vm::OnResult([](Var a_list) {
					std::vector<RE::FormID> ids;
					if (a_list.IsArray()) {
						for (auto* x : a_list.Unpack<std::vector<RE::Actor*>>()) {
							if (x) {
								ids.push_back(x->GetFormID());
							}
						}
					}
					SKSE::GetTaskInterface()->AddTask([ids] {
						for (const auto id : ids) {
							DoLeash(ActorById(id), 6, nullptr);
						}
					});
				}),
					Player());
				return;
			}
			const auto id = a->GetFormID();
			Vm::CallStatic("LeashFramework", "IsLeashed", Vm::OnResult([id](Var a_leashed) {
				const bool leashed = a_leashed.IsBool() && a_leashed.GetBool();
				SKSE::GetTaskInterface()->AddTask([id, leashed] {
					auto* t = ActorById(id);
					if (!t) {
						return;
					}
					if (!leashed) {
						DoLeash(t, 0, Player());
						return;
					}
					Vm::CallStatic("LeashFramework", "GetLeashHolder", Vm::OnResult([id](Var a_holder) {
						RE::Actor* holder = a_holder.IsObject() ? a_holder.Unpack<RE::Actor*>() : nullptr;
						const bool mine = holder && holder->IsPlayerRef();
						SKSE::GetTaskInterface()->AddTask([id, mine] {
							if (auto* x = ActorById(id)) {
								mine ? DoLeash(x, 6, nullptr) : DoLeash(x, 0, Player());
							}
						});
					}),
						t);
				});
			}),
				a);
		}

		// --- K 8942-10264: the trainer menus ---
		void TraineeSelect(RE::Actor* a_trainer, Pick a_then, bool a_notTrainees)
		{
			if (!a_trainer) {
				a_then(-1);
				return;
			}
			const auto tid = a_trainer->GetFormID();
			if (a_notTrainees) {  // K 9913 ShowDOMSlaveNotTraineeSelectMenu
				SelectMenu(a_trainer, { a_trainer }, false, [tid](RE::Actor* s) { return IdOf(ActorAlias::Trainer(s)) != tid; }, std::move(a_then));
				return;
			}
			// K 9110 ShowDOMTraineeSelectMenu: the trainer's trainees
			g_select.fill(0);
			std::size_t k = 0;
			for (auto* s : Captives()) {
				if (k < 8 && IdOf(ActorAlias::Trainer(s)) == tid) {
					g_select[k++] = s->GetFormID();
				}
			}
			if (k < 1) {
				a_then(-1);
				return;
			}
			Wheel w;
			for (std::size_t i = 0; i < k; ++i) {
				Set(w, static_cast<int>(i), Name(ActorById(g_select[i])) + " ");
			}
			FillSelectAliases();
			Show("DOMSlaveSelectMessage", w, std::move(a_then));
		}

		void TravelWheel(RE::Actor* a, Pick a_then)  // K 7370 ShowDOMTravelMenu
		{
			Wheel w;
			Set(w, 0, "Wait ");
			Set(w, 1, "Punish ");
			Set(w, 2, "Guard ");
			if (HasFramework()) {
				Set(w, 3, "Sex ");
			}
			if (CoreLib::HasHsh()) {  // K 7398-7402: travel mode 4, escort the trainees into the HSH camp (A 21516)
				Set(w, 4, "Escort ");
			}
			(void)a;
			Show("DOMSlaveTravelMessage", w, std::move(a_then));
		}

		void TrainerManagementMenu(RE::Actor* a)  // K 8942 / 9000
		{
			if (!a || !IsDOMTrainer(a)) {
				return;
			}
			const bool trainees = Rank(a, "DOMTraineeCount") > 0;
			Wheel      w;
			if (trainees) {
				Set(w, 0, "List trainees ");
				Set(w, 4, "Gather trainees ");
				Set(w, 6, "Unload trainee ");
				Set(w, 7, "Unload all trainees ");
			}
			Set(w, 1, "Set base camp ");
			Set(w, 2, In(a, "DOMActionTravel") ? "Travelling " : "Go to base camp ");
			Set(w, 3, In(a, "DOMActionGuard") ? "Guarding " : "Guard here ");
			if (Rank(a, "DOMTraineeCount") <= 127) {
				Set(w, 5, "Add trainee ");
			}
			Show("DOMTrainerOrderMessage", w, For(a, [](RE::Actor* t, int idx) {
				switch (idx) {
				case 0: Keys("DOMDoListTrainees", { V(t) }); break;
				case 1: Keys("DOMDoSetCamp", { V(t) }); break;
				case 2: Keys("DOMDoGoToCamp", { V(t) }); break;
				case 3: Keys("DOMDoGuard", { V(t) }); break;
				case 4: Keys("DOMDoGatherTrainees", { V(t) }); break;
				case 5:  // K 10120 DOMDoAddTraineeMenu
					TraineeSelect(t, For(t, [](RE::Actor* x, int i) {
						if (auto* s = SelectedAt(i)) {
							ActorCall(s, "SetTrainer", { VO(ActorScript(x)) });
						}
					}),
						true);
					break;
				case 6:  // K 10138 DOMDoUnloadTraineeMenu
					TraineeSelect(t, [](int i) {
						if (auto* s = SelectedAt(i)) {
							ActorCall(s, "SeparateFromTrainer", {});
						}
					},
						false);
					break;
				case 7: Keys("DOMDoUnloadTrainees", { V(t) }); break;
				default: break;
				}
			}));
		}

		void TrainerAbuseMenu(RE::Actor* a)  // K 8969 / 9060
		{
			if (!a || Rank(a, "DOMTraineeCount") <= 0 || !IsDOMTrainer(a)) {
				return;
			}
			Wheel w;
			for (int i = 0; const char* t : { "Display trainees ", "Tie-up trainees ", "Chain trainees ", "Restrain trainees ", "Masturbate trainees ", "Punish trainees " }) {
				Set(w, i++, t);
			}
			if (HasFramework()) {
				Set(w, 6, "Rape trainees ");
			}
			Set(w, 7, "Orgy ");
			Show("DOMTrainerAbuseMessage", w, For(a, [](RE::Actor* t, int idx) {
				switch (idx) {
				case 0: Keys("DOMDoDisplayTrainees", { V(t) }); break;
				case 1: ActorCall(t, "SecureTrainees", {}); break;  // K 10189 DOMDoTieupTrainees
				case 2: Keys("DOMDoChainTrainees", { V(t) }); break;
				case 3: Keys("DOMDoRestrainTrainees", { V(t) }); break;
				case 4: ActorCall(t, "MasturbateTrainees", {}); break;  // K 10178
				case 5: Keys("DOMDoPunishTrainees", { V(t) }); break;
				case 6: ActorCall(t, "EnterTrainSexTrainees", {}); break;  // K 10244
				case 7: ActorCall(t, "EnterTrainOrgy", {}); break;          // K 10255
				default: break;
				}
			}));
		}

		// --- the burlap sack (K 4032, 11067-11297): the DOM_Keys side; the sack's own script is DOM_BurlapSack ------
		bool SackCall(RE::TESObjectREFR* a_sack, const char* a_fn, Vars a_args, Vm::Callback a_then = {})
		{
			auto object = a_sack ? BoundObject(Vm::HandleOf(a_sack), "DOM_BurlapSack") : nullptr;
			auto* vm = Vm::Get();
			if (!object || !vm) {
				return false;
			}
			auto* args = new Args(std::move(a_args));
			return vm->DispatchMethodCall(object, a_fn, args, a_then);
		}

		void SackMenu(RE::TESObjectREFR* a_sack)  // K 4032 DOMDoSackMenu / 3302
		{
			if (!a_sack) {
				return;
			}
			Wheel w;
			Set(w, 0, "Open sack ");
			Set(w, 1, "Open and tie-up ");
			Set(w, 2, "Take sack ");
			const auto id = a_sack->GetFormID();
			Show("DOMBurlapSackMessage", w, [id](int idx) {
				auto* sack = RE::TESForm::LookupByID<RE::TESObjectREFR>(id);
				if (!sack) {
					return;
				}
				if (idx == 0 || idx == 1) {
					TakeOutOfBag(Player(), sack, idx == 1, true);
				} else if (idx == 2) {
					Player()->PickUpObject(sack, 1);  // K 11174 DOMPickUpBag
				}
			});
		}

		void PutInBagActor(RE::Actor* a, RE::Actor* a_other, bool a_alert, bool a_inPlace)  // K 11077 / 11124
		{
			if (!a) {
				return;
			}
			const bool valid = (a->HasKeywordString("ActorTypeNPC") || a->HasKeywordString("ActorTypeCreature")) && !a->IsChild();
			if (!valid || a->IsOnMount()) {
				return;
			}
			const bool slot = HasAlias(a);
			if (slot) {
				if (!ActorAlias::CanMove(a) || Animator::Busy(a) || Sex::IsAnimating(a)) {
					return;  // canAnimate
				}
				if (In(a, "DOMActionPunishing")) {
					return;  // IsInTraining
				}
				// one sack module for captives (ActorSack): it keeps the stored behaviour and the slave's own bag reference,
				// so the panel, the keys and the dialogue all take her out the same way
				Sack::PutIn(a, a_other ? a_other : Player(), a_inPlace, a_alert);
				return;
			} else if ((a_alert || a_inPlace) && !IsASlave(a) && RescuedByWitness(a, Toggle("AlarmToggleWitness3"))) {
				return;
			}
			if (a_inPlace && a_other) {
				SendTieupAnim(a_other, "", false);
			}
			auto* sackBase = Forms::PropAs<RE::TESBoundObject>("DOM_Keys", "DOMBurlapSack");
			auto* at = a_inPlace ? static_cast<RE::TESObjectREFR*>(a) : static_cast<RE::TESObjectREFR*>(a_other ? a_other : Player());
			if (!sackBase || !at) {
				logger::warn("keys: the burlap sack form is missing - {} not put in a bag", Name(a));
				return;
			}
			auto sackPtr = at->PlaceObjectAtMe(sackBase, false);
			auto* sack = sackPtr.get();
			if (!sack) {
				return;
			}
			sack->SetDisplayName("Sack with " + Name(a), true);
			SackCall(sack, "SetVictim", { V(a) });
			Vm::CallNative(sack, "SetActorOwner", Vm::Callback{}, static_cast<RE::TESNPC*>(nullptr));
			if (slot) {  // the behaviour is stored in the sack and given back when she comes out
				const auto beh = Behaviour(a);
				SackCall(sack, "SetBehaviour", { VS(beh == "restrained_in_furniture" ? "tied" : beh) });
				if (auto object = ActorScript(a); object && Vm::Get()) {
					Var v = V(sack);
					Vm::Get()->SetPropertyValue(object, "the_bag_iam_in", v);
				}
				ActorCall(a, "NG_Set_behaviour", { VS("wait_in_bag") });
			} else if (IsPahSlave(a)) {
				PahCall("DoPutInBagActor", { V(sack), V(a) });
			} else {
				Registry::SetRank(a, "DOMActionInContainer", 1);
				Interact("TrainNb", { V(a), V(Forms::PropAs<RE::TESFaction>("DOM_Core", "DOMNbBondage")) });
			}
			if (auto* marker = Forms::PropAs<RE::TESObjectREFR>("DOM_Keys", "DOMTonyMarker")) {
				a->MoveTo(marker);  // somewhere that is nowhere
			}
			if (!a_inPlace) {
				(a_other ? a_other : Player())->PickUpObject(sack, 1);
			} else if (slot) {
				ActorCall(a, "SendExternalEventS", { VS("InBag") });
			}
			logger::info("keys: {} {:08X} put in a sack {:08X}{}", Name(a), a->GetFormID(), sack->GetFormID(), a_inPlace ? " in place" : "");
		}

		void BagOrder(RE::Actor* a)  // K 11067 DOMDoPutInBag
		{
			if (!a) {
				return;
			}
			DebugHud("Put in bag " + Name(a));
			PutInBagActor(a, Player(), true, false);
		}

		// K 11179 DOMDoTakeOutOfBag: the victim of a sack (on the ground, or the first one the abuser carries)
		void TakeOutOfBag(RE::Actor* a_abuser, RE::TESObjectREFR* a_sack, bool a_tieup, bool a_animAbuser)
		{
			if (!a_abuser) {
				return;
			}
			if (!a_sack || !IsSack(a_sack)) {
				// DoM looked for a sack in the abuser's inventory and gave up there (K 11183-11190): the same
				Hud("Drop the sack before opening it");
				return;
			}
			if (auto* held = Sack::VictimOf(a_sack); held && HasAlias(held)) {
				// a captive's sack is the sack module's (ActorSack): it gives back the behaviour the sack stored, or ties
				// her, and ends wait_in_bag. This path only called EnterTieup, which wait_in_bag refuses - out of the sack
				// she still counted as bagged (01.12, Arcadia: "bagged -> wait" only after a later order)
				Sack::TakeOut(a_abuser, a_sack, a_tieup, a_animAbuser);
				return;
			}
			const auto sackId = a_sack->GetFormID();
			const auto abuserId = a_abuser->GetFormID();
			SackCall(a_sack, "GetVictim", {}, Vm::OnResult([sackId, abuserId, a_tieup, a_animAbuser](Var a_victim) {
				RE::Actor* v = a_victim.IsObject() ? a_victim.Unpack<RE::Actor*>() : nullptr;
				const auto vid = IdOf(v);
				SKSE::GetTaskInterface()->AddTask([sackId, abuserId, a_tieup, a_animAbuser, vid] {
					auto* sack = RE::TESForm::LookupByID<RE::TESObjectREFR>(sackId);
					auto* abuser = ActorById(abuserId);
					auto* victim = ActorById(vid);
					if (!sack || !abuser || !victim) {
						return;
					}
					DebugHud("Take out of bag " + Name(victim));
					bool tieup = a_tieup || Rank(victim, "DOMActionTied") > 0;
					if (a_animAbuser && (!abuser->IsPlayerRef() || Toggle("DoAnimPlayerTieup")) && Animations::Allowed(abuser, "DOMTyingUpAnim")) {
						const auto who = abuser->GetHandle();
						Util::AfterSheathe(abuser, "DOMTyingUpAnim", [who] {  // the weapon away first (18.12)
							if (auto a = who.get()) {
								a->NotifyAnimationGraph("DOMTyingUpAnim");
							}
						});
					}
					SackCall(sack, "SetVictim", { VNone() });
					sack->SetDisplayName("Empty sack", true);
					const auto* state = victim->AsActorState();
					const bool  unconscious = state && (state->IsUnconscious() || state->GetSitSleepState() == RE::SIT_SLEEP_STATE::kIsSleeping);
					Vm::CallNative(victim, "SetAlpha", Vm::Callback{}, 0.0f, false);
					const bool slot = HasAlias(victim);
					const bool pah = IsPahSlave(victim);
					if (slot) {
						if (tieup) {
							ActorCall(victim, "EnterTieup", { V(abuser) });
							Devices::PutGag(victim, nullptr, abuser);
						} else {
							SackCall(sack, "GetBehaviour", {}, Vm::OnResult([vid](Var a_beh) {
								const std::string beh = a_beh.IsString() ? std::string(a_beh.GetString()) : std::string();
								SKSE::GetTaskInterface()->AddTask([vid, beh] {
									if (auto* x = ActorById(vid)) {
										beh.empty() ? ActorCall(x, "EnterWait", {}) : ActorCall(x, "NG_Set_behaviour", { VS(beh) });
									}
								});
							}));
						}
					} else if (pah) {
						PahCall("DoTakeOutOfBag", { V(sack), V(victim), VB(tieup) });
					} else {
						Registry::Remove(victim, "DOMActionInContainer");
						tieup ? Captivity::TieStranger(victim, false) : Captivity::UntieStranger(victim, false);
					}
					// 1 s later: next to the sack (or the one who carries it), facing it; 2 s more: visible; then the sack goes
					After(1000ms, [sackId, abuserId, vid, tieup, unconscious, slot, pah] {
						auto* s = RE::TESForm::LookupByID<RE::TESObjectREFR>(sackId);
						auto* ab = ActorById(abuserId);
						auto* x = ActorById(vid);
						if (!x || !s) {
							return;
						}
						RE::TESObjectREFR* ref = s;  // a sack opened here lies on the ground (one in an inventory is not opened, K 11183)
						const float az = ref->GetAngleZ();
						Vm::CallNative(x, "MoveTo", Vm::Callback{}, ref, 64.0f * std::sin(az), 64.0f * std::cos(az), ref->GetHeight() / 2.0f + 32.0f, true);
						if (!slot && !pah) {
							if (tieup) {
								VictimTieUpAnim(x, Rank(x, "DOMActionTied"), "");
							}
							if (ab && ab->IsPlayerRef() && !In(x, "DOMActorExcludedFaction") && Rank(x, "DOMActionTied") <= 0 && Toggle("AlarmToggleAbduction2") && !unconscious) {
								Script("DOM_Dialogue", "ChooseAttackAnswer", { V(x), V(ab) });
								const int rank = RelationshipToPlayer(x);
								if (rank <= 2) {
									RescuedByWitness(x, Toggle("AlarmToggleWitness3"));
									if (rank <= 1) {
										ActorAlarm(x);
										RE::Actor* target = ab;
										Vm::CallNative(x, "StartCombat", Vm::Callback{}, target);
									}
								}
								if (rank < 4) {  // not a lover; never on a base shared with other NPCs
									if (auto* p = Registry::Find(x); !p || !p->Is(Registry::kSharedBase)) {
										RE::Actor* other = ab;
										Vm::CallNative(x, "SetRelationshipRank", Vm::Callback{}, other, std::int32_t{ rank - 1 });
									}
								}
							}
						}
						After(2000ms, [sackId, vid, tieup, slot, pah] {
							auto* y = ActorById(vid);
							if (y && !slot && !pah && tieup) {
								VictimTieUpAnim(y, Rank(y, "DOMActionTied"), "");
							}
							if (y) {
								Vm::CallNative(y, "SetAlpha", Vm::Callback{}, 1.0f, false);
							}
							After(1000ms, [sackId] {
								if (auto* s2 = RE::TESForm::LookupByID<RE::TESObjectREFR>(sackId)) {
									Vm::CallNative(s2, "Delete", Vm::Callback{});
								}
							});
						});
					});
					logger::info("keys: {} {:08X} taken out of the sack {:08X}{}", Name(victim), vid, sackId, tieup ? ", tied" : "");
				});
			}));
		}

		// --- K 6257-6339 ransom, dismiss, recruit ---
		void RansomManage(RE::Actor* a)  // K 6257: the family member DOM02.family_tmp holds
		{
			if (!a) {
				Hud("No family members to ransom");
				return;
			}
			if (!IsFamilyTmp(a)) {
				Hud("No family members to ransom for " + Name(a));
				return;
			}
			Core("SlaveFamilyRansom", { V(a) });
		}

		void Dismiss(RE::Actor* a)  // K 6270 DOMDoDismiss
		{
			if (!a) {
				Hud("Noone to dismiss");
				return;
			}
			if (IsDOMSlaver(a)) {
				Core("ReleaseSlaver", { V(a) });  // DOMCore.ReleaseSlaverAlias(DOMCore.GetSlaver(akTarget))
			}
		}

		int FeeForRecruiting(RE::Actor* a)  // DOM_Core.GetFeeForRecruiting (C 1037)
		{
			const int rel = RelationshipToPlayer(a);
			if (rel >= 4) {
				return 0;  // lovers join for free
			}
			const int rank = Rank(a, "DOMPotentialSlaverFaction");
			if (rank <= 0) {
				return -1;
			}
			const int amount = rank * 100;
			if (rel > 1) {
				return amount / rel;
			}
			if (rel < 0) {
				return amount * -1 * rel;
			}
			return amount;
		}

		void Recruit(RE::Actor* a)  // K 6282 DOMDoRecruit
		{
			if (!a) {
				Hud("Noone to recruit");
				return;
			}
			if (IsFollower(a)) {
				Hud("You can not recruit a follower");
				return;
			}
			if (Registry::IsCaptive(a)) {  // a slave of the player: freed and recruited for free
				auto* message = Forms::PropAs<RE::BGSMessage>("DOM_Keys", "DOMSlaveRecruitMessage");
				const auto id = a->GetFormID();
				if (!message) {
					return;
				}
				Vm::CallNative(message, "Show", Vm::OnResult([id](Var r) {
					if (!r.IsInt() || r.GetSInt() != 0) {
						return;
					}
					SKSE::GetTaskInterface()->AddTask([id] {
						auto* t = ActorById(id);
						if (!t) {
							return;
						}
						Hud("Freeing and recruiting slave " + Name(t) + " as slaver");
						Captivity::Release(t, "recruited as a slaver");
						Script("DOM_SlaverManager", "AddActor", { V(t), VB(false) });
						RE::DebugMessageBox((Name(t) + " was recruited for free").c_str());
					});
				}),
					0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
				return;
			}
			const int amount = FeeForRecruiting(a);
			if (amount == 0) {
				RE::DebugMessageBox((Name(a) + " will join you for free").c_str());
			} else if (amount > 0) {
				RE::DebugMessageBox((Name(a) + " will join you for " + std::to_string(amount) + " gold").c_str());
			}
			auto* message = Forms::PropAs<RE::BGSMessage>("DOM_Keys", "DOMNPCRecruitMessage");
			if (!message) {
				return;
			}
			const auto id = a->GetFormID();
			Vm::CallNative(message, "Show", Vm::OnResult([id, amount](Var r) {
				if (!r.IsInt() || r.GetSInt() != 0) {
					return;
				}
				SKSE::GetTaskInterface()->AddTask([id, amount] {
					auto* t = ActorById(id);
					auto* player = Player();
					if (!t || !player) {
						return;
					}
					Notification(t, "Recruiting " + Name(t) + " as slaver");
					if (amount == 0) {
						Script("DOM_SlaverManager", "Recruit", { V(t) });
						return;
					}
					if (amount < 0) {
						Hud(Name(t) + " does not feel like it anymore");
						return;
					}
					auto* gold = RE::TESForm::LookupByID<RE::TESBoundObject>(0x0000000F);  // Gold001
					if (!gold || player->GetGoldAmount() < amount) {
						Hud("You don't have enough gold to pay " + Name(t));
						return;
					}
					Script("DOM_SlaverManager", "Recruit", { V(t) }, Vm::OnResult([id, amount](Var a_slaver) {
						const bool ok = a_slaver.IsObject() && a_slaver.GetObject();
						SKSE::GetTaskInterface()->AddTask([id, amount, ok] {
							auto* x = ActorById(id);
							auto* p = Player();
							auto* g = RE::TESForm::LookupByID<RE::TESBoundObject>(0x0000000F);
							if (!x || !p || !g) {
								return;
							}
							if (!ok) {
								Hud("Something went wrong when recruiting " + Name(x));
								return;
							}
							p->RemoveItem(g, amount, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
							Notification(x, Name(x) + " was recruited for " + std::to_string(amount) + " gold");
							const int share = amount > 100 ? amount / 10 : amount > 10 ? 10 : amount;
							x->AddObjectToContainer(g, nullptr, share, nullptr);
						});
					}));
				});
			}),
				static_cast<float>(amount), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
		}

		// --- the group orders (K 8747-8938) --------------------------------------------------------------------
		// K 8882 DOMRegisterForOrder: Scold / Praise only to those with a reason, BeNaked / DontBeNaked only when it changes
		void RegisterForOrder(RE::Actor* a, RE::TESForm* a_sender, const std::string& a_order, const std::string& a_reason, bool a_flag)
		{
			auto* m = Mind::Find(a);
			if (a_order == "Scold") {
				if (!m || m->GetNumberOfNextPunishmentReasons() <= 0) {
					return;
				}
			} else if (a_order == "Praise") {
				if (!m || m->GetNumberOfNextPraiseReasons() <= 0) {
					return;
				}
			} else if (a_order == "BeNaked") {
				if (In(a, "DOMIsNaked") && m && m->should_be_naked()) {
					return;
				}
			} else if (a_order == "DontBeNaked") {
				if (!In(a, "DOMIsNaked") && !(m && m->should_be_naked())) {
					return;
				}
			}
			Var sender;
			if (a_sender) {
				sender.Pack(a_sender);
			} else {
				sender.SetNone();
			}
			ActorCall(a, "RegisterForOrder", { sender, VS(a_order), VS(a_reason), VB(a_flag) });
		}

		void GroupOrderFlag(RE::Actor* a)  // sl_alias.is_group_order = true (an Auto property of the slot script)
		{
			auto object = ActorScript(a);
			if (auto* vm = Vm::Get(); object && vm) {
				Var v = VB(true);
				vm->SetPropertyValue(object, "is_group_order", v);
			}
		}

		void SendOrderEvent(const std::string& a_order, const std::string& a_reason, bool a_flag)  // DOMSendEvt.sendDOMOrder
		{
			Script("DOM_SendEvt", "SendDOMOrder", { V(Player()), VS(a_order), VS(a_reason), VB(a_flag) });
		}

		int OrderGroup(const std::vector<RE::Actor*>& a_list, const std::string& a_order, const std::string& a_reason, bool a_flag, float a_distance, bool a_skipFleeing)
		{
			int n = 0;
			for (auto* a : a_list) {
				if (!a || (a_skipFleeing && Fleeing(a)) || In(a, "DOMActionFleeing")) {
					continue;
				}
				if (a->Is3DLoaded() && Together(a, Player(), a_distance)) {  // DOMCore.IsWithPlayer
					GroupOrderFlag(a);
					RegisterForOrder(a, Player(), a_order, a_reason, a_flag);
					++n;
				}
			}
			return n;
		}

		// K 8834 DOMAllOrderSlaves (= DOMAllOrderDefaultSlaves 8747 for the one slave manager here)
		void AllOrderSlaves(const std::string& a_order, const std::string& a_reason, bool a_flag, float a_distance, bool a_send)
		{
			const auto list = Captives();
			if (DebugKeys()) {
				Hud(list.size() == 1 ? "Sending order " + a_order + " to one slave" : "Sending order " + a_order + " to " + std::to_string(list.size()) + " slaves");
			}
			const int n = OrderGroup(list, a_order, a_reason, a_flag, a_distance, true);
			logger::info("keys: group order {} '{}' to {} slave(s)", a_order, a_reason, n);
			if (a_send) {
				SendOrderEvent(a_order, a_reason, a_flag);
			}
		}

		void AllOrderSlavers(const std::string& a_order, const std::string& a_reason, bool a_flag, float a_distance, bool a_send)  // K 8911
		{
			const auto list = Slavers();
			if (list.empty()) {
				return;
			}
			if (DebugKeys()) {
				Hud(list.size() == 1 ? "Sending order " + a_order + " to one slaver" : "Sending order " + a_order + " to " + std::to_string(list.size()) + " slavers");
			}
			(void)a_distance;
			OrderGroup(list, a_order, a_reason, a_flag, 10000.0f, false);  // 142 m, whatever the caller said (K 8928)
			if (a_send) {
				SendOrderEvent(a_order, a_reason, a_flag);
			}
		}

		void AllOrderSlavesAndSlavers(const std::string& a_order, const std::string& a_reason, bool a_flag, float a_distance)  // K 8869
		{
			if (Toggle("menuSlavers")) {
				AllOrderSlavers(a_order, a_reason, a_flag, a_distance, false);
			}
			AllOrderSlaves(a_order, a_reason, a_flag, a_distance, false);
			SendOrderEvent(a_order, a_reason, a_flag);
		}

		void AllOrderBags(const std::string& a_order, const std::string& a_reason, bool a_flag, float a_distance, bool a_send)  // K 8799 / 8773
		{
			int n = 0;
			for (auto* a : Captives()) {
				auto object = ActorScript(a);
				auto* prop = object ? object->GetProperty("the_bag_iam_in") : nullptr;
				auto* bag = prop && prop->IsObject() ? prop->Unpack<RE::TESObjectREFR*>() : nullptr;
				if (!bag) {
					continue;
				}
				// DOMCore.IsObjectWithPlayer: a sack carried in an inventory has no 3D and is not ordered (as DoM)
				if (bag->Is3DLoaded() && Together(bag, Player(), a_distance)) {
					GroupOrderFlag(a);
					RegisterForOrder(a, Player(), a_order, a_reason, a_flag);
					++n;
				}
			}
			logger::info("keys: bag order {} to {} slave(s)", a_order, n);
			if (a_send) {
				SendOrderEvent(a_order, a_reason, a_flag);
			}
		}

		// --- the group pose and restraint menus (K 5494-5592, 8306-8728) ---
		std::string PoseOfList(std::string_view a_key)  // DOM_Animator.Get<kind>Pose(None): DoM's generic pose of the list
		{
			return Animator::PoseFromList(a_key, -1, "");
		}

		void AllPoseMenu()  // K 5494
		{
			Show("DOMSlavePoseMessage", PoseWheel(false), [](int idx) {
				static constexpr const char* keys[] = { "DoChair", "DoLight", "DoFlowers", "DoDrinks", "DoCute", "DoDance", "DoMusic" };
				static constexpr const char* lists[] = { "DOMPoseChair", nullptr, "DOMPoseFlowers", "DOMPoseDrinks", "DOMPoseCute", "DOMPoseDance", "DOMPoseMusic" };
				if (idx == 7) {
					AllSexyPoseMenu();
					return;
				}
				if (idx < 0 || idx > 6) {
					return;
				}
				std::string key = keys[idx], pose;
				if (Toggle("GroupSamePose") && lists[idx]) {
					key = "DoPose";
					pose = PoseOfList(lists[idx]);
				}
				AllOrderSlaves(key, pose, false, 10000.0f);
				if (Toggle("menuPAH")) {
					PahCall("AllPose", { VI(idx) });
				}
			});
		}

		void AllSexyPoseMenu()  // K 5541
		{
			Show("DOMSlaveSexyPoseMessage", PoseWheel(true), [](int idx) {
				static constexpr const char* keys[] = { "DoSubmissive", "DoAssPresentation", "DoBreastPresentation", "DoPussyPresentation", "DoCute", "DoDance", "DoMusic" };
				static constexpr const char* lists[] = { "DOMPoseSubmissive", "DOMPoseFemaleAss", "DOMPoseFemaleBreast", "DOMPoseFemalePussy", "DOMPoseCute", "DOMPoseDance",
					"DOMPoseMusic" };
				if (idx == 7) {
					AllPoseMenu();
					return;
				}
				if (idx < 0 || idx > 6) {
					return;
				}
				// DoM bug, fixed: every choice was sent twice - once by name, then again as the_key (or DoPose) (K 5546-5588)
				std::string key = keys[idx], pose;
				if (Toggle("GroupSamePose")) {
					key = "DoPose";
					pose = PoseOfList(lists[idx]);
				}
				AllOrderSlaves(key, pose, false, 10000.0f);
				if (Toggle("menuPAH")) {
					PahCall("AllPose", { VI(7) });
				}
			});
		}

		std::string TieupPoseByIndex(int a_index)  // DOM_Animator.GetTieup<kind>(None) for the group's pose choice (K 7712)
		{
			static constexpr const char* lists[] = { "DOMTiedUpKneeling", "DOMTiedUpStanding", "DOMTiedUpLaying", "DOMTiedUpHogtied", "DOMTiedUpHanging",
				"DOMTiedUpHandsBehindBack", "DOMTiedUpHeadDown" };
			if (a_index >= 0 && a_index < 7) {
				return Animator::PoseFromList(lists[a_index], -1, "");
			}
			return Animator::PoseFromList(lists[Mind::RandomInt(0, 6)], -1, "");
		}

		std::string PoseAtIndex(std::string_view a_key, int a_index)  // DOM_Animator.Get<kind>AnimationByIndex
		{
			const auto& list = Animator::List(a_key);
			if (list.empty()) {
				return "IdleHandsBehindBack";
			}
			return list[a_index >= 0 && static_cast<std::size_t>(a_index) < list.size() ? static_cast<std::size_t>(a_index) : 0];
		}

		// one restraint of the group menus: the order by name, the pose chosen when GroupChoicePose is on
		void GroupRestraint(const std::string& a_event, const char* a_message, std::string_view a_list, bool a_tieup, bool a_cage)
		{
			if (!Toggle("GroupChoicePose")) {
				AllOrderSlaves(a_event);
				return;
			}
			const bool random = Toggle("GroupChoiceRandom");
			Pick       then = [a_event, list = std::string(a_list), a_tieup, a_cage, random](int itype) {
				if (itype < 0) {
					return;
				}
				if (itype == 7 && random) {
					AllOrderSlaves(a_event);
					return;
				}
				const auto pose = a_tieup ? TieupPoseByIndex(itype) : PoseAtIndex(list, itype);
				const bool cuffs = a_cage && (itype == 1 || itype >= 3);  // K 8131 GetDOMCageNeedsCuffs
				AllOrderSlaves(a_event, pose, cuffs);
			};
			if (a_tieup) {
				TieUpChoiceWheel(random, std::move(then));
			} else {
				PoseChoice(a_message, a_list, random, std::move(then));
			}
		}

		std::string ExtraEvent(bool a_gag, bool a_blind)
		{
			return a_gag && a_blind ? "GagAndBlindfold" : a_gag ? "AndGag" : a_blind ? "AndBlindfold" : "";
		}

		void AllTieUpMenu(bool a_gag, bool a_blind)  // K 8502 / 8306
		{
			Wheel w;
			for (int i = 0; const char* t : { "Tie-up ", "Chains ", "Post ", "Cage ", "Restrain ", "Gag/Plug ", "Blindfold ", "Cuffs " }) {
				Set(w, i++, t);
			}
			const auto extra = ExtraEvent(a_gag, a_blind);
			Show("DOMGroupTieupMessage", w, [extra, a_gag, a_blind](int t) {
				switch (t) {
				case 0: GroupRestraint("TieUp" + extra, nullptr, "", true, false); break;
				case 1: GroupRestraint("Chain" + extra, "DOMSlaveChainsMessage", "DOMTiedUpChained", false, false); break;
				case 2: GroupRestraint("Post" + extra, "DOMSlavePostMessage", "DOMTiedUpPost", false, false); break;
				case 3: GroupRestraint("Cage" + extra, "DOMSlaveCageMessage", "DOMTiedUpCaged", false, true); break;
				case 4: AllRestrainMenu(a_gag, a_blind); break;
				case 5:
					{
						Wheel p;
						for (int i = 0; const char* n : { "Gag ", "Ball gag ", "Ring gag ", "Log bit ", "Vaginal plug", "Anal plug", "Remove gag ", "Remove plugs " }) {
							Set(p, i++, n);
						}
						Show("DOMGroupPlugsMessage", p, [](int i) {
							if (i >= 0 && i < 4) {
								AllOrderSlaves("AddGag", std::to_string(i + 1));
							} else if (i == 4) {
								AllOrderSlaves("AddPlugVaginal");
							} else if (i == 5) {
								AllOrderSlaves("AddPlugAnal");
							} else if (i == 6) {
								AllOrderSlaves("RemoveGag");
							} else if (i == 7) {
								AllOrderSlaves("RemovePlug");
							}
						});
					}
					break;
				case 6:
					{
						Wheel p;
						for (int i = 0; const char* n : { "Blindfold ", "Blindfold ", "Blindfold ", "Hood ", "Hood ", "Hood ", "Remove ", "Random " }) {
							Set(p, i++, n);
						}
						Show("DOMGroupBlindfoldMessage", p, [](int i) {
							if (i >= 0 && i < 6) {
								AllOrderSlaves("AddBlindfold", std::to_string(i + 1));
							} else if (i == 6) {
								AllOrderSlaves("RemoveBlindfold");
							} else if (i == 7) {
								AllOrderSlaves("AddBlindfold", "random");
							}
						});
					}
					break;
				case 7:
					{
						Wheel p;
						for (int i = 0; const char* n : { "Cuffs back", "Cuffs front", "Cuffs crossed", "Cuffs box tied", "Random ", "Uncuff ", "Yoke ", "Armbinder " }) {
							Set(p, i++, n);
						}
						Show("DOMGroupCuffsMessage", p, [](int i) {
							static constexpr const char* orders[] = { "AddCuffsBack", "AddCuffsFront", "AddCuffsCrossed", "AddCuffsBoxTied", "AddCuffs", "RemoveCuffs", "AddYoke",
								"AddArmbinder" };
							if (i >= 0 && i < 8) {
								AllOrderSlaves(orders[i]);
							}
						});
					}
					break;
				default: break;
				}
			});
		}

		void AllRestrainMenu(bool a_gag, bool a_blind)  // K 8617 / 8345
		{
			Wheel w;
			for (int i = 0; const char* t : { "Tie-up ", "Chains ", "Post ", "Cage ", "Cross ", "Pillory ", "Wheel ", "Go back " }) {
				Set(w, i++, t);
			}
			const auto extra = ExtraEvent(a_gag, a_blind);
			Show("DOMGroupRestrainMessage", w, [extra, a_gag, a_blind](int t) {
				switch (t) {
				case 0: GroupRestraint("TieUp" + extra, nullptr, "", true, false); break;
				case 1: GroupRestraint("Chain" + extra, "DOMSlaveChainsMessage", "DOMTiedUpChained", false, false); break;
				case 2: GroupRestraint("Post" + extra, "DOMSlavePostMessage", "DOMTiedUpPost", false, false); break;
				case 3: GroupRestraint("Cage" + extra, "DOMSlaveCageMessage", "DOMTiedUpCaged", false, true); break;
				case 4: GroupRestraint("Cross" + extra, "DOMSlaveCrossMessage", "DOMTiedUpCross", false, false); break;
				case 5: GroupRestraint("Pillory" + extra, "DOMSlavePilloryMessage", "DOMTiedUpPillory", false, false); break;
				case 6: GroupRestraint("Wheel" + extra, "DOMSlaveWheelMessage", "DOMTiedUpWheel", false, false); break;
				case 7: AllTieUpMenu(a_gag, a_blind); break;
				default: break;
				}
			});
		}

		// ============================================================================ the hot keys (K 465)
		void BindKeys()
		{
			const auto key = [](const char* a_setting, std::function<void(bool)> a_fn) {
				std::string setting = a_setting;
				Input::Bind(a_setting, [setting, fn = std::move(a_fn)](bool a_mod) {
					// modifierKeyDefault (K 474): with a default modifier set, nothing works without one of the two
					if (Settings::Int("modifierkeydefault") > 0 && !a_mod) {
						return;
					}
					g_currentKey = Settings::Int(setting);
					fn(a_mod);
				});
			};
			const auto target = [] { return CrosshairActor(); };
			key("personalitykey", [=](bool m) { Traits(target(), !m); });
			key("feelingskey", [=](bool m) { Feelings(target(), !m); });
			key("statuskey", [=](bool m) { Keys(m ? "DOMDOMood" : "DOMDoStatus", { V(target()) }); });
			key("moodkey", [=](bool m) { Keys(m ? "DOMDoStatus" : "DOMDOMood", { V(target()) }); });
			const auto follow = [](bool a_all) {
				AllOrderSlavesAndSlavers(a_all ? "Follow" : "FollowIfPosing");
				if (Toggle("menuPAH")) {
					PahCall(a_all ? "AllFollow" : "AllFollowIfPosing", {});
				}
			};
			key("followkey", [=](bool m) { follow(m); });
			key("followallkey", [=](bool m) { follow(!m); });
			key("praisekey", [=](bool m) { Keys(m ? "DOMDoScold" : "DOMDoPraise", { V(target()) }); });
			key("scoldkey", [=](bool m) { Keys(m ? "DOMDoPraise" : "DOMDoScold", { V(target()) }); });
			key("punishkey", [=](bool m) { PunishWith(target(), m ? "choke" : "public humiliation"); });
			key("chokekey", [=](bool m) { PunishWith(target(), m ? "public humiliation" : "choke"); });
			const auto attention = [](bool a_kneel) {
				AllOrderSlaves(a_kneel ? "Kneel" : "Attention");
				if (Toggle("menuPAH")) {
					PahCall(a_kneel ? "AllKneel" : "AllAttention", {});
				}
			};
			key("kneelkey", [=](bool m) { attention(!m); });
			key("attentionkey", [=](bool m) { attention(m); });
			key("menu0key", [=](bool m) { m ? CallMenu(target()) : CallSlaveMenu(target()); });
			key("menu1key", [=](bool m) { m ? StatusMenu(target()) : OrderMenu(target()); });
			key("menu2key", [=](bool m) { m ? TrainingMenu(target()) : AbuseMenu(target()); });
			key("menu3key", [=](bool m) { m ? OrderMenu(target()) : StatusMenu(target()); });
			key("menu4key", [=](bool m) { m ? AbuseMenu(target()) : TrainingMenu(target()); });
			key("menu5key", [](bool m) { m ? AllStatusMenu() : AllOrderMenu(); });
			key("menu6key", [](bool m) { m ? AllOrderMenu() : AllStatusMenu(); });
			key("menu9key", [](bool m) { m ? AllTrainingMenu() : AllAbuseMenu(); });
			key("menu10key", [](bool m) { m ? AllAbuseMenu() : AllTrainingMenu(); });
			// menu7 / menu8 (K 641): the trainer menus, only on a slaver under the crosshair
			key("menu7key", [=](bool m) {
				if (auto* t = target(); IsASlaverNotPlayer(t)) {
					m ? TrainerAbuseMenu(t) : TrainerManagementMenu(t);
				}
			});
			key("menu8key", [=](bool m) {
				if (auto* t = target(); IsASlaverNotPlayer(t)) {
					m ? TrainerManagementMenu(t) : TrainerAbuseMenu(t);
				}
			});
			key("baginkey", [=](bool m) { m ? TakeOutOfBag(Player(), CrosshairSack(), Toggle("TieupWhenUnBagToggle"), true) : BagOrder(target()); });
			key("bagoutkey", [=](bool m) { m ? BagOrder(target()) : TakeOutOfBag(Player(), CrosshairSack(), Toggle("TieupWhenUnBagToggle"), true); });
			key("personalitydigitskey", [=](bool m) { Traits(target(), m); });
			key("feelingsdigitskey", [=](bool m) { Feelings(target(), m); });
			// DoM's OnKeyDown is one if / elseif chain: a key shared with menu7 / menu8 (L by default for both menu7 and
			// leash) opens the trainer menu on a slaver and only otherwise reaches the leash
			const auto trainerKey = [](const char* a_setting, RE::Actor* a_target) {
				const int code = Settings::Int(a_setting);
				return code > 0 && (code == Settings::Int("menu7key") || code == Settings::Int("menu8key")) && IsASlaverNotPlayer(a_target);
			};
			key("leashkey", [=](bool m) {
				auto* t = target();
				if (!trainerKey("leashkey", t)) {
					m ? UnLeashMe(t) : LeashMe(t);
				}
			});
			key("unleashkey", [=](bool m) {
				auto* t = target();
				if (!trainerKey("unleashkey", t)) {
					m ? LeashMe(t) : UnLeashMe(t);
				}
			});
			key("comekey", [=](bool m) { Keys(m ? "DOMDoFixMe" : "DOMDoAllowOrgasm", { V(target()) }); });
			key("fixmekey", [=](bool m) { Keys(m ? "DOMDoAllowOrgasm" : "DOMDoFixMe", { V(target()) }); });
			key("actionkey", [=](bool m) { m ? (void)Keys("DOMDoOpenDiary", { V(target()) }) : Action(target()); });
			key("diarykey", [=](bool m) { m ? Action(target()) : (void)Keys("DOMDoOpenDiary", { V(target()) }); });
			const auto freeCam = [] {  // DOM_Anim.SetFreeCamera(!DOM_Anim.doFreeCamera)
				auto*      home = Forms::Home("DOM_Animator");
				auto       object = home ? BoundObject(Vm::HandleOf(home), "DOM_Animator") : nullptr;
				auto*      prop = object ? object->GetProperty("doFreeCamera") : nullptr;
				const bool on = prop && prop->IsBool() && prop->GetBool();
				Script("DOM_Animator", "SetFreeCamera", { VB(!on) });
			};
			const auto testPose = [=] {
				if (auto* t = target(); t && !Fleeing(t) && HasAlias(t)) {
					DebugHud("Test pose on " + Name(t));
					ActorCall(t, "DoTest", { V(Player()) });
				}
			};
			key("freecamkey", [=](bool m) { m ? testPose() : freeCam(); });
			key("testkey", [=](bool m) { m ? freeCam() : testPose(); });
			// the abduction key is Capture's (its modifier branch, DOMDoFavor, is not there); the favor key is here
			key("favorkey", [=](bool m) {
				if (Sex::IsAnimating(Player())) {
					return;
				}
				auto* t = target();
				m ? (void)Keys("DOMActorAbduction", { V(t) }) : FavorOrder(t);
			});
		}
	}

	// ==================================================================================== public (panel routes)
	void AnimKnockout(RE::Actor* a) { Knockout(a); }
	bool WitnessAlarm(RE::Actor* a_witness, RE::Actor* a_victim) { return WitnessYells(a_witness, a_victim); }
	bool WitnessRescue(RE::Actor* a_victim, bool a_check) { return RescuedByWitness(a_victim, a_check); }
	void MenuKiss(RE::Actor* a) { KissMenu(a); }
	void MenuInspect(RE::Actor* a) { InspectMenu(a); }
	void MenuAttention(RE::Actor* a) { AttentionMenu(a); }
	void MenuDrink(RE::Actor* a) { DrinkMenu(a); }
	bool LeashFramework() { return HasLeash(); }
	void Leash(RE::Actor* a, int a_type)
	{
		if (a && HasLeash()) {
			LeashChoice(a, a_type);
		}
	}
	void MenuBathing(RE::Actor* a) { BathingMenu(a); }
	void MenuSex(RE::Actor* a)
	{
		ExtraTags("");
		SexMenu(a);
	}
	void MenuRape(RE::Actor* a)
	{
		ExtraTags("");
		RapeMenu(a);
	}
	void MenuFollowTarget(RE::Actor* a) { FollowTarget(a); }
	void Favor(RE::Actor* a) { FavorOrder(a); }
	void PutInBag(RE::Actor* a) { BagOrder(a); }
	void SetOrgasmStatus(RE::Actor* a) { Keys("DOMDoSetOrgasmStatus", { V(a) }); }
	void GroupMenu(int a_which)
	{
		switch (a_which) {
		case 0: AllOrderMenu(); break;
		case 1: AllStatusMenu(); break;
		case 2: AllAbuseMenu(); break;
		case 3: AllTrainingMenu(); break;
		case 4: AllClothesMenu(); break;
		case 5: AllUpkeepingMenu(); break;
		case 6: AllAttentionMenu(); break;
		default: break;
		}
	}

	void OnGame()
	{
		++g_menu.generation;
		g_menu.open = false;
		g_select.fill(0);
		g_selectPunish.fill("");
		g_selectPraise.fill("");
		g_extraTags.clear();
		g_previousTarget = 0;
		g_currentKey = -1;
	}

	// ======================================================================================== the natives
	void Define()
	{
		const auto K = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Keys", a_fn, std::move(a_handler)); };
		const auto A0 = [](C& c) { return c.Arg<RE::Actor*>(0); };

		// --- properties and plumbing ---
		K("get:selectArray", [](C& c) { c.ReturnDefault(); });  // DOM_Actor[]: read by DOM_Keys only, which is native (g_select)
		K("get:selectPraiseReason", [](C& c) { c.Return(std::vector<std::string>(g_selectPraise.begin(), g_selectPraise.end())); });
		K("get:selectPunishmentReason", [](C& c) { c.Return(std::vector<std::string>(g_selectPunish.begin(), g_selectPunish.end())); });
		K("Initialize", [](C&) { logger::info("keys: DOM_Keys.Initialize - the hot keys and menus are native"); });  // K 207
		// K 292 / 421 / 11000-11045: keys are read natively (Input), the tie-up events are function calls here
		for (const char* name : { "registerKeys", "refreshKeys", "RegisterForTieupAnimationEvent", "UnRegisterForTieupAnimationEvent", "RegisterForUntieAnimationEvent",
				 "UnRegisterForUntieAnimationEvent" }) {
			Shim::Quiet("DOM_Keys", name);
		}
		K("HudNotification", [](C& c) { Hud(c.Arg<std::string>(0)); });
		K("LogInfo", [](C& c) { logger::info("DOM_Keys: {}", c.Arg<std::string>(0)); });
		K("LogTrace", [](C& c) {
			if (Verbose()) {
				logger::info("DOM_Keys: {}", c.Arg<std::string>(0));
			}
		});
		K("LogAnim", [](C& c) {
			if (Toggle("VerboseAnim")) {
				logger::info("DOM_Keys:Animation: {}", c.Arg<std::string>(0));
			}
		});
		K("ClearAliases", [](C& c) {  // K 236
			auto*      a = c.Arg<RE::Actor*>(0);
			auto*      quest = Forms::Home("DOM_Keys");
			for (const auto id : Forms::PropAliasIDs("DOM_Keys", "SlaveSelectTarget")) {
				if (auto* alias = AliasById(quest, id); alias && a && alias->GetActorReference() == a) {
					Vm::CallNative(alias, "Clear", Vm::Callback{});
				}
			}
			for (auto& s : g_select) {
				if (s == IdOf(a)) {
					s = 0;
				}
			}
		});
		K("GetCurrentCrosshairActor", [](C& c) { c.Return(CrosshairActor()); });
		K("GetCurrentCrosshairBurlapSack", [](C& c) {
			auto* sack = CrosshairSack();
			c.ReturnScript(sack ? BoundObject(Vm::HandleOf(sack), "DOM_BurlapSack") : nullptr);
		});
		K("isADOMSlave", [](C& c) { c.Return(IsDOMSlave(c.Arg<RE::Actor*>(0))); });
		K("isADOMTrainer", [](C& c) { c.Return(IsDOMTrainer(c.Arg<RE::Actor*>(0))); });
		K("isADOMActor", [](C& c) { c.Return(IsDOMActor(c.Arg<RE::Actor*>(0))); });
		K("IsAlreadySelected", [](C& c) { c.Return(Selected(ScriptActor(c, 0))); });
		K("ClearPunishmentReasons", [](C&) { g_selectPunish.fill(""); });
		K("ClearPraiseReasons", [](C&) { g_selectPraise.fill(""); });
		K("AlreadyInPunishmentReasons", [](C& c) {
			const auto r = c.Arg<std::string>(0);
			c.Return(!r.empty() && std::ranges::find(g_selectPunish, r) != g_selectPunish.end());
		});
		K("AlreadyInPraiseReasons", [](C& c) {
			const auto r = c.Arg<std::string>(0);
			c.Return(!r.empty() && std::ranges::find(g_selectPraise, r) != g_selectPraise.end());
		});
		K("GetThreatenReasonByIndex", [](C& c) { c.Return(ThreatenReason(c.Arg<std::int32_t>(0), c.Arg<std::int32_t>(1))); });
		K("GetDOMCageNeedsCuffs", [](C& c) {  // K 8131
			const int t = c.Arg<std::int32_t>(0);
			c.Return(t == 1 || t >= 3);
		});
		K("GetDOMTieupChoiceMenu", [](C& c) { c.Return(TieupPoseByIndex(c.Arg<std::int32_t>(1))); });     // K 7712
		K("GetDOMTieupChoiceMenuNPC", [](C& c) { c.Return(TieupPoseByIndex(c.Arg<std::int32_t>(1))); });  // K 7673
		K("FillKnownKinkTags", [](C& c) { c.Return(KnownKinkTags(ScriptActor(c, 0))); });

		// --- the fragments' entry points (DOMMagicAbuseMenu, DOMSlavePunishNotRespectful, DOMSlaveDrink*, DOMSlaveGrab*,
		//     DOMSlaveOrderLeash / UnLeash, DOMNPCHug, DOMNPCInBag / DOMSlavePutInBag / the interaction perk, the body bag
		//     perk, DOMSlaveKissVampire) ---
		K("DOMDoCallMenu", [A0](C& c) { CallMenu(A0(c)); });
		K("DOMDoChoke", [A0](C& c) { PunishWith(A0(c), "choke"); });                        // K 5095
		K("DOMSetExample", [A0](C& c) { PunishWith(A0(c), "public humiliation"); });       // K 5091
		K("DOMDoDrink", [A0](C& c) { Drink(A0(c), c.Arg<std::string>(1)); });
		K("DOMDoGrab", [A0](C& c) { Grab(A0(c), c.Arg<std::string>(1)); });
		K("DOMDoVampireKiss", [A0](C& c) { VampireKiss(A0(c)); });
		K("DOMDoNPCPlayerHug", [A0](C& c) { Hug(A0(c)); });
		K("DOMDoLeash", [A0](C& c) { DoLeash(A0(c), c.Arg<std::int32_t>(1), c.Arg<RE::Actor*>(2)); });
		K("DOMDoUnleash", [A0](C& c) { Unleash(A0(c)); });
		K("DOMDoLeashMe", [A0](C& c) { LeashMe(A0(c)); });
		K("DOMDoUnLeashMe", [A0](C& c) { UnLeashMe(A0(c)); });
		K("DOMDoLeashMenu", [A0](C& c) { LeashMenu(A0(c)); });
		K("DOMDoAttachLeash", [A0](C& c) { AttachLeash(A0(c), c.Arg<std::int32_t>(1), c.Arg<RE::Actor*>(2)); });
		K("DOMDoPutInBag", [A0](C& c) { BagOrder(A0(c)); });
		K("DOMDoPutInBagActor", [A0](C& c) { PutInBagActor(A0(c), c.Arg<RE::Actor*>(1), c.Arg<bool>(2), false); });
		K("DOMDoPutInBagInPlace", [A0](C& c) { PutInBagActor(A0(c), c.Arg<RE::Actor*>(1), false, true); });
		K("DOMDoTakeOutOfBag", [A0](C& c) { TakeOutOfBag(A0(c), ScriptRef(c, 1), c.Arg<bool>(2), c.ArgCount() < 4 || c.Arg<bool>(3)); });
		K("DOMPickUpBag", [A0](C& c) {  // K 11174
			if (auto* who = A0(c); who) {
				if (auto* sack = ScriptRef(c, 1)) {
					who->PickUpObject(sack, 1);
				}
			}
		});
		K("DOMDoSackMenu", [](C& c) { SackMenu(ScriptRef(c, 0)); });

		// --- the menus a key, a fragment or another menu opens ---
		K("DOMDoCallSlaveMenu", [A0](C& c) { CallSlaveMenu(A0(c)); });
		K("DOMDoCallTrainerMenu", [A0](C& c) { CallTrainerMenu(A0(c)); });
		K("DOMDoCallSlaverMenu", [A0](C& c) { CallSlaverMenu(A0(c)); });
		K("DOMDoCallNPCMenu", [A0](C& c) { CallNPCMenu(A0(c)); });
		K("DOMDoCallGroupMenu", [](C&) { CallGroupMenu(); });
		K("DOMDoOrderMenu", [A0](C& c) { OrderMenu(A0(c)); });
		K("DOMDoAbuseMenu", [A0](C& c) { AbuseMenu(A0(c)); });
		K("DOMDoNPCAbuseMenu", [A0](C& c) { NPCAbuseMenu(A0(c)); });
		K("DOMDoStatusMenu", [A0](C& c) { StatusMenu(A0(c)); });
		K("DOMDoTrainingMenu", [A0](C& c) { TrainingMenu(A0(c)); });
		K("DOMDoNPCTrainingMenu", [A0](C& c) { NPCTrainingMenu(A0(c)); });
		K("DOMDoAttentionMenu", [A0](C& c) { AttentionMenu(A0(c)); });
		K("DOMDoNPCMenu", [A0](C& c) { NPCMenu(A0(c)); });
		K("DOMDoNPCSlaveMenu", [A0](C& c) { NPCSlaveMenu(A0(c)); });
		K("DOMDoClothesMenu", [A0](C& c) { ClothesMenu(A0(c)); });
		K("DOMDoTieUpMenu", [A0](C& c) { TieUpMenu(A0(c)); });
		K("DOMDoRestrainMenu", [A0](C& c) { RestrainMenu(A0(c)); });
		K("DOMDoPlugsMenu", [A0](C& c) { PlugsMenu(A0(c)); });
		K("DOMDoBlindfoldMenu", [A0](C& c) { BlindfoldMenu(A0(c)); });
		K("DOMDoCuffsMenu", [A0](C& c) { CuffsMenu(A0(c)); });
		K("DOMDoPunishingMenu", [A0](C& c) { PunishingMenu(A0(c)); });
		K("DOMDoPraisingMenu", [A0](C& c) { PraisingMenu(A0(c)); });
		K("DOMDoThreatenMenu", [A0](C& c) { ThreatenMenu(A0(c)); });
		K("DOMDoPromiseMenu", [A0](C& c) { PromiseMenu(A0(c)); });
		K("DOMDoComfortMenu", [A0](C& c) { ComfortMenu(A0(c)); });
		K("DOMDoFlatterMenu", [A0](C& c) { FlatterMenu(A0(c)); });
		K("DOMDoInsultMenu", [A0](C& c) { InsultMenu(A0(c)); });
		K("DOMDoInspectMenu", [A0](C& c) { InspectMenu(A0(c)); });
		K("DOMDoKissMenu", [A0](C& c) { KissMenu(A0(c)); });
		K("DOMDoUpkeeping", [A0](C& c) { UpkeepingMenu(A0(c)); });
		K("DOMDoDrinkThis", [A0](C& c) { DrinkMenu(A0(c)); });
		K("DOMDoSexMenu", [A0](C& c) { SexMenu(A0(c)); });
		K("DOMDoRapeMenu", [A0](C& c) { RapeMenu(A0(c)); });
		K("DOMDoKinkyMenu", [](C& c) { KinkyMenu(ScriptActor(c, 0), c.Arg<bool>(1)); });
		K("DOMDoKinkyJobsMenu", [](C& c) { KinkyJobsMenu(ScriptActor(c, 0), c.Arg<bool>(1)); });
		K("DOMDoFollowMenu", [A0](C& c) { FollowMenu(A0(c)); });
		K("DOMDoFollowMenu2", [A0](C& c) { FollowMenu2(A0(c)); });
		K("DOMDoStandMenu", [A0](C& c) { StandMenu(A0(c)); });
		K("DOMDoWaitMenu", [A0](C& c) { WaitMenu(A0(c)); });
		K("DOMDoWaitMenu2", [A0](C& c) { WaitMenu2(A0(c)); });
		K("DOMDoTrainerManagementMenu", [A0](C& c) { TrainerManagementMenu(A0(c)); });
		K("DOMDoTrainerAbuseMenu", [A0](C& c) { TrainerAbuseMenu(A0(c)); });
		K("DOMDoAddTraineeMenu", [A0](C& c) {  // K 10120
			if (auto* t = A0(c); t && HasAlias(t)) {
				TraineeSelect(t, For(t, [](RE::Actor* x, int i) {
					if (auto* s = SelectedAt(i)) {
						ActorCall(s, "SetTrainer", { VO(ActorScript(x)) });
					}
				}),
					true);
			}
		});
		K("DOMDoUnloadTraineeMenu", [A0](C& c) {  // K 10138
			if (auto* t = A0(c); t && HasAlias(t)) {
				TraineeSelect(t, [](int i) {
					if (auto* s = SelectedAt(i)) {
						ActorCall(s, "SeparateFromTrainer", {});
					}
				},
					false);
			}
		});
		K("DOMDoMasturbateTrainees", [A0](C& c) { ActorCall(A0(c), "MasturbateTrainees", {}); });  // K 10178
		K("DOMDoTieupTrainees", [A0](C& c) { ActorCall(A0(c), "SecureTrainees", {}); });           // K 10189
		K("DOMDoRapeTrainees", [A0](C& c) { ActorCall(A0(c), "EnterTrainSexTrainees", {}); });     // K 10244
		K("DOMDoOrgyTrainees", [A0](C& c) { ActorCall(A0(c), "EnterTrainOrgy", {}); });            // K 10255

		// the restraint choices (K 3722-3794, 7751, 8098-8179)
		K("DOMTieUp", [A0](C& c) { TieUpChoice(A0(c), c.Arg<bool>(1), c.Arg<bool>(2)); });
		K("DOMChains", [A0](C& c) { ChainsChoice(A0(c), c.Arg<bool>(1), c.Arg<bool>(2)); });
		K("DOMPost", [A0](C& c) { PostChoice(A0(c), c.Arg<bool>(1), c.Arg<bool>(2)); });
		K("DOMCage", [A0](C& c) { CageChoice(A0(c), c.Arg<bool>(1), c.Arg<bool>(2)); });
		K("DOMCross", [A0](C& c) { CrossChoice(A0(c), c.Arg<bool>(1), c.Arg<bool>(2)); });
		K("DOMPillory", [A0](C& c) { PilloryChoice(A0(c), c.Arg<bool>(1), c.Arg<bool>(2)); });
		K("DOMWheel", [A0](C& c) { WheelChoice(A0(c), c.Arg<bool>(1), c.Arg<bool>(2)); });

		// the group menus and orders (K 1987-2410, 5494-5659, 6212, 8502-8938)
		K("DOMAllStatusMenu", [](C&) { AllStatusMenu(); });
		K("DOMAllOrderMenu", [](C&) { AllOrderMenu(); });
		K("DOMAllAbuseMenu", [](C&) { AllAbuseMenu(); });
		K("DOMAllTrainingMenu", [](C&) { AllTrainingMenu(); });
		K("DOMAllAttentionMenu", [](C&) { AllAttentionMenu(); });
		K("DOMAllUpkeepingMenu", [](C&) { AllUpkeepingMenu(); });
		K("DOMAllPoseMenu", [](C&) { AllPoseMenu(); });
		K("DOMAllSexyPoseMenu", [](C&) { AllSexyPoseMenu(); });
		K("DOMAllThreatenMenu", [](C&) { AllThreatenMenu(); });
		K("DOMAllPromiseMenu", [](C&) { AllPromiseMenu(); });
		K("DOMAllClothesMenu", [](C&) { AllClothesMenu(); });
		K("DOMAllTieUpMenu", [](C& c) { AllTieUpMenu(c.Arg<bool>(0), c.Arg<bool>(1)); });
		K("DOMAllRestrainMenu", [](C& c) { AllRestrainMenu(c.Arg<bool>(0), c.Arg<bool>(1)); });
		K("DOMAllGagAndBlindfoldMenu", [](C&) { AllGagAndBlindfoldMenu(); });
		const auto S = [](C& c, std::size_t i) { return c.Arg<std::string>(i); };
		const auto F = [](C& c, std::size_t i, float a_default) { return c.ArgCount() > i ? c.Arg<float>(i) : a_default; };
		K("DOMAllOrderSlaves", [S, F](C& c) { AllOrderSlaves(S(c, 0), S(c, 1), c.Arg<bool>(2), F(c, 3, 3000.0f), c.Arg<bool>(4)); });
		// the default manager is the only one here (DOM02): DOMAllOrderDefault* = DOMAllOrder* without the extra managers
		K("DOMAllOrderDefaultSlaves", [S, F](C& c) { AllOrderSlaves(S(c, 0), S(c, 1), c.Arg<bool>(2), F(c, 3, 3000.0f), c.Arg<bool>(4)); });
		K("DOMAllOrderSlavers", [S, F](C& c) { AllOrderSlavers(S(c, 0), S(c, 1), c.Arg<bool>(2), F(c, 3, 10000.0f), c.Arg<bool>(4)); });
		K("DOMAllOrderSlavesAndSlavers", [S, F](C& c) { AllOrderSlavesAndSlavers(S(c, 0), S(c, 1), c.Arg<bool>(2), F(c, 3, 10000.0f)); });
		K("DOMAllOrderBags", [S, F](C& c) { AllOrderBags(S(c, 0), S(c, 1), c.Arg<bool>(2), F(c, 3, 3000.0f), c.Arg<bool>(4)); });
		K("DOMAllOrderDefaultBags", [S, F](C& c) { AllOrderBags(S(c, 0), S(c, 1), c.Arg<bool>(2), F(c, 3, 3000.0f), c.Arg<bool>(4)); });
		K("DOMRegisterForOrder", [S](C& c) {
			if (auto* a = ScriptActor(c, 0)) {
				RegisterForOrder(a, c.Arg<RE::TESForm*>(1), S(c, 2), S(c, 3), c.Arg<bool>(4));
			}
		});

		// --- single orders (K 4801-6832) ---
		K("DOMDoRipOff", [A0](C& c) { RipOff(A0(c)); });
		K("DOMDoUndress", [A0](C& c) { Undress(A0(c), false); });
		K("DOMDoUndressAll", [A0](C& c) { Undress(A0(c), true); });
		K("DOMDoStrip", [A0](C& c) { Strip(A0(c), false); });
		K("DOMDoStripAll", [A0](C& c) { Strip(A0(c), true); });
		K("DOMDoBeNaked", [A0](C& c) { BeNaked(A0(c)); });
		K("DOMDoWearAll", [A0](C& c) { WearAll(A0(c)); });
		K("DOMDoHoldWeapons", [A0](C& c) { HoldWeapons(A0(c)); });
		K("DOMDoWearArmor", [A0](C& c) { WearArmor(A0(c)); });
		K("DOMDoFavor", [A0](C& c) { FavorOrder(A0(c)); });
		K("DOMDoAction", [A0](C& c) { Action(A0(c)); });
		K("DOMDoActionActor", [A0, S](C& c) { ActionActor(A0(c), S(c, 1), S(c, 2), c.Arg<bool>(3)); });
		K("DOMDoActionGroup", [S](C& c) { AllOrderSlaves(S(c, 0), S(c, 1), c.Arg<bool>(2)); });  // K 6610
		K("DOMDoTestPose", [A0](C& c) {  // K 6622
			if (auto* t = A0(c); t && !Fleeing(t) && HasAlias(t)) {
				DebugHud("Test pose on " + Name(t));
				ActorCall(t, "DoTest", { V(Player()) });
			}
		});
		K("SpecialReset", [A0](C& c) { SpecialReset(A0(c)); });
		K("DOMDoNPCTraitsVerbose", [A0](C& c) { Traits(A0(c), true); });
		K("DOMDoNPCTraits", [A0](C& c) { Traits(A0(c), false); });
		K("DOMDoNPCFeelingsVerbose", [A0](C& c) { Feelings(A0(c), true); });
		K("DOMDoNPCFeelings", [A0](C& c) { Feelings(A0(c), false); });
		// K 6419 / 6431: DoM's bone test on a slot (MoveBone "R Breast03" 0 / 1)
		K("DOMDOMoveBone", [A0](C& c) {
			if (auto* t = A0(c); t && HasAlias(t)) {
				DebugHud("Move bone for " + Name(t));
				ActorCall(t, "MoveBone", { VS("R Breast03"), VF(0.0f) });
			}
		});
		K("DOMDOMorph", [A0](C& c) {
			if (auto* t = A0(c); t && HasAlias(t)) {
				DebugHud("Move bone for " + Name(t));
				ActorCall(t, "MoveBone", { VS("R Breast03"), VF(1.0f) });
			}
		});
		K("DOMDoNPCBathClient", [A0](C& c) { Interact("Interact_BathClient", { V(A0(c)), VNone(), V(c.Arg<RE::Actor*>(1)), VNone() }); });  // K 4265
		K("DOMDoNPCBathActor", [A0](C& c) { Interact("Interact_BathActor", { V(A0(c)), VNone(), V(c.Arg<RE::Actor*>(1)), VNone() }); });    // K 4269
		K("DOMRansomManage", [A0](C& c) { RansomManage(A0(c)); });
		K("DOMDoDismiss", [A0](C& c) { Dismiss(A0(c)); });
		K("DOMDoRecruit", [A0](C& c) { Recruit(A0(c)); });
		K("DOMSetFollowerSandbox", [A0](C& c) { SetFollowerSandbox(A0(c), c.ArgCount() < 2 || c.Arg<bool>(1)); });
		K("DOMDoClearActorSpells", [A0](C& c) { c.Return(static_cast<std::int32_t>(ClearSpells(A0(c), false))); });
		K("DOMDoClearActorBaseSpells", [A0](C& c) { c.Return(static_cast<std::int32_t>(ClearSpells(A0(c), true))); });

		// --- alarms, rolls, animations (K 10268-11063) ---
		K("isRescuedByWitness", [A0](C& c) { c.Return(RescuedByWitness(A0(c), c.Arg<bool>(1))); });
		K("TryActorSendAssaultAlarm", [A0](C& c) { c.Return(ActorAlarm(A0(c))); });
		K("TryFactionSendAssaultAlarm", [](C& c) { c.Return(FactionAlarm(c.Arg<RE::TESFaction*>(0))); });
		K("isOverwhelmed", [A0](C& c) {
			auto* t = A0(c);
			c.Return(t && Overwhelmed(t));
		});
		K("isUnaware", [A0](C& c) {
			auto* t = A0(c);
			c.Return(t && Unaware(t));
		});
		K("Anim_AggressorByString", [A0](C& c) { AggressorAnim(A0(c), c.Arg<std::string>(1)); });
		K("Anim_AggressorReset", [A0](C& c) { AggressorReset(A0(c)); });
		K("Anim_AggressorTieUp", [A0](C& c) { AggressorTieUpAnim(A0(c), false); });
		K("Anim_AggressorUntie", [A0](C& c) { AggressorTieUpAnim(A0(c), true); });
		K("Anim_VictimTieUp", [A0](C& c) { VictimTieUpAnim(A0(c), c.Arg<std::int32_t>(1), c.Arg<std::string>(2)); });
		K("AnimKnockout", [A0](C& c) { Knockout(A0(c)); });
		K("DOMActorCaptureFront", [A0](C& c) { CaptureFront(A0(c), c.Arg<std::string>(1)); });
		K("SendCaptureAnimationEvent", [A0](C& c) { CaptureAnim(A0(c), c.Arg<std::string>(1), c.Arg<bool>(2), c.Arg<bool>(3)); });
		K("SendTieupAnimationEvent", [A0](C& c) { SendTieupAnim(A0(c), c.Arg<std::string>(1), false); });
		K("SendUntieAnimationEvent", [A0](C& c) { SendTieupAnim(A0(c), c.Arg<std::string>(1), true); });
		K("OnTieupAnimation", [](C& c) {
			auto* f = c.Arg<RE::TESForm*>(0);
			OnTieupAnim(f ? f->As<RE::Actor>() : nullptr, c.Arg<std::string>(1), false);
		});
		K("OnUntieAnimation", [](C& c) {
			auto* f = c.Arg<RE::TESForm*>(0);
			OnTieupAnim(f ? f->As<RE::Actor>() : nullptr, c.Arg<std::string>(1), true);
		});
		K("UnequipFeetAndHands", [A0](C& c) { UnequipFeetAndHands(A0(c)); });
		K("AddAndEquipItem", [A0](C& c) { AddAndEquip(A0(c), c.Arg<RE::TESObjectARMO*>(1)); });

		// --- the Show*Menu natives: no caller outside DOM_Keys; each opens its menu and runs the choice as its
		//     DOMDo*Menu caller did, and answers -1 (no choice yet) to a Papyrus caller ---
		const auto M = [](std::string_view a_fn, Shim::Handler a_handler) {
			Shim::On("DOM_Keys", a_fn, [open = std::move(a_handler)](C& c) {
				open(c);
				c.Return(std::int32_t{ -1 });
			});
		};
		M("ShowCallSlaveMenu", [A0](C& c) { CallSlaveMenu(A0(c)); });
		M("ShowCallTrainerMenu", [A0](C& c) { CallTrainerMenu(A0(c)); });
		M("ShowCallSlaverMenu", [A0](C& c) { CallSlaverMenu(A0(c)); });
		M("ShowCallNPCMenu", [A0](C& c) { CallNPCMenu(A0(c)); });
		M("ShowCallGroupMenu", [](C&) { CallGroupMenu(); });
		M("ShowDOMOrderMenu", [A0](C& c) { OrderMenu(A0(c)); });
		M("ShowDOMNPCAbuseMenu", [A0](C& c) { NPCAbuseMenu(A0(c)); });
		M("ShowDOMAbuseMenu", [A0](C& c) { AbuseMenu(A0(c)); });
		M("ShowDOMStatusMenu", [A0](C& c) { StatusMenu(A0(c)); });
		M("ShowDOMTaskMenu", [A0](C& c) { TaskMenu(A0(c)); });
		M("ShowDOMTrainingMenu", [A0](C& c) { TrainingMenu(A0(c)); });
		M("ShowDOMMenuGroupStatus", [](C&) { AllStatusMenu(); });
		M("ShowDOMMenuGroupOrder", [](C&) { AllOrderMenu(); });
		M("ShowDOMMenuGroupAbuse", [](C&) { AllAbuseMenu(); });
		M("ShowDOMMenuGroupTraining", [](C&) { AllTrainingMenu(); });
		M("ShowDoDOMMenuGagAndBlindfold", [](C&) { AllGagAndBlindfoldMenu(); });
		M("ShowDOMAllAttentionMenu", [](C&) { AllAttentionMenu(); });
		M("ShowDOMAllUpkeepingMenu", [](C&) { AllUpkeepingMenu(); });
		M("ShowDOMDoAttentionMenu", [](C&) { logger::info("keys: ShowDOMDoAttentionMenu without a target - nothing to do"); });
		M("ShowDOMPraiseTypeMenu", [](C& c) { PraisingMenu(ScriptActor(c, 0)); });
		M("ShowDOMPraiseKissMenu", [](C&) { logger::info("keys: ShowDOMPraiseKissMenu without a target - nothing to do"); });
		M("ShowDOMPunishmentTypeMenu", [](C& c) { PunishingMenu(ScriptActor(c, 0)); });
		M("ShowDOMPunishmentMenu", [A0](C& c) { PunishingMenu(A0(c)); });
		M("ShowDOMPraiseMenu", [A0](C& c) { PraisingMenu(A0(c)); });
		M("ShowDOMDoThreatenMenu", [A0](C& c) { A0(c) ? ThreatenMenu(A0(c)) : AllThreatenMenu(); });
		M("ShowDOMPoseMenu", [](C&) { AllPoseMenu(); });
		M("ShowDOMSexyPoseMenu", [](C&) { AllSexyPoseMenu(); });
		M("ShowDOMInspectMenu", [](C&) { logger::info("keys: ShowDOMInspectMenu without a target - nothing to do"); });
		M("ShowDOMMasturbateMenu", [](C&) { logger::info("keys: ShowDOMMasturbateMenu without a target - nothing to do"); });
		M("ShowDOMClothesMenu", [A0](C& c) { ClothesMenu(A0(c)); });
		M("ShowDOMAllClothesMenu", [](C&) { AllClothesMenu(); });
		M("ShowDOMSexMenu", [A0](C& c) { c.Arg<bool>(1) ? RapeMenu(A0(c)) : SexMenu(A0(c)); });
		M("ShowDOMNPCMenu", [A0](C& c) { NPCMenu(A0(c)); });
		M("ShowDOMNPCSlaveMenu", [A0](C& c) { NPCSlaveMenu(A0(c)); });
		M("ShowDOMSackMenu", [](C&) {
			if (auto* sack = CrosshairSack()) {
				SackMenu(sack);
			}
		});
		M("ShowDOMKissMenu", [](C&) {
			if (auto* t = CrosshairActor()) {
				KissMenu(t);
			}
		});
		M("ShowDOMTieUpMenu", [](C&) {
			if (auto* t = CrosshairActor()) {
				TieUpMenu(t);
			}
		});
		M("ShowDOMRestrainMenu", [](C&) {
			if (auto* t = CrosshairActor()) {
				RestrainMenu(t);
			}
		});
		M("ShowDOMCuffsMenu", [A0](C& c) { CuffsMenu(A0(c)); });
		M("ShowDOMBlindfoldMenu", [A0](C& c) { BlindfoldMenu(A0(c)); });
		M("ShowDOMPlugsMenu", [A0](C& c) { PlugsMenu(A0(c)); });
		M("ShowDOMKinkyMenu", [](C& c) { KinkyMenu(ScriptActor(c, 0), false); });
		M("ShowDOMKinkyJobsMenu", [](C& c) { KinkyJobsMenu(ScriptActor(c, 0), false); });
		M("ShowDOMDoPromiseMenu", [A0](C& c) { A0(c) ? PromiseMenu(A0(c)) : AllPromiseMenu(); });
		M("ShowDOMDoComfortMenu", [A0](C& c) { ComfortMenu(A0(c)); });
		M("ShowDOMFlatterMenu", [](C&) {
			if (auto* t = CrosshairActor()) {
				FlatterMenu(t);
			}
		});
		M("ShowDOMInsultMenu", [](C&) {
			if (auto* t = CrosshairActor()) {
				InsultMenu(t);
			}
		});
		M("ShowDOMBathingMenu", [A0](C& c) { BathingMenu(A0(c)); });
		M("ShowDOMUpkeepingMenu", [A0](C& c) { UpkeepingMenu(A0(c)); });
		M("ShowDOMDrinkMenu", [](C&) {
			if (auto* t = CrosshairActor()) {
				DrinkMenu(t);
			}
		});
		M("ShowDOMLeashMenu", [A0](C& c) { LeashMenu(A0(c)); });
		M("ShowDOMLeashPlacementMenu", [A0](C& c) { LeashMenu(A0(c)); });
		M("ShowDOMFollowingMenu", [A0](C& c) { FollowMenu(A0(c)); });
		M("ShowDOMFollowingMenu2", [A0](C& c) { FollowMenu2(A0(c)); });
		M("ShowDOMStandingMenu", [A0](C& c) { StandMenu(A0(c)); });
		M("ShowDOMWaitingMenu", [A0](C& c) { WaitMenu(A0(c)); });
		M("ShowDOMWaitingMenu2", [A0](C& c) { WaitMenu2(A0(c)); });
		M("ShowJailMenu", [A0](C& c) {
			if (auto* t = A0(c)) {
				Keys("DOMDoJail", { V(t) });
			} else {
				AllStatusMenu();
			}
		});
		M("ShowDOMTravelMenu", [A0](C& c) {
			if (auto* t = A0(c); t && HasAlias(t)) {
				TravelWheel(t, For(t, [](RE::Actor* x, int idx) {
					if (idx >= 0) {
						ActorCall(x, "SetTravelMode", { VI(idx) });
						ActorCall(x, "EnterGotoCamp", {});
					}
				}));
			}
		});
		M("ShowDOMTieUpChoiceMenu", [](C&) {
			if (auto* t = CrosshairActor()) {
				TieUpChoice(t, false, false);
			}
		});
		const auto choice = [](void (*a_fn)(RE::Actor*, bool, bool)) {
			return [a_fn](C&) {
				if (auto* t = CrosshairActor()) {
					a_fn(t, false, false);
				}
			};
		};
		M("ShowDOMChainsChoiceMenu", choice(ChainsChoice));
		M("ShowDOMCageChoiceMenu", choice(CageChoice));
		M("ShowDOMPostChoiceMenu", choice(PostChoice));
		M("ShowDOMCrossChoiceMenu", choice(CrossChoice));
		M("ShowDOMPilloryChoiceMenu", choice(PilloryChoice));
		M("ShowDOMWheelChoiceMenu", choice(WheelChoice));
		M("ShowDOMAllTieUpMenu", [](C&) { AllTieUpMenu(false, false); });
		M("ShowDOMAllRestrainMenu", [](C&) { AllRestrainMenu(false, false); });
		M("ShowDOMAllCuffsMenu", [](C&) { AllTieUpMenu(false, false); });
		M("ShowDOMAllPlugsMenu", [](C&) { AllTieUpMenu(false, false); });
		M("ShowDOMAllBlindfoldMenu", [](C&) { AllTieUpMenu(false, false); });
		M("ShowDOMTrainerManagementMenu", [A0](C& c) { TrainerManagementMenu(A0(c)); });
		M("ShowDOMTrainerAbuseMenu", [A0](C& c) { TrainerAbuseMenu(A0(c)); });
		const auto select = [](C& c, bool a_slavers) {
			auto* t = c.Arg<RE::Actor*>(0);
			std::vector<RE::Actor*> exclude;
			for (std::size_t i = 1; i < c.ArgCount(); ++i) {
				exclude.push_back(ScriptActor(c, i));
			}
			SelectMenu(t, exclude, a_slavers, nullptr, [](int i) { logger::info("keys: select menu answered {} (no caller waits for it)", i); });
		};
		M("ShowDOMSlaveSelectMenu", [select](C& c) { select(c, false); });
		M("ShowDOMSlaveSelectMenu2", [select](C& c) { select(c, false); });
		M("ShowDOMSlaveSelectMenu3", [select](C& c) { select(c, false); });
		M("ShowDOMActorSelectMenu", [select](C& c) { select(c, true); });
		M("ShowDOMNPCSlaveSelectMenu1", [select](C& c) { select(c, false); });
		M("ShowDOMNPCSlaveSelectMenu2", [select](C& c) { select(c, false); });
		M("ShowDOMNPCSlaveSelectMenu3", [select](C& c) { select(c, false); });
		M("ShowDOMTraineeSelectMenu", [](C& c) { TraineeSelect(ScriptActor(c, 0), [](int) {}, false); });
		M("ShowDOMSlaveNotTraineeSelectMenu", [](C& c) { TraineeSelect(ScriptActor(c, 1), [](int) {}, true); });

		BindKeys();
	}
}
