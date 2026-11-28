#include "PreyModule.h"

#include "legacy/Prey.h"

namespace CoD::PreyModule
{
	void Define() { DOMFW::Prey::Define(); }

	void Install() { DOMFW::Prey::Install(); }

	void Tick() { DOMFW::Prey::Tick(); }

	void OnGame() { DOMFW::Prey::Reset(); }
}
