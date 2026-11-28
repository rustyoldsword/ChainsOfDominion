#pragma once

namespace CoD::Status
{
	void InstallMenu();  // kDataLoaded
	void Refresh();      // main thread, about once a second: snapshot of the captives for the menu
}
