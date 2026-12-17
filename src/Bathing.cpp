#include "Bathing.h"
#include "SexInternal.h"

#include "ActorAlias.h"
#include "Animations.h"
#include "Animator.h"
#include "Captivity.h"
#include "Clothes.h"
#include "Forms.h"
#include "Personality.h"
#include "Registry.h"
#include "Sex.h"
#include "Rest.h"
#include "Shim.h"
#include "legacy/Tears.h"

// Diary of Mine 8.5.6f DOM_Bathing (533 lines), DOM_Interactor.Interact_Bathing / CheckBathingEnd / CheckBathingDry
// (2394-2571, 1664-1782) and the DOM_Actor / DOM_Keys bathing entry points. The number in a comment is the DOM_Bathing
// line ("I" DOM_Interactor, "A" DOM_Actor, "K" DOM_Keys). DoM's own bugs are fixed ("DoM bug, fixed"), other
// differences are "Deviation:". The bath is a chain of timed main-thread steps (one sleeping thread per step, then
// one task: nothing re-queues itself from a task).
namespace CoD::Bathing
{
	using namespace Sex::detail;

	namespace
	{
		struct Mods
		{
			bool                bis{ false }, dab{ false };
			RE::BGSListForm*    washPropList{ nullptr };         // BiS
			RE::BGSListForm*    batheAttemptSpellList{ nullptr };
			RE::BGSListForm*    soapBonusSpellList{ nullptr };
			RE::TESGlobal*      getSoapyStyleFollowers{ nullptr };
			RE::SpellItem*      defaultBatheAttemptSpell{ nullptr };
			RE::SpellItem*      soapyAppearanceSpell{ nullptr };
			RE::SpellItem*      soapyAppearanceAnimatedSpell{ nullptr };
			RE::BGSListForm*    kicSoapItemList{ nullptr };       // Keep It Clean
			RE::BGSListForm*    kicSoapSpellList{ nullptr };      // DOMKeepItClean.esp
			RE::BGSKeyword*     locTypeShowerInInns{ nullptr };
			RE::TESGlobal*      kicAnimatedSoapShader{ nullptr };
			RE::SpellItem*      kicSoapAnimationSpell{ nullptr };
			RE::SpellItem*      kicSoapNoAnimationSpell{ nullptr };
			RE::TESObjectMISC*  dirtySoap{ nullptr };             // Dirt and Blood
			RE::SpellItem*      dirtySoapEffectSpell{ nullptr };
			RE::SpellItem*      dirtySpellClean{ nullptr };
			std::vector<RE::SpellItem*> dirtyPlayerSpells, dirtyNpcSpells;
			RE::SpellItem*      wetReduxSpell{ nullptr };         // WetFunction
			RE::TESForm*        wetReduxMCM{ nullptr };
			RE::SpellItem*      wetNPCDripSpell{ nullptr };       // Wet and Cold + DOMWetandCold.esp
			RE::TESObjectMISC*  soap01{ nullptr };                // DoM's own soap
			RE::BGSListForm*    waterList{ nullptr };             // DOMWaterList
			RE::BGSListForm*    waterfallList{ nullptr };         // DOMWaterfallList
		};
		Mods g;

		std::unordered_map<RE::FormID, float> g_wet;  // DOM_Actor.wet_level (0..1) as this module last set it

		bool  Opt(std::string_view a_member) { return MindT::core_bool(a_member); }
		float Num(std::string_view a_member) { return MindT::core_num(a_member); }
		RE::Actor* ActorById(RE::FormID a_id) { return a_id ? RE::TESForm::LookupByID<RE::Actor>(a_id) : nullptr; }

		template <class T>
		T* Look(RE::FormID a_id, std::string_view a_plugin)
		{
			auto* data = RE::TESDataHandler::GetSingleton();
			return data ? data->LookupForm<T>(a_id, a_plugin) : nullptr;
		}

		bool Has(std::string_view a_plugin)
		{
			auto* data = RE::TESDataHandler::GetSingleton();
			return data && data->LookupModByName(a_plugin);
		}

		void Order(RE::Actor* a_actor, const std::string& a_text)  // SendNotificationOrder
		{
			if (auto* m = MindOf(a_actor)) {
				m->SendNotificationOrder(a_text);
			} else {
				Notify(a_text);
			}
		}

		std::string Objective(RE::Actor* a_actor)
		{
			auto* base = a_actor ? a_actor->GetActorBase() : nullptr;
			return base && base->GetSex() == RE::SEX::kFemale ? "her" : "him";
		}

		std::string Pronoun(RE::Actor* a_actor)
		{
			auto* base = a_actor ? a_actor->GetActorBase() : nullptr;
			return base && base->GetSex() == RE::SEX::kFemale ? "she" : "he";
		}

		void AddSpell(RE::Actor* a_actor, RE::SpellItem* a_spell)
		{
			if (a_actor && a_spell && !a_actor->HasSpell(a_spell)) {
				a_actor->AddSpell(a_spell);
			}
		}

		void RemoveSpell(RE::Actor* a_actor, RE::SpellItem* a_spell)
		{
			if (a_actor && a_spell && a_actor->HasSpell(a_spell)) {
				a_actor->RemoveSpell(a_spell);
			}
		}

		void Anim(RE::Actor* a_actor, const std::string& a_event)
		{
			if (a_actor && !a_event.empty() && a_actor->Is3DLoaded() && Animations::Allowed(a_actor, a_event) && Captivity::AnimationAllowed(a_actor, a_event)) {
				a_actor->NotifyAnimationGraph(a_event);
			}
		}

		std::int32_t Count(RE::Actor* a_actor, RE::TESForm* a_form)
		{
			auto* object = a_form ? a_form->As<RE::TESBoundObject>() : nullptr;
			if (!a_actor || !object) {
				return 0;
			}
			const auto counts = a_actor->GetInventoryCounts();
			const auto it = counts.find(object);
			return it == counts.end() ? 0 : it->second;
		}

		// --- DOM_Bathing interface (181-470) ------------------------------------------------------------------------
		void CleanDirt(RE::Actor* a_target, bool a_usedSoap)  // 181
		{
			Vm::CallNative(a_target, "ClearExtraArrows", {});
			if (Sex::HasSexLab()) {  // DOMSexlab.ClearCum
				if (auto* framework = Look<RE::TESQuest>(0x000D62, "SexLab.esm"); framework) {
					RE::Actor* who = a_target;
					Vm::CallMethod(framework, "SexLabFramework", "ClearCum", {}, std::move(who));
				}
			}
			if (g.dab) {  // Dirt and Blood
				RemoveSpell(a_target, g.dirtySoapEffectSpell);
				for (auto* s : a_target->IsPlayerRef() ? g.dirtyPlayerSpells : g.dirtyNpcSpells) {
					RemoveSpell(a_target, s);
				}
				if (a_target->IsPlayerRef()) {
					AddSpell(a_target, g.dirtySpellClean);
				}
			}
			if (!g.bis) {
				return;
			}
			// the BiS_CleanActorDirt mod event (Form, 10.0, 0.25, UsedSoap): a custom ModEvent, made with Papyrus' ModEvent API
			RE::TESForm* who = a_target;
			Vm::CallStatic("ModEvent", "Create", Vm::OnResult([who, a_usedSoap](RE::BSScript::Variable a_handle) {
				const int h = a_handle.IsInt() ? a_handle.GetSInt() : 0;
				if (h == 0) {
					return;
				}
				RE::TESForm* form = who;
				Vm::CallStatic("ModEvent", "PushForm", {}, std::int32_t(h), std::move(form));
				Vm::CallStatic("ModEvent", "PushFloat", {}, std::int32_t(h), 10.0f);
				Vm::CallStatic("ModEvent", "PushFloat", {}, std::int32_t(h), 0.25f);
				Vm::CallStatic("ModEvent", "PushBool", {}, std::int32_t(h), bool(a_usedSoap));
				Vm::CallStatic("ModEvent", "Send", {}, std::int32_t(h));
			}), std::string("BiS_CleanActorDirt"));
		}

