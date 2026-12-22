#include "RestInternal.h"

#include "Forms.h"
#include "Registry.h"
#include "Settings.h"
#include "Vm.h"

// The module frame of the leftovers port: definition order, the delayed steps, the co-save record 'REST'.
namespace CoD::Rest
{
	namespace
	{
		constexpr std::uint32_t kRecord = 'REST';
		constexpr std::uint32_t kVersion = 1;

		struct Step
		{
			std::chrono::steady_clock::time_point at;
			std::function<void()>                 run;
		};
		std::vector<Step> g_steps;
	}

	namespace Detail
	{
		RE::Actor* Player() { return RE::PlayerCharacter::GetSingleton(); }

		RE::TESForm* CoreForm(std::string_view a_property) { return Forms::Prop("DOM_Core", a_property); }

		RE::Actor* ScriptActor(C& c, std::size_t a_index)
		{
			if (auto* alias = c.Arg<RE::BGSRefAlias*>(a_index)) {
				return alias->GetActorReference();
			}
			return c.Arg<RE::Actor*>(a_index);
		}

		float AnimSpeed() { return static_cast<float>(Settings::Num("AnimSpeedSec")) / 100.0f; }

		int FacetRank(RE::Actor* a_actor, std::string_view a_faction)
		{
			const int rank = Registry::Rank(a_actor, a_faction);
			return rank < 0 ? 0 : rank;
		}

		int RelationshipRank(RE::Actor* a_actor, RE::Actor* a_other)
		{
			auto* a = a_actor ? a_actor->GetActorBase() : nullptr;
			auto* b = a_other ? a_other->GetActorBase() : nullptr;
			auto* rel = a && b ? RE::BGSRelationship::GetRelationship(a, b) : nullptr;
			return rel ? 4 - static_cast<int>(rel->level.get()) : 0;  // as ActorExtras.cpp reads it (acquaintance = 0)
		}

		namespace
		{
			RE::BGSRefAlias* AliasOf(RE::Actor* a_actor)
			{
				const auto* person = a_actor ? Registry::Find(a_actor) : nullptr;
				auto*       quest = person ? RE::TESForm::LookupByID<RE::TESQuest>(person->aliasQuest) : nullptr;
				if (!quest || person->aliasID < 0) {
					return nullptr;
				}
				for (auto* base : quest->aliases) {
					if (base && base->aliasID == static_cast<std::uint32_t>(person->aliasID) && base->GetVMTypeID() == RE::BGSRefAlias::VMTYPEID) {
						return static_cast<RE::BGSRefAlias*>(base);
					}
				}
				return nullptr;
			}

			RE::VMHandle HandleOf(RE::BGSRefAlias* a_alias)
			{
				auto* vm = Vm::Get();
				auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
				return policy && a_alias ? policy->GetHandleForObject(RE::BGSRefAlias::VMTYPEID, a_alias) : RE::VMHandle{};
			}
		}

		RE::BSTSmartPointer<RE::BSScript::Object> ActorScript(RE::Actor* a_actor)
		{
			RE::BSTSmartPointer<RE::BSScript::Object> object;
			auto*                                     vm = Vm::Get();
			if (auto* alias = AliasOf(a_actor); alias && vm) {
				vm->FindBoundObject(HandleOf(alias), "DOM_Actor", object);
			}
			return object;
		}

		bool DispatchOnAlias(RE::Actor* a_actor, const char* a_function, RE::BSScript::IFunctionArguments* a_args)
		{
			auto* vm = Vm::Get();
			auto* alias = AliasOf(a_actor);
			if (!vm || !alias) {
				delete a_args;
				return false;
			}
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
			return vm->DispatchMethodCall(HandleOf(alias), "DOM_Actor", a_function, a_args, none);
		}
	}

	void After(float a_seconds, std::function<void()> a_step)
	{
		g_steps.push_back({ std::chrono::steady_clock::now() + std::chrono::milliseconds(static_cast<long long>(std::max(0.0f, a_seconds) * 1000.0f)), std::move(a_step) });
	}

	void Define()
	{
		Detail::DefineRoutes();  // first: the specific parts below take over some of its generic routes (none twice)
		Detail::DefineDrinks();
		Detail::DefineSack();
		Detail::DefineLeash();
		Detail::DefineFriends();
		Detail::DefineMarks();
		Detail::DefineInteractor();
		Detail::DefineAnimator();
		Detail::DefineGenerator();
		Detail::DefineDiary();
		Detail::DefineMcm();
		Detail::DefineWidget();
		Detail::DefineSlavers();
		Detail::DefineFragments();
		Detail::DefineGrab();     // the final port: the grab and an NPC's clothes (the bathers are Bathing.cpp's)
		Detail::DefinePersona();  // the personality files, memories, journals, the HSH home cell
	}

	void Install()
	{
		Detail::InstallSlavers();
		logger::info("rest: drinks, burlap sack, leash point, friends / witnesses, skin marks, slavers, MCM / widget natives ready (sack {}, leash point {})",
			Detail::CoreForm("DOMBurlapSack") ? "found" : "MISSING", Forms::Find("DOMLeashPoint") ? "found" : "missing");
	}

	void OnGame()
	{
		g_steps.clear();
		Detail::OnGameSack();
		Detail::OnGameSlavers();
		Detail::OnGameGrab();
		Detail::OnGamePersona();
		Detail::OnGameAnimator();
		Detail::OnGameRoutes();
	}

	void Tick()
	{
		if (!g_steps.empty()) {
			const auto now = std::chrono::steady_clock::now();
			std::vector<Step> due;
			for (auto it = g_steps.begin(); it != g_steps.end();) {
				if (it->at <= now) {
					due.push_back(std::move(*it));
					it = g_steps.erase(it);
				} else {
					++it;
				}
			}
			for (auto& step : due) {  // a step may queue the next one (After): it runs on a later tick
				if (step.run) {
					step.run();
				}
			}
		}
		Detail::TickMarks();
		Detail::TickLeash();
		Detail::TickSlavers();
	}

	void Save(SKSE::SerializationInterface* a_serde)
	{
		if (!a_serde->OpenRecord(kRecord, kVersion)) {
			logger::error("rest: co-save record could not be opened");
			return;
		}
		Detail::Writer w{ a_serde };
		Detail::SaveSack(w);
		Detail::SaveFriends(w);
		Detail::SaveMarks(w);
		Detail::SaveLeash(w);
		Detail::SaveHome(a_serde);  // its own record, after 'REST'
	}

	void Load(SKSE::SerializationInterface* a_serde, std::uint32_t a_version, std::uint32_t)
	{
		Revert();
		if (a_version != kVersion) {
			logger::warn("rest: co-save record version {} unknown (this build writes {}) - skipped", a_version, kVersion);
			return;
		}
		Detail::Reader r{ a_serde };
		const bool ok = Detail::LoadSack(r) && Detail::LoadFriends(r) && Detail::LoadMarks(r) && Detail::LoadLeash(r);
		if (!ok) {
			logger::warn("rest: co-save record truncated - the rest of it is dropped");
		}
	}

	void Revert()
	{
		g_steps.clear();
		Detail::RevertSack();
		Detail::RevertFriends();
		Detail::RevertMarks();
		Detail::RevertLeash();
		Detail::RevertHome();
	}
}
