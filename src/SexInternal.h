#pragma once

#include "Mind.h"
#include "MindState.h"
#include "Vm.h"

// Shared by Sex.cpp, SexOStim.cpp and Bathing.cpp only: the DOM_Sexlab steps the OStim path reuses (DoM's DOM_Ostim
// calls them on DOM_Sexlab too) and small helpers. Main thread unless a function says otherwise.
namespace CoD::Sex::detail
{
	using MindT = Mind::Mind;

	inline RE::Actor* Player() { return RE::PlayerCharacter::GetSingleton(); }
	inline std::string NameOf(RE::Actor* a_actor) { return a_actor ? std::string(a_actor->GetDisplayFullName()) : std::string("nobody"); }
	inline RE::FormID IdOf(RE::Actor* a_actor) { return a_actor ? a_actor->GetFormID() : 0; }

	// DOM_Util tag strings ("A,B,C")
	std::vector<std::string> SplitTags(std::string_view a_tags);
	std::string              AddTag(const std::string& a_tags, const std::string& a_tag);
	bool                     StringHasTag(std::string_view a_tags, std::string_view a_tag);  // DOM_Util.StringHasTag (case-insensitive)
	bool                     Contains(std::string_view a_text, std::string_view a_part);     // StringUtil.Find >= 0 (case-insensitive)

	// a captive's mind (nullptr for the player and NPCs that are not captives)
	MindT* MindOf(RE::Actor* a_actor);

	// --- DOM_Sexlab steps (Sex.cpp) ---------------------------------------------------------------------------------
	void SetAnimatingFaction(RE::Actor* a_actor);    // 179 (SexLab's animating faction, when SexLab is loaded)
	void ClearAnimatingFaction(RE::Actor* a_actor);  // 169
	bool IsMarkedAnimating(RE::Actor* a_actor);      // DOM_Ostim 1113: DOMAnimatingFaction rank 2 or SexLab's faction
	void GetReadyForScene(RE::Actor* a_actor);       // 948 (DoStandUpAndCalm + DOMAnimatingFaction 2)
	bool IsActorPlayer(const std::vector<RE::Actor*>& a_actors);  // 969
	bool IsTiedActor(RE::Actor* a_actor);                          // 750
	bool IsAggressiveScene(std::size_t a_nac, RE::Actor* a_first, bool a_punishment);  // 1344
	int  GetActorSex(RE::Actor* a_actor);                          // 768 (the mind's actorSex % 2, else the base sex)
	void ActorsFlagsForScene(const std::vector<RE::Actor*>& a_actors, bool a_hasPlayer, bool a_aggressive, const std::string& a_tags);  // 1269
	void ActorsStartScene(const std::vector<RE::Actor*>& a_actors, const std::vector<std::string>& a_tagList, bool a_v, bool a_a, bool a_o, bool a_same);  // 1303
	void HandleSexStartNPC(RE::Actor* a_actor, bool a_v, bool a_a, bool a_o, bool a_same);  // 892
	void StartPunishingByActor(RE::Actor* a_slave, RE::Actor* a_abuser, const std::string& a_reason, const std::string& a_type);  // A 12935

	// the scene-busy bus: a DoM scene with the player holds bit 1 while it runs (legacy\SceneGuard). The captives of
	// a_scene are remembered: while one of them is still in a SexLab / OStim scene the bit outlives its timeout.
	void HoldBus(bool a_held, const char* a_why, const std::vector<RE::Actor*>& a_scene = {});

	// --- async Papyrus ------------------------------------------------------------------------------------------------
	// arguments packed by hand (a script-typed array handed back as Papyrus gave it)
	class RawArgs final : public RE::BSScript::IFunctionArguments
	{
	public:
		explicit RawArgs(std::vector<RE::BSScript::Variable> a_args) : _args(std::move(a_args)) {}
		bool operator()(RE::BSScrapArray<RE::BSScript::Variable>& a_dst) const override
		{
			a_dst.resize(static_cast<std::uint32_t>(_args.size()));
			for (std::size_t i = 0; i < _args.size(); ++i) {
				a_dst[static_cast<std::uint32_t>(i)] = _args[i];
			}
			return true;
		}

	private:
		std::vector<RE::BSScript::Variable> _args;
	};

	// a callback that hops to the main thread before it runs (callbacks may arrive on the VM thread)
	inline Vm::Callback OnMain(std::function<void(RE::BSScript::Variable)> a_fn)
	{
		return Vm::OnResult([fn = std::move(a_fn)](RE::BSScript::Variable a_result) {
			SKSE::GetTaskInterface()->AddTask([fn, a_result]() mutable { fn(std::move(a_result)); });
		});
	}

	// a delayed main-thread step: one background sleep, then one task (never re-queued from inside a task)
	inline void After(std::chrono::milliseconds a_delay, std::function<void()> a_fn)
	{
		std::thread([a_delay, fn = std::move(a_fn)]() mutable {
			std::this_thread::sleep_for(a_delay);
			SKSE::GetTaskInterface()->AddTask(std::move(fn));
		}).detach();
	}

	inline std::vector<RE::Actor*> ActorsOf(const RE::BSScript::Variable& a_var)
	{
		std::vector<RE::Actor*> out;
		if (!a_var.IsArray()) {
			return out;
		}
		auto array = a_var.GetArray();
		if (!array) {
			return out;
		}
		for (std::uint32_t i = 0; i < array->size(); ++i) {
			auto& v = (*array)[i];
			if (v.IsObject()) {
				if (auto* actor = v.Unpack<RE::Actor*>()) {
					out.push_back(actor);
				}
			}
		}
		return out;
	}

	inline std::vector<std::string> StringsOf(const RE::BSScript::Variable& a_var)
	{
		std::vector<std::string> out;
		if (!a_var.IsArray()) {
			return out;
		}
		auto array = a_var.GetArray();
		if (!array) {
			return out;
		}
		for (std::uint32_t i = 0; i < array->size(); ++i) {
			auto& v = (*array)[i];
			if (v.IsString()) {
				out.emplace_back(v.GetString());
			}
		}
		return out;
	}
}