		RE::TESObjectMISC* TryFindWashProp(RE::Actor* a_target)  // 223
		{
			const auto inList = [&](RE::BGSListForm* a_list) -> RE::TESObjectMISC* {
				if (!a_list) {
					return nullptr;
				}
				for (auto i = static_cast<std::int64_t>(a_list->forms.size()) - 1; i >= 0; --i) {
					auto* form = a_list->forms[static_cast<std::uint32_t>(i)];
					if (auto* prop = form ? form->As<RE::TESObjectMISC>() : nullptr; prop && Count(a_target, prop) > 0) {
						return prop;
					}
				}
				return nullptr;
			};
			if (auto* p = inList(g.washPropList)) {
				return p;
			}
			if (auto* p = inList(g.kicSoapItemList)) {
				return p;
			}
			if (g.dirtySoap && Count(a_target, g.dirtySoap) > 0) {
				return g.dirtySoap;
			}
			if (g.soap01 && Count(a_target, g.soap01) > 0) {
				return g.soap01;
			}
			return nullptr;
		}

		int IndexIn(RE::BGSListForm* a_list, RE::TESForm* a_form)
		{
			if (!a_list || !a_form) {
				return -1;
			}
			for (int i = static_cast<int>(a_list->forms.size()) - 1; i >= 0; --i) {
				if (a_list->forms[static_cast<std::uint32_t>(i)] == a_form) {
					return i;
				}
			}
			return -1;
		}

		int BiSIndex(RE::TESObjectMISC* a_soap)  // 350
		{
			if (!a_soap) {
				return -1;
			}
			if (a_soap == g.soap01 || a_soap == g.dirtySoap) {
				return 7;  // plain soap
			}
			return IndexIn(g.washPropList, a_soap);
		}

		int KiCIndex(RE::TESObjectMISC* a_soap)  // 384
		{
			if (!a_soap) {
				return -1;
			}
			if (a_soap == g.soap01 || a_soap == g.dirtySoap) {
				return 0;  // plain soap
			}
			return IndexIn(g.kicSoapItemList, a_soap);
		}

		RE::SpellItem* SpellAt(RE::BGSListForm* a_list, int a_index)
		{
			if (!a_list || a_index < 0 || a_index >= static_cast<int>(a_list->forms.size())) {
				return nullptr;
			}
			auto* f = a_list->forms[static_cast<std::uint32_t>(a_index)];
			return f ? f->As<RE::SpellItem>() : nullptr;
		}

		bool ApplyWashPropSpell(RE::Actor* a_target, RE::TESObjectMISC* a_soap)  // 255: BiS (the legacy plugin) plays the bath
		{
			if (!g.batheAttemptSpellList || !Opt("useBiS")) {
				return false;
			}
			RE::SpellItem* spell = SpellAt(g.batheAttemptSpellList, BiSIndex(a_soap));
			if (!spell) {
				spell = g.defaultBatheAttemptSpell;
			}
			if (!spell) {
				return false;
			}
			a_target->AddSpell(spell);
			const auto id = a_target->GetFormID();
			After(1s, [id, spell] {
				if (auto* a = ActorById(id)) {
					a->RemoveSpell(spell);
				}
			});
			return true;
		}

		void ApplySoapBonus(RE::Actor* a_target, RE::TESObjectMISC* a_soap)  // 276
		{
			if (!a_soap) {
				return;
			}
			if (auto* s = SpellAt(g.soapBonusSpellList, BiSIndex(a_soap))) {
				AddSpell(a_target, s);
				return;
			}
			// DoM bug, fixed: the Keep It Clean branch (290) tested BiS' SoapBonusSpellList instead of its own SBSoapSpellFLST,
			// so Keep It Clean's soap bonus was given only with both mods installed (and then never reached)
			if (auto* s = SpellAt(g.kicSoapSpellList, KiCIndex(a_soap))) {
				AddSpell(a_target, s);
			}
		}

		void SetSoapy(RE::Actor* a_target)  // 300
		{
			if (g.getSoapyStyleFollowers) {
				if (g.getSoapyStyleFollowers->value == 1.0f) {
					AddSpell(a_target, g.soapyAppearanceSpell);
				} else if (g.getSoapyStyleFollowers->value == 2.0f) {
					AddSpell(a_target, g.soapyAppearanceAnimatedSpell);
				}
				return;
			}
			if (g.kicAnimatedSoapShader) {
				AddSpell(a_target, static_cast<int>(g.kicAnimatedSoapShader->value) == 1 ? g.kicSoapAnimationSpell : g.kicSoapNoAnimationSpell);
				return;
			}
			AddSpell(a_target, g.dirtySoapEffectSpell);
		}

		void SetUnsoapy(RE::Actor* a_target)  // 326
		{
			RemoveSpell(a_target, g.soapyAppearanceSpell);
			RemoveSpell(a_target, g.soapyAppearanceAnimatedSpell);
			RemoveSpell(a_target, g.kicSoapAnimationSpell);
			RemoveSpell(a_target, g.kicSoapNoAnimationSpell);
			RemoveSpell(a_target, g.dirtySoapEffectSpell);
		}

		// WetFunction (Redux / NG): the actor's wetness through StorageUtil, value 0..1 times the MCM's cap (423)
		void SetWetness(RE::Actor* a_target, float a_value)
		{
			a_value = std::clamp(a_value, 0.0f, 1.0f);
			g_wet[a_target->GetFormID()] = a_value;
			if (!g.wetReduxSpell || !g.wetReduxMCM) {
				return;
			}
			const auto   id = a_target->GetFormID();
			RE::TESForm* mcm = g.wetReduxMCM;
			Vm::CallStatic("StorageUtil", "GetFloatValue", OnMain([id, a_value](RE::BSScript::Variable a_cap) {
				auto* a = ActorById(id);
				if (!a) {
					return;
				}
				const float  cap = a_cap.IsFloat() ? a_cap.GetFloat() : 10.0f;
				RE::TESForm* form = a;
				Vm::CallStatic("StorageUtil", "SetFloatValue", {}, std::move(form), std::string("WetFunction_Actor_wetness"), a_value * cap);
				form = a;
				Vm::CallStatic("StorageUtil", "SetFloatValue", {}, std::move(form), std::string("WetFunction_Actor_wetnessRate"), 0.0f);
				if (a_value > 0.0f) {
					AddSpell(a, g.wetReduxSpell);
				} else {
					RemoveSpell(a, g.wetReduxSpell);
				}
			}), std::move(mcm), std::string("wetnessCap"), 10.0f);
		}

		float WetLevel(RE::Actor* a_target)  // A 4437 (the last value this module set; WetFunction's own drying is not read back)
		{
			const auto it = g_wet.find(a_target->GetFormID());
			return it == g_wet.end() ? 0.0f : it->second;
		}

		void SetDrip(RE::Actor* a_target) { AddSpell(a_target, g.wetNPCDripSpell); }      // 448
		void UnsetDrip(RE::Actor* a_target) { RemoveSpell(a_target, g.wetNPCDripSpell); }  // 460

		bool NearListed(RE::Actor* a_target, RE::BGSListForm* a_list, float a_radius)  // Game.FindClosestReferenceOfAnyTypeInListFromRef
		{
			auto* tes = RE::TES::GetSingleton();
			if (!tes || !a_list || !a_target) {
				return false;
			}
			bool found = false;
			tes->ForEachReferenceInRange(a_target, a_radius, [&](RE::TESObjectREFR* a_ref) {
				auto* base = a_ref ? a_ref->GetBaseObject() : nullptr;
				if (base && a_list->HasForm(base)) {
					found = true;
					return RE::BSContainer::ForEachResult::kStop;
				}
				return RE::BSContainer::ForEachResult::kContinue;
			});
			return found;
		}

