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

		bool Toggle(bool a_disable)
		{
			auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			if (!vm) {
				return false;
			}
			RE::BSFixedString mod{ "ChainsOfDominion" };
			bool              disable = a_disable;
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
			return vm->DispatchStaticCall("TrueDirectionalMovement", "ToggleDisableTargetLock",
				RE::MakeFunctionArguments(std::move(mod), std::move(disable)), none);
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
