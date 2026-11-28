// Extra member declarations of Mind for MindTraining.cpp (included inside struct Mind in MindState.h). Declarations only.

// DOM_Util.SetFactionRank (418): > 127 -> 127, > 0 -> set, else removed when a member. Implemented in MindTraining.cpp.
void UtilSetFactionRank(std::string_view a_faction, int a_rank);
void UtilSetFactionRank(RE::TESFaction* a_faction, int a_rank);
// CORE: DOM_Mind.UpdateCombatStrength (16099, combat section, out of scope) - called by the combat_training setter
// (14355) with the value before the change; a no-op is fine until the combat block is ported.
void UpdateCombatStrength(float initialTraining);