		bool IsInWaterfall(RE::Actor* a_target) { return NearListed(a_target, g.waterfallList, 500.0f); }  // 475
		bool IsInWater(RE::Actor* a_target) { return NearListed(a_target, g.waterList, 150.0f); }          // 496
		bool IsInShower(RE::Actor* a_target)                                                                // 485
		{
			auto* loc = a_target->GetCurrentLocation();
			return loc && g.locTypeShowerInInns && loc->HasKeyword(g.locTypeShowerInInns);
		}

		void SetBathing(RE::Actor* a_target, bool a_value)  // 511 / I 563 SetIsBathing
		{
			if (a_value) {
				Registry::SetRank(a_target, "DOMActionBathing", 1);
			} else {
				Registry::Remove(a_target, "DOMActionBathing");
			}
			if (auto* m = MindOf(a_target)) {
				m->act_is_bathing = a_value;
			}
		}

		void SetDirtLevel(RE::Actor* a_target, float a_value)  // A 4405 dirty_level set / I 2371
		{
			a_value = std::clamp(a_value, 0.0f, 100.0f);
			const float old = static_cast<float>(DirtLevel(a_target));
			if (a_value == old) {
				return;
			}
			if (auto* m = MindOf(a_target); m && a_value > old) {
				if (a_value > 50.0f && m->HasNextPraiseReason(31)) {
					m->RemoveNextPraiseReason(31);  // "being clean and fresh"
				}
				if (a_value > 90.0f) {
					m->SetNextPunishmentReasonOnceMessage(29, m->getName() + " starts to stink");  // "being dirty"
				}
			}
			Registry::SetRank(a_target, "DOMDirtiness", static_cast<int>(a_value));
		}

		bool IsRestrained(RE::Actor* a_target)  // I IsRestrained
		{
			if (Registry::In(a_target, "DOMActionTied")) {
				return true;
			}
			const auto* person = Registry::Find(a_target);
			return person && (person->behaviour == Registry::Behaviour::Restrained || person->behaviour == Registry::Behaviour::Caged);
		}

		void CheckBathingDry(RE::Actor* a_target)  // A 16864 / I 1700
		{
			const std::string name = a_target->GetDisplayFullName();
			if (WetLevel(a_target) <= 0.0f) {
				Order(a_target, name + " is as dry as " + Pronoun(a_target) + " can be");
				return;
			}
			if (IsRestrained(a_target)) {
				Order(a_target, name + " can not move to dry " + Objective(a_target) + "self");
				return;
			}
			Order(a_target, name + " will dry " + Objective(a_target) + "self");
			Anim(a_target, "IdleWipeBrow");
			const auto id = a_target->GetFormID();
			After(2s, [id] {
				if (auto* a = ActorById(id)) {
					Anim(a, "IdleWarmArms");
					SetWetness(a, 0.0f);
				}
			});
		}

		void CheckBathingEnd(RE::Actor* a_target, RE::Actor* a_abuser)  // I 1664 + A 16884 / 16899
		{
			if (auto* am = MindOf(a_abuser); am && a_abuser != a_target) {
				am->TrainSkillSlaver(0.5f);
				am->CheckAndRegisterKink(104, 1.0f);  // "breaking slaves"
			} else {
				Mind::TrainSkill(a_abuser, 16, 0.5f);  // DOMCore.TrainSkillSlaver
			}
			if (auto* m = MindOf(a_target)) {
				if (DirtLevel(a_target) <= 50) {
					if (m->HasNextPunishmentReason(29)) {
						m->RemoveNextPunishmentReason(29);  // "being dirty"
					}
					m->SetNextPraiseReasonSilent(31);  // "being clean and fresh"
				}
				m->CheckAndRegisterKink(15, 2.0f);  // "being forced to clean"
			}
		}

		// I 1151 WillObeyForBathing for an NPC that is not a captive (a captive: DOM_Mind.StartBathing)
		bool NpcWillBathe(RE::Actor* a_target, RE::Actor* a_abuser, const std::string& a_type)
		{
			const std::string name = a_target->GetDisplayFullName();
			if (IsRestrained(a_target)) {
				Order(a_target, a_type == "hose" ? name + " is restrained and will get hosed" : name + " is restrained and can not wash " + Objective(a_target) + "self");
				return false;
			}
			// Deviation: DOM_Interactor.WillObey for an NPC (its facets against the order) is not ported: it obeys
			Order(a_target, name + " wouldn't want to discuss your orders and starts undressing");
			Mind::TrainSkill(a_abuser, 16, 0.5f);
			return true;
		}

		// --- the bath (I 2394 Interact_Bathing): a chain of timed steps -------------------------------------------------
		struct Bath
		{
			RE::FormID              target{ 0 }, abuser{ 0 };
			std::vector<std::string> idles;
			bool                    shower{ false }, soap{ false };
			RE::TESObjectMISC*      soapItem{ nullptr };
			float                   dirt{ 0.0f }, efficiency{ 0.0f }, mod{ 0.0f };
			std::chrono::milliseconds timer{ 8000 }, idle{ 3000 };
			int                     waitRank{ -2 };  // DOMActionWaiting before the bath (A "bathing" state sets 7)
		};
		std::unordered_set<RE::FormID> g_bathing;

		void EndBath(const std::shared_ptr<Bath>& a_bath, bool a_redress)
		{
			auto* a = ActorById(a_bath->target);
			g_bathing.erase(a_bath->target);
			if (!a) {
				return;
			}
			SetUnsoapy(a);
			SetBathing(a, false);
			if (a_bath->waitRank >= -1) {  // the behaviour before the bath
				if (a_bath->waitRank < 0) {
					Registry::Remove(a, "DOMActionWaiting");
				} else {
					Registry::SetRank(a, "DOMActionWaiting", a_bath->waitRank);
				}
			}
			Registry::Remove(a, "DOMBathingMode");
			if (a_redress) {
				if (auto* m = MindOf(a)) {
					m->RedressAfterBathing();
				}
			}
			if (auto* m = MindOf(a)) {
				m->aa_ResumeBehaviour();
			} else {
				Anim(a, "IdleForceDefaultState");
			}
			a->EvaluatePackage();
			logger::info("bathing: {} {:08X} finished (dirt {})", NameOf(a), a->GetFormID(), DirtLevel(a));
		}

