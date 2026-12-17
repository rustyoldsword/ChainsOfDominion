#include "Menu.h"

namespace CoD::Menu
{
	bool Available()
	{
		static const bool installed = SKSEMenuFramework::IsInstalled();
		return installed;
	}

	void AddPage(const char* a_name, SKSEMenuFramework::Model::RenderFunction a_render)
	{
		if (!Available()) {
			static bool said = false;
			if (!said) {
				said = true;
				logger::warn("menu: SKSE Menu Framework is not installed - settings can only be changed in Settings.user.json");
			}
			return;
		}
		SKSEMenuFramework::SetSection("Chains of Dominion");
		SKSEMenuFramework::AddSectionItem(a_name, a_render);
	}

	ImGuiMCP::ImTextureID Icon(std::string_view a_id)
	{
		static std::mutex                                             lock;
		static std::unordered_map<std::string, ImGuiMCP::ImTextureID> cache;
		std::scoped_lock                                              guard(lock);
		std::string                                                   key(a_id);
		auto                                                          it = cache.find(key);
		if (it == cache.end()) {
			const auto            path = std::format("Data/Interface/ChainsOfDominion/icons/{}.png", key);
			ImGuiMCP::ImTextureID texture = nullptr;
			if (Available() && std::filesystem::exists(std::filesystem::current_path() / path)) {
				texture = SKSEMenuFramework::LoadTexture(path);
			}
			it = cache.emplace(key, texture).first;
		}
		return it->second;
	}
}
