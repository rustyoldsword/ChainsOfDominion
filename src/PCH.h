#pragma once

#include "legacy/WorldSession.h"

#include <RE/Skyrim.h>
#include <SKSE/SKSE.h>

#include <spdlog/sinks/basic_file_sink.h>
#include <spdlog/spdlog.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

using namespace std::literals;

namespace logger = SKSE::log;

namespace CoD
{
	inline constexpr std::string_view kPluginName = "ChainsOfDominion"sv;
	// the content master: dialogue, voice, packages, items. Never edited by this mod.
	inline constexpr std::string_view kContent = "DiaryOfMine.esm"sv;

	// Data\SKSE\Plugins\ChainsOfDominion\<file>
	inline std::filesystem::path DataFile(std::string_view a_name)
	{
		return std::filesystem::current_path() / L"Data" / L"SKSE" / L"Plugins" / L"ChainsOfDominion" / std::filesystem::path(a_name);
	}

	// a message line for the player: Vitals HUD's message panel (shared with SL Survival) when it is shown, else the
	// top-left corner of the HUD (Papyrus Debug.Notification). Hud.cpp
	void Notify(const std::string& a_text);
	// a Yes / No message box; a_yes or a_no runs on the main thread when the player answers. false = not shown.
	bool Confirm(const std::string& a_text, std::function<void()> a_yes, std::function<void()> a_no = {});

	// the actor the player is talking to right now
	inline bool InDialogue(RE::Actor* a_actor)
	{
		auto* topics = RE::MenuTopicManager::GetSingleton();
		return a_actor && topics && topics->menuOpen && topics->speaker == a_actor->GetHandle();
	}

	inline std::string Lower(std::string_view a_text)
	{
		std::string out(a_text);
		std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return out;
	}
}