		void Step(std::shared_ptr<Bath> a_bath, int a_step)
		{
			auto* a = ActorById(a_bath->target);
			if (!a || Forms::IsDeadState(a) || !a->Is3DLoaded()) {
				g_bathing.erase(a_bath->target);
				if (a) {
					SetBathing(a, false);
					Registry::Remove(a, "DOMBathingMode");
				}
				return;
			}
			const auto idle = [&](std::size_t a_index) {
				if (a_index < a_bath->idles.size()) {
					Anim(a, a_bath->idles[a_index]);
				}
			};
			const auto next = [a_bath, a_step](std::chrono::milliseconds a_wait) { After(a_wait, [a_bath, a_step] { Step(a_bath, a_step + 1); }); };
			switch (a_step) {
			case 0:  // clean (2521-2530)
				CleanDirt(a, a_bath->soap);
				if (a_bath->soap) {
					SetSoapy(a);
				}
				idle(1);  // armpits and crotch
				SetDrip(a);
				a_bath->dirt -= a_bath->efficiency + a_bath->mod;
				next(a_bath->timer);
				break;
			case 1:
				idle(2);
				SetDrip(a);
				a_bath->dirt -= a_bath->efficiency + a_bath->mod;
				next(a_bath->timer);
				break;
			case 2:
				idle(3);
				SetDrip(a);
				a_bath->dirt -= a_bath->efficiency + a_bath->mod;
				next(a_bath->timer);
				break;
			case 3:  // the shower: hair, the soap rinsed off (2540-2549)
				if (a_bath->shower) {
					idle(4);
					SetDrip(a);
					a_bath->dirt -= 2.0f + a_bath->mod;
					next(a_bath->timer);
				} else {
					next(0ms);
				}
				break;
			case 4:
				if (a_bath->shower) {
					SetDrip(a);
					SetUnsoapy(a);
					a_bath->dirt -= 2.0f + a_bath->mod;
					next(a_bath->timer);
				} else {
					next(0ms);
				}
				break;
			case 5:  // the last idles (2554)
				if (a_bath->soap) {
					ApplySoapBonus(a, a_bath->soapItem);
				}
				for (std::size_t i = 5; i < a_bath->idles.size(); ++i) {
					// Deviation: DoM waits each idle's own timer (DOM_Animator.GetTimers); the idles here are played the same
					// fixed time apart, as the timers are not read
					const auto id = a_bath->target;
					const auto ev = a_bath->idles[i];
					After(a_bath->idle * static_cast<int>(i - 5), [id, ev] {
						if (auto* who = ActorById(id)) {
							Anim(who, ev);
						}
					});
				}
				next(a_bath->idle * static_cast<int>(a_bath->idles.size() > 5 ? a_bath->idles.size() - 5 : 0));
				break;
			case 6:  // the end (2556-2568)
				SetDirtLevel(a, a_bath->dirt);
				CheckBathingEnd(a, ActorById(a_bath->abuser));
				SetDrip(a);
				SetWetness(a, 1.0f);
				EndBath(a_bath, true);
				next(a_bath->timer);
				break;
			default:  // 2569-2570
				UnsetDrip(a);
				break;
			}
		}
	}

	int DirtLevel(RE::Actor* a_actor) { return a_actor ? std::clamp(Registry::Rank(a_actor, "DOMDirtiness"), 0, 100) : 0; }

	bool IsBathing(RE::Actor* a_actor) { return a_actor && (Registry::In(a_actor, "DOMActionBathing") || g_bathing.contains(a_actor->GetFormID())); }

	namespace
	{
		// I 2394 Interact_Bathing (a_hose false) and I 2573 Interact_ShowerHose (a_hose true: hosed where she stands, by
		// a water spell or the hose; a refusal still wets her)
		void Wash(RE::Actor* a_target, RE::Actor* a_abuser, bool a_hose)
		{
			ActorAlias::CatchRunaway(a_target);  // I 2582 / 2732 / 2898 CheckRunningAway (missing in the port, 16.12)
			if (!a_target || IsBathing(a_target)) {
				return;
			}
			if (!a_abuser) {
				a_abuser = Player();
			}
			if (!a_hose && IsRestrained(a_target)) {
				Notify("Can not bath a restrained actor");
				return;
			}
			auto* m = MindOf(a_target);
			if ((m && !m->aa_canAnimate()) || (!m && (!a_target->Is3DLoaded() || Sex::IsAnimating(a_target)))) {
				Notify("Actor is busy with animation");
				return;
			}
			const std::string name = a_target->GetDisplayFullName();
			auto              bath = std::make_shared<Bath>();
			bath->target = a_target->GetFormID();
			bath->abuser = a_abuser->GetFormID();
			bath->mod = m ? m->MOD_Perfectionism() : Personality::GetFacetValueByName(a_target, "perfectionism");
			bath->timer = std::chrono::milliseconds(static_cast<int>((8.0f + bath->mod) * 1000.0f));
			bath->idle = std::chrono::milliseconds(static_cast<int>(3000.0f * std::max(0.1f, Num("anim_speed_sec"))));

			std::string wash_type;
			if (a_hose) {
				bath->shower = true;  // I 2600 has_shower = true
				wash_type = "hose";
			} else if (IsInWaterfall(a_target)) {
				Order(a_target, name + " will shower under the waterfall");
				bath->shower = true;
				wash_type = "waterfall";
			} else if (IsInShower(a_target)) {
				Order(a_target, name + " will clean " + Objective(a_target) + "self under the shower");
				bath->shower = true;
				wash_type = "shower";
			} else if (IsInWater(a_target)) {
				Order(a_target, name + " will clean " + Objective(a_target) + "self in water");
				wash_type = "bath";
			} else if (!a_target->IsInWater()) {
				// DoM bug, fixed: this return (2454) and the one for a swimming actor (2457) left is_bathing set, and every later
				// bath of the slave stopped at IsBathing (2403); the flag is only set once the bath really starts
				CheckBathingDry(a_target);
				return;
			} else if (auto* state = a_target->AsActorState(); state && state->IsSwimming()) {
				Order(a_target, name + " needs to be standing in water to bathe, not swimming!");
				return;
			} else {
				Order(a_target, name + " will clean " + Objective(a_target) + "self in the water");
				wash_type = "bath";
			}

			SetBathing(a_target, true);
			const bool obeys = m ? m->StartBathing(a_abuser, wash_type) : NpcWillBathe(a_target, a_abuser, wash_type);
			if (!obeys) {
				if (m) {
					m->aa_ChooseAnswer("No");
				}
				if (a_hose) {  // I 2610-2626: hosed anyway - wet, a bit cleaner, aroused, dry again after 8 s
					SetWetness(a_target, 1.0f);
					SetDrip(a_target);
					float dirt = static_cast<float>(DirtLevel(a_target));
					dirt -= Registry::In(a_target, "DOMIsNaked") ? 40.0f : 20.0f;
					SetDirtLevel(a_target, dirt);
					if (m) {
						m->IncreaseArousal(10.0f, m->MOD_Perfectionism());
					} else {
						Npc::IncreaseArousal(a_target, a_abuser, 10.0f, "perfectionism");
					}
					const auto id = a_target->GetFormID();
					After(8s, [id] {
						if (auto* a = ActorById(id)) {
							UnsetDrip(a);
							SetBathing(a, false);
						}
					});
					logger::info("bathing: {} {:08X} refused the hose and got wet anyway (dirt {})", name, a_target->GetFormID(), DirtLevel(a_target));
					return;
				}
				SetBathing(a_target, false);
				return;
			}
			g_bathing.insert(bath->target);
			Registry::SetRank(a_target, "DOMBathingMode", a_hose ? 1 : 2);  // 1 shower hose, 2 bath self
			bath->waitRank = Registry::Rank(a_target, "DOMActionWaiting");
			if (bath->waitRank < -1) {
				bath->waitRank = -1;
			}
			if (m) {
				Registry::SetRank(a_target, "DOMActionWaiting", 7);  // A state bathing: the slave stays where she washes
				a_target->EvaluatePackage();
				if (a_hose) {
					m->aa_ChooseAnswer("Strip");  // I 2633 AnswerStrip
				}
			}

			bath->soapItem = TryFindWashProp(a_target);
			bath->soap = bath->soapItem != nullptr;
			const int sex = m ? m->actorSex % 2 : Sex::GetGender(a_target) % 2;
			std::string key;
			if (bath->soap) {
				key = sex == 1 ? "DOMBathSoapFemale" : "DOMBathSoapMale";
				bath->efficiency = sex == 1 ? 32.0f : 30.0f;
			} else {
				key = sex == 1 ? "DOMBathRagFemale" : "DOMBathRagMale";
				bath->efficiency = sex == 1 ? 24.0f : 26.0f;
			}
			bath->idles = Animator::List(key, 1);
			if (!bath->idles.empty()) {
				Anim(a_target, bath->idles[0]);  // first animation
			}
			bath->dirt = static_cast<float>(DirtLevel(a_target));
			logger::info("bathing: {} {:08X} washes ({}, soap {}, {} idle(s), dirt {})", name, bath->target, wash_type, bath->soap, bath->idles.size(), bath->dirt);
			if (ApplyWashPropSpell(a_target, bath->soapItem)) {  // Bathing in Skyrim plays its own bath
				bath->dirt -= bath->soap ? 100.0f : 80.0f;
				SetDirtLevel(a_target, bath->dirt);
				CheckBathingEnd(a_target, a_abuser);
				// DoM bug, fixed: this path (2513-2517) returned with is_bathing and DOMBathingMode still set and the slave never
				// redressed
				EndBath(bath, true);
				return;
			}
			After(bath->idle, [bath] { Step(bath, 0); });
		}

