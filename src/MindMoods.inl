// Extra member declarations of Mind for MindMoods.cpp (included inside struct Mind in MindState.h). Declarations only.

// CORE: DOM01.DOMZaz.wornMagicLeash(akRef) (DOM_ZAZ), read by the default MakeRunAway (DOM_Mind 6787)
bool zaz_wornMagicLeash() const;
// CORE: DOM01.DOMNPCTrainingRandom(akVictim, amount) (DOM_Core): random training of an NPC without a mind, returns the
// trained stat index 0..5; read by TrainForVampireFeed (DOM_Mind 4176)
int core_DOMNPCTrainingRandom(RE::Actor* akVictim, float amount);

// mood-local helpers (MindMoods.cpp)
void RelationshipDown(int a_floor);  // "if rank > floor: rank - 1", shared by several SetRelationshipToPlayer
