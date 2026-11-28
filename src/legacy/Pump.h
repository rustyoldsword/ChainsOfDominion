#pragma once

// Runs a_step on the main thread about every a_period until it returns false. Never re-post a task from inside a task:
// SKSE's ProcessTasks drains its queue until it is empty, so a task that adds itself again never lets the frame end
// (0.17.0 hung the game on the first struggle that way). A helper thread posts one task at a time instead.
namespace DOMFW
{
	inline void RunEvery(std::chrono::milliseconds a_period, std::function<bool()> a_step)
	{
		auto step = std::make_shared<std::function<bool()>>(std::move(a_step));
		std::thread([a_period, step] {
			auto alive = std::make_shared<std::atomic_bool>(true);
			auto queued = std::make_shared<std::atomic_bool>(false);
			while (alive->load()) {
				std::this_thread::sleep_for(a_period);
				if (!queued->exchange(true)) {
					SKSE::GetTaskInterface()->AddTask([alive, queued, step] {
						queued->store(false);
						if (!(*step)()) {
							alive->store(false);
						}
					});
				}
			}
		}).detach();
	}
}