		// --- I 2723 Interact_BathClient / I 2889 Interact_BathActor: one actor washes the other ------------------------------
		// a_gives true (BathClient): a_target washes a_abuser (the client); false (BathActor): a_abuser washes a_target.
		struct Pair
		{
			RE::FormID                target{ 0 }, abuser{ 0 };
			bool                      gives{ false }, soap{ false };
			RE::TESObjectMISC*        soapItem{ nullptr };
			float                     dirt{ 0.0f }, mod{ 0.0f };
			int                       waitTarget{ -2 }, waitAbuser{ -2 };  // DOMActionWaiting before the bath (-1 none, -2 not held)
			std::chrono::milliseconds timer{ 8000 };
		};

		void Hold(RE::Actor* a_actor, int& a_saved)  // SetBehaviour(... "bathing"): a captive waits where she is
		{
			if (!a_actor || !MindOf(a_actor)) {
				return;
			}
			a_saved = std::max(-1, Registry::Rank(a_actor, "DOMActionWaiting"));
			Registry::SetRank(a_actor, "DOMActionWaiting", 7);
			a_actor->EvaluatePackage();
		}

		void Release(RE::Actor* a_actor, int a_saved)  // SetBehaviour(sl_beh): the behaviour before the bath
		{
			if (!a_actor || a_saved < -1) {
				return;
			}
			if (a_saved < 0) {
				Registry::Remove(a_actor, "DOMActionWaiting");
			} else {
				Registry::SetRank(a_actor, "DOMActionWaiting", a_saved);
			}
			if (auto* m = MindOf(a_actor)) {
				m->aa_ResumeBehaviour();
			}
			a_actor->EvaluatePackage();
		}

		void Untie(RE::Actor* a_actor)  // I 432 CheckRestrained(..., false)
		{
			if (!a_actor) {
				return;
			}
			if (MindOf(a_actor)) {
				if (Registry::In(a_actor, "DOMHasRestrains") || Registry::In(a_actor, "DOMActionTied")) {
					Captivity::Untie(a_actor, "the restraint comes off for the bath");
				}
			} else if (Registry::In(a_actor, "DOMActionTied")) {
				Captivity::UntieStranger(a_actor, false);
			}
		}

		// I 546 UnDressBeforeBathing / I 555 ReDressAfterBathing of an actor without a mind. Deviation: the player is never
		// undressed or dressed by the bath (DoM ran UnDressNPC on the player, whose outfit it would have replaced)
		void NpcClothes(RE::Actor* a_actor, bool a_naked)
		{
			if (a_actor && !a_actor->IsPlayerRef() && !MindOf(a_actor)) {
				Clothes::DressNpc(a_actor, a_naked);
			}
		}

		// I 1219 WillObeyForBathActor (a_gives false: she gets bathed) / I 1264 WillObeyForBathClient (true: she gives the
		// bath), the branch of an actor that is not a captive
		bool NpcWillBathWith(RE::Actor* a_target, RE::Actor* a_abuser, bool a_gives)
		{
			const std::string name = a_target->GetDisplayFullName();
			bool              broken = true;
			if (Npc::Obeys(a_target, a_abuser, 1, 0, 1.0f, false, true)) {
				if (Npc::ScaredToObey(a_target)) {
					if (Npc::InCity(a_target)) {
						if (Mind::RandomFloat() > Personality::GetFacetValueByName(a_target, "ingenuity") * 2.0f) {
							Npc::Order(a_target, name + " is too afraid to say no");
							Npc::IncreaseArousal(a_target, a_abuser, 20.0f, "ingenuity");
						} else {
							Npc::Order(a_target, name + " refuses to get naked in a public place");
							broken = false;
						}
					} else {
						Npc::Order(a_target, name + (a_gives ? " is scared and proceeds to give a bath" : " is scared and proceeds to get bathed"));
						Npc::IncreaseArousal(a_target, a_abuser, 10.0f, "naivety");
					}
				} else {
					if (Registry::In(a_target, "DOMPlayerSlaveFaction")) {  // DOMCore.isASlave
						Npc::Order(a_target, name + (a_gives ? " starts undressing gets ready to bath" : " starts undressing gets ready for a bath"));
					} else {
						Npc::Order(a_target, name + " wouldn't want to discuss " + MindT::player_GetPlayerPossessive() + " orders and starts undressing");
					}
					Npc::IncreaseArousal(a_target, a_abuser, 10.0f, "ingenuity");
				}
			} else {
				broken = false;
			}
			if (!broken) {
				Npc::Order(a_target, name + (a_gives ? " refuses to give a bath" : " refuses to get bathed"));
				return false;
			}
			const int   skill = a_gives ? 15 : 14;  // predator / depraver
			const float mod = Num("train_speed_tell") * Mind::SkillModifier(a_abuser, skill);
			Npc::TrainFacet(a_target, "DOMTrainHumiliation", a_gives ? "naivety" : "ingenuity", 0.1f * mod);
			NpcClothes(a_target, true);
			Mind::TrainSkill(a_abuser, skill, 0.5f);
			return true;
		}

		// I 1676 CheckBathActorEnd (she was bathed) / I 1688 CheckBathClientEnd (she gave the bath): the abuser's skill and
		// kink, then the captive's own end check
		void CheckBathWithEnd(RE::Actor* a_target, RE::Actor* a_abuser, bool a_gives)
		{
			if (auto* am = MindOf(a_abuser); am && a_abuser != a_target) {
				if (a_gives) {
					am->TrainSkillPredator(0.5f);         // A 16889 CheckBathClientAbuser
					am->CheckAndRegisterKink(100, 1.0f);  // "taking advantage of slaves"
				} else {
					am->TrainSkillDepraver(0.5f);         // A 16894 CheckBathActorAbuser
					am->CheckAndRegisterKink(105, 1.0f);  // "humiliating slaves"
				}
			} else {
				Mind::TrainSkill(a_abuser, a_gives ? 15 : 14, 0.5f);
			}
			if (auto* m = MindOf(a_target)) {
				if (DirtLevel(a_target) <= 50) {
					if (m->HasNextPunishmentReason(29)) {
						m->RemoveNextPunishmentReason(29);  // "being dirty"
					}
					m->SetNextPraiseReasonSilent(31);  // "being clean and fresh"
				}
				m->CheckAndRegisterKink(a_gives ? 80 : 15, 2.0f);  // A 16909 "being a maid" / A 16899 "being forced to clean"
			}
		}

