#pragma once

// SKSE Menu Framework glue: one section "Chains of Dominion" in the framework's menu; modules add their pages.
#include "SKSEMenuFramework.h"

namespace CoD::Menu
{
	bool Available();  // SKSE Menu Framework is installed
	void AddPage(const char* a_name, SKSEMenuFramework::Model::RenderFunction a_render);
}
