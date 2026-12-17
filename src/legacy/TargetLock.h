#pragma once

// True Directional Movement's target lock during a capture (0.19.10). A lock held on the NPC when the abduction key is
// pressed kept turning the camera after the capture began (owner 23.11): the struggle and the capture animation move
// both actors and TDM kept chasing its target, so the camera spun. TDM's own Papyrus switch
// TrueDirectionalMovement.ToggleDisableTargetLock(mod, true) drops a lock that is already held (checked live 23.11:
// GetTargetLockState true -> false) and keeps it off until the same mod calls it with false. Called by name - nothing
// links against TDM; without TDM the call simply finds no script.
// The switch exists only since TDM 2.2.7: on 2.2.6 the script is there without the function, and the call crashed the
// game inside the SKSE task (bug report #20, 10.12.2026: EXCEPTION_ACCESS_VIOLATION reading 0x0 at SkyrimSE+1447D3E).
// Probe looks the function up once after the data is loaded; without it the lock is simply left alone.
namespace DOMFW::TargetLock
{
	// After kDataLoaded: is TDM's ToggleDisableTargetLock there? Logs found / too old / not installed.
	void Probe();

	// The abduction key was pressed on a target: drop TDM's lock and keep it off until Release (or a 120 s cap).
	void Hold(const char* a_why);
	// The attempt ended (outcome, escape, enslavement done): TDM may lock again.
	void Release(const char* a_why);
}