		void EndBathWith(const std::shared_ptr<Pair>& a_bath)
		{
			auto* t = ActorById(a_bath->target);
			auto* ab = ActorById(a_bath->abuser);
			g_bathing.erase(a_bath->target);
			g_bathing.erase(a_bath->abuser);
			if (t) {
				SetDirtLevel(t, a_bath->dirt);
				CheckBathWithEnd(t, ab, a_bath->gives);
			}
			if (ab) {
				SetDirtLevel(ab, static_cast<float>(DirtLevel(ab)) - (15.0f + a_bath->mod));
			}
			for (auto [who, saved, wet] : { std::tuple{ t, a_bath->waitTarget, 1.0f }, std::tuple{ ab, a_bath->waitAbuser, 0.7f } }) {
				if (!who) {
					continue;
				}
				Release(who, saved);
				Registry::Remove(who, "DOMBathingMode");
				SetUnsoapy(who);
				SetDrip(who);
				SetWetness(who, wet);
				SetBathing(who, false);
			}
			// I 2873-2874 / 3039: who was undressed for the bath dresses again (BathActor: only the bathed one)
			for (auto* who : { t, a_bath->gives ? ab : nullptr }) {
				if (!who) {
					continue;
				}
				if (auto* m = MindOf(who)) {
					m->RedressAfterBathing();
				} else {
					NpcClothes(who, false);
				}
			}
			logger::info("bathing: {} {:08X} {} {} (dirt {})", NameOf(t), a_bath->target, a_bath->gives ? "gave a bath to" : "was bathed by", NameOf(ab),
				t ? DirtLevel(t) : 0);
			const auto first = a_bath->target;
			const auto second = a_bath->abuser;
			After(a_bath->timer, [first, second] {
				for (auto id : { first, second }) {
					if (auto* a = ActorById(id)) {
						UnsetDrip(a);
					}
				}
			});
		}

		// DOM_Actor.TryRemoveMascaraTears (as Bridges.cpp's handler: a mascara level of 3 or more goes down by one)
		void RemoveTears(RE::Actor* a_actor)
		{
			if (MindOf(a_actor) && DOMFW::Tears::Level(a_actor) >= 3) {
				DOMFW::Tears::Lower(a_actor, 1);
			}
		}

		void BathWith(RE::Actor* a_target, RE::Actor* a_abuser, bool a_gives)
		{
			if (!a_target) {
				return;
			}
			if (!a_abuser) {
				a_abuser = Player();
			}
			auto* m = MindOf(a_target);
			auto* am = MindOf(a_abuser);
			if (!m && !am) {
				Notify("Bath: Diary of Mine needs at least one captive to start this animation");
				return;
			}
			if (IsBathing(a_target) || IsBathing(a_abuser)) {
				return;
			}
			auto bath = std::make_shared<Pair>();
			bath->target = a_target->GetFormID();
			bath->abuser = a_abuser->GetFormID();
			bath->gives = a_gives;
			Hold(a_target, bath->waitTarget);
			Hold(a_abuser, bath->waitAbuser);
			SetBathing(a_target, true);
			SetBathing(a_abuser, true);
			Untie(a_target);
			Untie(a_abuser);
			if (a_gives) {  // I 2759: the client undresses first
				if (am) {
					am->UndressBeforeBathing();
				} else {
					NpcClothes(a_abuser, true);
				}
			}
			const std::string name = a_target->GetDisplayFullName();
			bool              water = true;
			if (IsInWaterfall(a_target)) {
				Npc::Order(a_target, name + " will bath under the waterfall");
			} else if (IsInShower(a_target)) {
				Npc::Order(a_target, name + " will bath under the shower");
			} else if (IsInWater(a_target)) {
				Npc::Order(a_target, name + " will bath in water");
			} else if (!a_target->IsInWater()) {
				Npc::Order(a_target, name + " will bath in a tub");
				water = false;
			} else if (auto* state = a_target->AsActorState(); state && state->IsSwimming()) {
				Npc::Order(a_target, name + " will bath under water");  // PO3 IsActorUnderwater
			} else {
				Npc::Order(a_target, name + " will bath in the water");
			}
			const char* key = water ? "DOMBathWater" : "DOMBathTub";
			// I 2793 / 2958: GetPerfectionismModifier of the client (BathClient) or of the bathed one (BathActor)
			auto* fussy = a_gives ? a_abuser : a_target;
			auto* fm = MindOf(fussy);
			bath->mod = fm ? fm->MOD_Perfectionism() : Personality::GetFacetValueByName(fussy, "perfectionism");
			bath->timer = std::chrono::milliseconds(static_cast<int>((8.0f + bath->mod) * 1000.0f));

			// DoM bug, fixed: Interact_BathClient (she gives the bath, DOMBathingMode 3 "will clean client") asked
			// WillObeyForBathActor ("refuses to get bathed", DOM_Mind.StartBathActor) and ended with CheckBathActorEnd, and
			// Interact_BathActor (she is bathed, rank 4 "will be cleaned") asked WillObeyForBathClient and ended with
			// CheckBathClientEnd (I 2805 / 2970, 2862 / 3027): every answer, training, kink and diary line was the other
			// bath's. Each bath asks and ends with its own.
			const bool obeys = m ? (a_gives ? m->StartBathClient(a_abuser, "bath") : m->StartBathActor(a_abuser, "bath")) :
			                       NpcWillBathWith(a_target, a_abuser, a_gives);
			// the washer's scene is centred on the washed one: BathClient centres on the slave, BathActor inverts the roles
			RE::Actor* first = a_gives ? a_target : a_abuser;
			RE::Actor* second = a_gives ? a_abuser : a_target;
			if (!obeys) {
				Animator::PlayScenes(first, second, key, false, { 0, 1 });  // the start and the refusal (PlayJSONAnimation(1))
				if (m) {
					m->aa_ChooseAnswer("No");
				}
				SetBathing(a_target, false);
				SetBathing(a_abuser, false);
				Release(a_target, bath->waitTarget);
				Release(a_abuser, bath->waitAbuser);
				logger::info("bathing: {} {:08X} refused to {} {}", name, bath->target, a_gives ? "bath" : "be bathed by", NameOf(a_abuser));
				return;
			}
			g_bathing.insert(bath->target);
			g_bathing.insert(bath->abuser);
			Registry::SetRank(a_target, "DOMBathingMode", a_gives ? 3 : 4);  // 3 will clean the other, 4 will be cleaned
			Registry::SetRank(a_abuser, "DOMBathingMode", a_gives ? 4 : 3);
			if (m) {
				m->aa_ChooseAnswer("Strip");
			}
			bath->soapItem = TryFindWashProp(a_target);
			if (!bath->soapItem) {
				bath->soapItem = TryFindWashProp(a_abuser);
			}
			bath->soap = bath->soapItem != nullptr;
			// the scenes: the start, 1 .. n-3, n-2, n-1 (PlayJSONAnimations(1, n-3), then the last two) - every scene in order
			const int        n = Animator::SceneCount(key);
			std::vector<int> scenes;
			for (int i = 0; i < n; ++i) {
				scenes.push_back(i);
			}
			// Deviation: the bath's own steps below run on its timer (8 s + perfectionism), not on the scene's timers
			Animator::PlayScenes(first, second, key, false, scenes);
			bath->dirt = static_cast<float>(DirtLevel(a_target));
			logger::info("bathing: {} {:08X} {} {} ({}, soap {}, {} scene(s), dirt {})", name, bath->target, a_gives ? "bathes" : "is bathed by", NameOf(a_abuser), key,
				bath->soap, n, bath->dirt);
			After(bath->timer, [bath] {  // I 2815-2835: drip, soap, cleaning
				auto* t = ActorById(bath->target);
				auto* ab = ActorById(bath->abuser);
				if (!t || !ab) {
					EndBathWith(bath);
					return;
				}
				SetDrip(t);
				SetDrip(ab);
				if (bath->soap) {
					SetSoapy(t);
					ApplySoapBonus(t, bath->soapItem);
				}
				CleanDirt(t, bath->soap);
				RemoveTears(t);
				if (bath->soap) {
					SetSoapy(ab);
					ApplySoapBonus(ab, bath->soapItem);
				}
				bath->dirt -= 15.0f + bath->mod;
				After(bath->timer, [bath] {  // I 2836-2843
					auto* t2 = ActorById(bath->target);
					auto* ab2 = ActorById(bath->abuser);
					if (bath->soap && ab2) {
						SetUnsoapy(ab2);
					}
					if (t2) {
						SetDrip(t2);
					}
					if (ab2) {
						SetDrip(ab2);
					}
					bath->dirt -= 25.0f + bath->mod;
					After(bath->timer, [bath] { EndBathWith(bath); });
				});
			});
		}
	}

