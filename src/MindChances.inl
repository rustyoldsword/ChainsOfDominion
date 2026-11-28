// Extra member declarations of Mind for MindChances.cpp (included inside struct Mind in MindState.h). Declarations only.

// CORE: DOM_Actor.has_weapon as the number the script multiplies with (A 4380, DOMHasWeapon rank; 0 = none)
float aa_has_weapon_value() const;
// CORE: DOM_Actor.has_armor as a number (A 4487, DOMHasArmor rank; 0 = none)
float aa_has_armor_value() const;
// CORE: DOM_Actor.has_jewelry as a number (DOMHasJewelry rank; 0 = none)
float aa_has_jewelry_value() const;
// CORE: DOM_Actor.has_gold as a number (the gold the slave carries; 0 = none)
float aa_has_gold_value() const;

// local to MindChances.cpp
bool MoodIs(std::string_view a_name) const;  // Papyrus `mood == "<name>"` (string compare, case-insensitive)
int  GetWeatherType() const;                 // DOM_Util.GetWeatherType(akRef) (DOM_Util 131)
