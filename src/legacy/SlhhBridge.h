#pragma once

// SexLab Horrible Harassment (SLHH Expansion 3.85) owns the player from the moment a harasser's bump line fires
// (quest SLHH leaves stage 0) through the struggle (SLHHMonitorScript) to the end of its SexLab scene (stage 150).
// It reads no flag of ours, and nothing of ours knew it was running, so BaboDialogue's Story Manager events, Public
// Whore and our own knocked-out menu could start on top of it. While SLHH is busy this module holds bit 8 of the
// shared _SG_SceneBusy; the other direction (SLHH not starting while a bit is set) is the condition block in
// "SLHH - Patches.esp".
//
// The bit mirrors SLHH's live quest stages on the 100 ms tick. SLHH waits game hours in some of its stages, so a
// stuck or slow quest must not silence everything else for good: one episode holds the bit for at most MaxHold
// seconds, then lets go until SLHH has been idle once. Nothing here needs SLHH: without the plugin Busy() is false.
namespace Slhh
{
	struct Settings
	{
		bool  enabled{ true };     // hold bit 8 while SLHH runs
		bool  respect{ true };     // refuse the knocked-out menu's captures while it runs
		float maxHold{ 600.0f };   // seconds one episode may hold the bit (0 = no limit)
	};

	void Configure(const Settings& a_settings);
	bool Installed();

	// why SLHH is busy (log and player message), or nullptr when it is idle, absent or respect is off
	const char* BusyReason();

	void Tick(float a_seconds);  // main thread: mirror into SceneGuard bit 8
	void Reset();                // load / new game
}