	void InteractBathing(RE::Actor* a_target, RE::Actor* a_abuser) { Wash(a_target, a_abuser, false); }  // I 2394
	void InteractHose(RE::Actor* a_target, RE::Actor* a_abuser) { Wash(a_target, a_abuser, true); }       // I 2573
	void InteractBathWith(RE::Actor* a_target, RE::Actor* a_abuser, bool a_gives)
	{
		ActorAlias::CatchRunaway(a_target);  // I 2732 / 2898 CheckRunningAway (missing in the port, 16.12)
		BathWith(a_target, a_abuser, a_gives);
	}

	void Install()
	{
		if (Has("Bathing in Skyrim.esp")) {  // BiS renewed (an ESL: local ids)
			g.washPropList = Look<RE::BGSListForm>(0x000DAE, "Bathing in Skyrim.esp");
			g.soapBonusSpellList = Look<RE::BGSListForm>(0x00008E, "Bathing in Skyrim.esp");
			g.getSoapyStyleFollowers = Look<RE::TESGlobal>(0x000018, "Bathing in Skyrim.esp");
			g.soapyAppearanceSpell = Look<RE::SpellItem>(0x000039, "Bathing in Skyrim.esp");
			g.soapyAppearanceAnimatedSpell = Look<RE::SpellItem>(0x00003B, "Bathing in Skyrim.esp");
			g.bis = true;
		} else if (Has("Bathing in Skyrim - Main.esp")) {  // BiS original
			g.washPropList = Look<RE::BGSListForm>(0x000DAE, "Bathing in Skyrim - Main.esp");
			g.batheAttemptSpellList = Look<RE::BGSListForm>(0x0269C1, "Bathing in Skyrim - Main.esp");
			g.soapBonusSpellList = Look<RE::BGSListForm>(0x0053CE, "Bathing in Skyrim - Main.esp");
			g.getSoapyStyleFollowers = Look<RE::TESGlobal>(0x01E84C, "Bathing in Skyrim - Main.esp");
			g.defaultBatheAttemptSpell = Look<RE::SpellItem>(0x027F54, "Bathing in Skyrim - Main.esp");
			g.soapyAppearanceSpell = Look<RE::SpellItem>(0x019CBA, "Bathing in Skyrim - Main.esp");
			g.soapyAppearanceAnimatedSpell = Look<RE::SpellItem>(0x022391, "Bathing in Skyrim - Main.esp");
			g.bis = true;
		}
		if (Has("Keep It Clean.esp")) {
			g.kicSoapItemList = Look<RE::BGSListForm>(0x1DF00F, "Keep It Clean.esp");
			g.locTypeShowerInInns = Look<RE::BGSKeyword>(0x11C0A2, "Keep It Clean.esp");
			g.kicAnimatedSoapShader = Look<RE::TESGlobal>(0x1A7503, "Keep It Clean.esp");
			g.kicSoapNoAnimationSpell = Look<RE::SpellItem>(0x1A7501, "Keep It Clean.esp");
			g.kicSoapAnimationSpell = Look<RE::SpellItem>(0x1606EF, "Keep It Clean.esp");
			if (Has("DOMKeepItClean.esp")) {
				g.kicSoapSpellList = Look<RE::BGSListForm>(0x000800, "DOMKeepItClean.esp");
			}
		}
		if (Has("Dirt and Blood - Dynamic Visuals.esp")) {
			constexpr auto p = "Dirt and Blood - Dynamic Visuals.esp"sv;
			g.dirtySoap = Look<RE::TESObjectMISC>(0x00082E, p);
			g.dirtySoapEffectSpell = Look<RE::SpellItem>(0x000800, p);
			g.dirtySpellClean = Look<RE::SpellItem>(0x000813, p);
			for (RE::FormID id : { 0x80Du, 0x80Eu, 0x80Fu, 0x83Bu, 0x810u, 0x811u, 0x812u, 0x83Au }) {  // dirt 1-4, blood 1-4 (190-197)
				if (auto* s = Look<RE::SpellItem>(id, p)) {
					g.dirtyPlayerSpells.push_back(s);
				}
			}
			// DoM bug, fixed: Dirty_CleaningEffect (197) was never loaded (only its NPC twin is) - the player's cleaning
			// effect is not removed by DoM either way, so nothing is added for it here
			for (RE::FormID id : { 0x840u, 0x83Fu, 0x81Du, 0x81Eu, 0x81Fu, 0x85Fu }) {  // NPC blood 1-5, NPC cleaning effect (201-206)
				if (auto* s = Look<RE::SpellItem>(id, p)) {
					g.dirtyNpcSpells.push_back(s);
				}
			}
			g.dab = true;
		}
		if (Has("WetFunction.esp")) {
			g.wetReduxSpell = Look<RE::SpellItem>(0x00182C, "WetFunction.esp");
			g.wetReduxMCM = Look<RE::TESForm>(0x000800, "WetFunction.esp");
		}
		if (Has("WetandCold.esp") && Has("DOMWetandCold.esp")) {
			g.wetNPCDripSpell = Look<RE::SpellItem>(0x000800, "DOMWetandCold.esp");
		}
		g.soap01 = Forms::PropAs<RE::TESObjectMISC>("DOM_Bathing", "soap01");
		g.waterList = Forms::Get<RE::BGSListForm>("DOMWaterList");
		g.waterfallList = Forms::Get<RE::BGSListForm>("DOMWaterfallList");
		logger::info("bathing: Bathing in Skyrim {}, Keep It Clean {}, Dirt and Blood {}, WetFunction {}, Wet and Cold drip {}; water lists {} / {}", g.bis,
			g.kicSoapItemList != nullptr, g.dab, g.wetReduxSpell != nullptr, g.wetNPCDripSpell != nullptr, g.waterList != nullptr, g.waterfallList != nullptr);
	}

	void OnGame()
	{
		g_bathing.clear();
		g_wet.clear();
	}

