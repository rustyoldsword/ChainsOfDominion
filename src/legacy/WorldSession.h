#pragma once
#include <atomic>
#include <cstdint>
namespace WorldSession {
 inline std::atomic<std::uint64_t> epoch{1};
 inline std::atomic_bool ready{false};
 inline std::uint64_t Current() { return epoch.load(); }
 inline bool Valid(std::uint64_t e) { return ready.load() && e == Current(); }
 inline void Stop() { ready = false; ++epoch; }
 inline void Start() { ready = true; }
}
