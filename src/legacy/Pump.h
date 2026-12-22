#pragma once

// The delayed main-thread steps every module uses. Never re-post a task from inside a task: SKSE's ProcessTasks drains
// its queue until it is empty, so a task that adds itself again never lets the frame end (0.17.0 hung the game on the
// first struggle that way). A helper thread posts one task at a time instead.
//
// R8 (audit 19.12): a step belongs to the game session it was scheduled in. Each helper keeps the WorldSession epoch of
// the moment it was called; after a save was loaded (or a new game started) the step does not run and a repeating step
// ends - a bath, a capture scene, an AI-driven player or a capture of the old game never runs in the new one. A Papyrus
// Wait() in DoM is cut off by a load the same way (the stack of the old game is gone).
namespace DOMFW
{
	// Runs a_step on the main thread about every a_period until it returns false (or a save is loaded).
	// a_acrossLoads: only for a pump that owns a "running" flag only its own step clears and whose work is checked
	// every tick on its own (Ragdoll, StruggleSound) - dropping its step at a load would leave the pump flagged as
	// running for good.
	inline void RunEvery(std::chrono::milliseconds a_period, std::function<bool()> a_step, bool a_acrossLoads = false)
	{
		auto       step = std::make_shared<std::function<bool()>>(std::move(a_step));
		const auto epoch = WorldSession::Current();
		std::thread([a_period, step, epoch, a_acrossLoads] {
			auto alive = std::make_shared<std::atomic_bool>(true);
			auto queued = std::make_shared<std::atomic_bool>(false);
			while (alive->load()) {
				std::this_thread::sleep_for(a_period);
				if (!queued->exchange(true)) {
					SKSE::GetTaskInterface()->AddTask([alive, queued, step, epoch, a_acrossLoads] {
						queued->store(false);
						if (!a_acrossLoads && !WorldSession::Valid(epoch)) {
							alive->store(false);  // a save was loaded since it was scheduled
							return;
						}
						if (!(*step)()) {
							alive->store(false);
						}
					});
				}
			}
		}).detach();
	}

	// Runs a_fn once on the main thread after a_delay - unless a save was loaded in between (one background sleep,
	// then one task). The one copy behind CoreKeys' and Sex's After() and the other delayed single steps.
	inline void After(std::chrono::milliseconds a_delay, std::function<void()> a_fn)
	{
		const auto epoch = WorldSession::Current();
		std::thread([a_delay, epoch, fn = std::move(a_fn)]() mutable {
			std::this_thread::sleep_for(a_delay);
			SKSE::GetTaskInterface()->AddTask([epoch, fn = std::move(fn)] {
				if (WorldSession::Valid(epoch) && fn) {
					fn();
				}
			});
		}).detach();
	}
}