	void Define()
	{
		using C = Shim::Call;
		const auto B = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Bathing", a_fn, std::move(a_handler)); };
		Shim::Quiet("DOM_Bathing", "Initialize");  // Install
		for (const char* name : { "LogInfo", "LogTrace" }) {
			Shim::On("DOM_Bathing", name, [](C& c) {
				if (Opt("verboseMode")) {
					logger::info("bathing: {}", c.Arg<std::string>(0));
				}
			});
		}
		B("HudNotification", [](C& c) { Notify(c.Arg<std::string>(0)); });
		B("CleanDirt", [](C& c) {
			if (auto* a = c.Arg<RE::Actor*>(0)) {
				CleanDirt(a, c.Arg<bool>(1));
			}
		});
		B("TryFindWashProp", [](C& c) {
			auto* a = c.Arg<RE::Actor*>(0);
			RE::TESObjectMISC* prop = a ? TryFindWashProp(a) : nullptr;
			c.Return(prop);
		});
		B("ApplyWashPropSpell", [](C& c) {
			auto* a = c.Arg<RE::Actor*>(0);
			c.Return(a && ApplyWashPropSpell(a, c.Arg<RE::TESObjectMISC*>(1)));
		});
		B("ApplySoapBonus", [](C& c) {
			if (auto* a = c.Arg<RE::Actor*>(0)) {
				ApplySoapBonus(a, c.Arg<RE::TESObjectMISC*>(1));
			}
		});
		B("SetSoapy", [](C& c) {
			if (auto* a = c.Arg<RE::Actor*>(0)) {
				SetSoapy(a);
			}
		});
		B("SetUnsoapy", [](C& c) {
			if (auto* a = c.Arg<RE::Actor*>(0)) {
				SetUnsoapy(a);
			}
		});
		B("BiS_GetWashPropIndex", [](C& c) { c.Return(static_cast<std::int32_t>(BiSIndex(c.Arg<RE::TESObjectMISC*>(0)))); });
		B("KiC_GetWashPropIndex", [](C& c) { c.Return(static_cast<std::int32_t>(KiCIndex(c.Arg<RE::TESObjectMISC*>(0)))); });
		B("GetWetness", [](C& c) {
			auto* a = c.Arg<RE::Actor*>(0);
			c.Return(a ? WetLevel(a) * 10.0f : 0.0f);  // 415: WetFunction's value (the default cap is 10)
		});
		B("GetWetnessCap", [](C& c) { c.Return(10.0f); });  // 419 (WetFunction's MCM default; the live value is read when writing)
		B("SetWetness", [](C& c) {
			if (auto* a = c.Arg<RE::Actor*>(0)) {
				SetWetness(a, c.Arg<float>(1));
			}
		});
		B("SetDrip", [](C& c) {
			if (auto* a = c.Arg<RE::Actor*>(0)) {
				SetDrip(a);
			}
		});
		B("UnsetDrip", [](C& c) {
			if (auto* a = c.Arg<RE::Actor*>(0)) {
				UnsetDrip(a);
			}
		});
		B("isInWaterfall", [](C& c) {
			auto* a = c.Arg<RE::Actor*>(0);
			c.Return(a && IsInWaterfall(a));
		});
		B("isInShower", [](C& c) {
			auto* a = c.Arg<RE::Actor*>(0);
			c.Return(a && IsInShower(a));
		});
		B("isInWater", [](C& c) {
			auto* a = c.Arg<RE::Actor*>(0);
			c.Return(a && IsInWater(a));
		});
		B("IsBathing", [](C& c) { c.Return(IsBathing(c.Arg<RE::Actor*>(0))); });
		B("SetBathing", [](C& c) {
			if (auto* a = c.Arg<RE::Actor*>(0)) {
				SetBathing(a, c.Arg<bool>(1));
			}
		});
		B("DoNPCShower", [](C& c) { InteractBathing(c.Arg<RE::Actor*>(0), nullptr); });  // 515

		// --- DOM_Actor (A 16852-16935, 21844) -----------------------------------------------------------------------
		const auto A = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Actor", a_fn, std::move(a_handler)); };
		A("Interact_Bathing", [](C& c) { InteractBathing(c.SelfActor(), c.Arg<RE::Actor*>(0)); });
		A("get:is_bathing", [](C& c) { c.Return(IsBathing(c.SelfActor())); });
		A("set:is_bathing", [](C& c) {
			if (auto* a = c.SelfActor()) {
				SetBathing(a, c.Arg<bool>(0));
			}
		});
		A("CheckBathingDry", [](C& c) {
			if (auto* a = c.SelfActor()) {
				CheckBathingDry(a);
			}
		});
		A("CheckBathingEnd", [](C& c) {
			if (auto* a = c.SelfActor()) {
				if (auto* m = MindOf(a)) {
					if (DirtLevel(a) <= 50) {
						if (m->HasNextPunishmentReason(29)) {
							m->RemoveNextPunishmentReason(29);
						}
						m->SetNextPraiseReasonSilent(31);
					}
					m->CheckAndRegisterKink(15, 2.0f);
				}
			}
		});
		A("CheckBathClientEnd", [](C& c) {  // A 16909
			if (auto* m = MindOf(c.SelfActor())) {
				if (DirtLevel(c.SelfActor()) <= 50) {
					if (m->HasNextPunishmentReason(29)) {
						m->RemoveNextPunishmentReason(29);
					}
					m->SetNextPraiseReasonSilent(31);
				}
				m->CheckAndRegisterKink(80, 2.0f);  // "being a maid"
			}
		});
		A("CheckBathingAbuser", [](C& c) {  // A 16884
			if (auto* m = MindOf(c.SelfActor())) {
				m->TrainSkillSlaver(0.5f);
				m->CheckAndRegisterKink(104, 1.0f);
			}
		});
		A("CheckBathClientAbuser", [](C& c) {  // A 16889
			if (auto* m = MindOf(c.SelfActor())) {
				m->TrainSkillPredator(0.5f);
				m->CheckAndRegisterKink(100, 1.0f);  // "taking advantage of slaves"
			}
		});
		A("CheckBathActorAbuser", [](C& c) {  // A 16894
			if (auto* m = MindOf(c.SelfActor())) {
				m->TrainSkillDepraver(0.5f);
				m->CheckAndRegisterKink(105, 1.0f);  // "humiliating slaves"
			}
		});

		// the bathers and the hose (A 16852-16861; I 2573-3050, 1219-1300, 1676-1700)
		A("Interact_BathActor", [](C& c) { InteractBathWith(c.SelfActor(), c.Arg<RE::Actor*>(0), false); });
		A("Interact_BathClient", [](C& c) { InteractBathWith(c.SelfActor(), c.Arg<RE::Actor*>(0), true); });
		A("Interact_ShowerHose", [](C& c) { InteractHose(c.SelfActor(), c.Arg<RE::Actor*>(0)); });
		const auto I = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Interactor", a_fn, std::move(a_handler)); };
		I("Interact_BathActor", [](C& c) { InteractBathWith(c.Arg<RE::Actor*>(0), c.Arg<RE::Actor*>(2), false); });
		I("Interact_BathClient", [](C& c) { InteractBathWith(c.Arg<RE::Actor*>(0), c.Arg<RE::Actor*>(2), true); });
		I("Interact_ShowerHose", [](C& c) { InteractHose(c.Arg<RE::Actor*>(0), c.Arg<RE::Actor*>(2)); });
		I("CheckBathActorEnd", [](C& c) { if (auto* t = c.Arg<RE::Actor*>(0)) { CheckBathWithEnd(t, c.Arg<RE::Actor*>(2), false); } });
		I("CheckBathClientEnd", [](C& c) { if (auto* t = c.Arg<RE::Actor*>(0)) { CheckBathWithEnd(t, c.Arg<RE::Actor*>(2), true); } });
		// I 1219 / 1264: a captive answers through her mind (StartBathActor / StartBathClient), anyone else by her facets
		for (auto [fn, gives] : { std::pair{ "WillObeyForBathActor", false }, std::pair{ "WillObeyForBathClient", true } }) {
			I(fn, [gives](C& c) {
				auto* t = c.Arg<RE::Actor*>(0);
				auto* ab = c.Arg<RE::Actor*>(2) ? c.Arg<RE::Actor*>(2) : Player();
				const auto type = c.Arg<std::string>(3);
				if (auto* m = MindOf(t)) {
					c.Return(gives ? m->StartBathClient(ab, type) : m->StartBathActor(ab, type));
					return;
				}
				c.Return(t && NpcWillBathWith(t, ab, gives));
			});
		}

		// --- DOM_Keys (K 4261, 4660) ---------------------------------------------------------------------------------
		Shim::On("DOM_Keys", "DOMDoNPCShower", [](C& c) { InteractBathing(c.Arg<RE::Actor*>(0), Player()); });
		// DOM_Keys.DOMDoEntertain is ActorBehaviours.cpp's; its "shower" order calls InteractBathing
	}

	// for the leftovers port (DOM_Actor.wet_level, DOM_Interactor.Get/SetWetLevel): DOM_Bathing.GetWetness / SetWetness
	float Wetness(RE::Actor* a_actor) { return a_actor ? WetLevel(a_actor) * 10.0f : 0.0f; }
	void  SetWet(RE::Actor* a_actor, float a_value)
	{
		if (a_actor) {
			SetWetness(a_actor, a_value);
		}
	}
}
