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
}
