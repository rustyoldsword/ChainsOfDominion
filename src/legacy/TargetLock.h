#pragma once

// True Directional Movement's target lock during a capture (0.19.10). A lock held on the NPC when the abduction key is
// pressed kept turning the camera after the capture began (owner 23.11): the struggle and the capture animation move
// both actors and TDM kept chasing its target, so the camera spun. TDM's own Papyrus switch
// TrueDirectionalMovement.ToggleDisableTargetLock(mod, true) drops a lock that is already held (checked live 23.11:
// GetTargetLockState true -> false) and keeps it off until the same mod calls it with false. Called by name - nothing
// links against TDM; without TDM the call simply finds no script.
namespace DOMFW::TargetLock
{
	// The abduction key was pressed on a target: drop TDM's lock and keep it off until Release (or a 120 s cap).
	void Hold(const char* a_why);
	// The attempt ended (outcome, escape, enslavement done): TDM may lock again.
	void Release(const char* a_why);
}
