#include "TargetLock.h"

#include "Pump.h"

namespace DOMFW::TargetLock
{
	namespace
	{
		using Clock = std::chrono::steady_clock;

		constexpr auto kCap = std::chrono::seconds(120);  // never leave TDM's lock switched off for good

		std::mutex        g_lock;
		bool              g_held{ false };
		std::uint32_t     g_generation{ 0 };
		Clock::time_point g_since;
		std::atomic_bool  g_available{ false };  // Probe found TrueDirectionalMovement.ToggleDisableTargetLock

		bool HasGlobalFunction(RE::BSScript::Internal::VirtualMachine* a_vm, const char* a_script, std::string_view a_function)
		{
			RE::BSTSmartPointer<RE::BSScript::ObjectTypeInfo> info;
			if (!a_vm->GetScriptObjectType(a_script, info) || !info) {
				return false;
			}
			auto* funcs = info->GetGlobalFuncIter();
			for (std::uint32_t i = 0; funcs && i < info->GetNumGlobalFuncs(); ++i) {
				if (funcs[i].func && std::string_view(funcs[i].func->GetName().c_str()) == a_function) {
					return true;
				}
			}
			return false;
		}

		bool Toggle(bool a_disable)
		{
			auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			if (!vm || !g_available) {
				return false;
			}
			RE::BSFixedString mod{ "ChainsOfDominion" };
			bool              disable = a_disable;
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
			return vm->DispatchStaticCall("TrueDirectionalMovement", "ToggleDisableTargetLock",
				RE::MakeFunctionArguments(std::move(mod), std::move(disable)), none);
		}
	}

	void Probe()
	{
		const bool dll = GetModuleHandleW(L"TrueDirectionalMovement.dll") != nullptr;
		auto*      vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
		const bool found = dll && vm && HasGlobalFunction(vm, "TrueDirectionalMovement", "ToggleDisableTargetLock");
		g_available = found;
		if (found) {
			logger::info("target lock: TDM found (ToggleDisableTargetLock) - its lock is released during a capture");
		} else if (dll) {
			logger::warn("target lock: TDM found without ToggleDisableTargetLock (older than 2.2.7) - its lock is left alone during a "
						 "capture; update TDM to 2.2.7 or newer");
		} else {
			logger::info("target lock: TDM not installed");
		}
	}

	void Hold(const char* a_why)
	{
		std::uint32_t generation = 0;
		{
			std::scoped_lock lock(g_lock);
			g_since = Clock::now();
			if (g_held) {
				return;  // already off; the cap now counts from this press
			}
			if (!Toggle(true)) {
				return;  // no TDM
			}
			g_held = true;
			generation = ++g_generation;
		}
		logger::info("target lock: TDM lock dropped and kept off ({})", a_why);
		RunEvery(std::chrono::seconds(1), [generation] {
			{
				std::scoped_lock lock(g_lock);
				if (!g_held || g_generation != generation) {
					return false;
				}
				if (Clock::now() - g_since < kCap) {
					return true;
				}
			}
			Release("120 s cap");
			return false;
		});
	}

	void Release(const char* a_why)
	{
		{
			std::scoped_lock lock(g_lock);
			if (!g_held) {
				return;
			}
			g_held = false;
			Toggle(false);
		}
		logger::info("target lock: TDM lock allowed again ({})", a_why);
	}
}
