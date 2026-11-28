# Diary of Mine 8.5.6f — personality generator contract

Scope: what `DOM_Generator` (and the parts of `DOM_Mind`, `DOM_Core`, `DOM_Util`, `DOM_Diary` it calls) does when
an NPC gets a personality, written so that C++ can produce the same faction ranks from the same inputs.
Read-only analysis; nothing in `mods\`, `work\DoM_Framework` or the existing NG files was changed.

Sources
- Papyrus 8.5.6f: `Scripts\Source\*.psc` of the Diary of Mine 8.5.6f mod folder. Cited as `Function:line`; without a
  script name the function is in `DOM_Generator.psc`.
- Papyrus 8.4.1 (for section 6): `Scripts\Source\*.psc` of the Diary of Mine 8.4.1 mod folder.
- Compiled `DOM_Generator.pex` / `DOM_Util.pex` of 8.5.6f, disassembled to confirm literals and evaluation order
  (section 2).
- Data: `SKSE\Plugins\StorageUtilData\Diary Of Mine\PersonalityTraits.json`, `Descriptions.json`,
  `KinkReasons.json`, `Settings.json`, `NPC\*.json` (2625 files), `Names\*.txt`.
- Forms: `data\forms.json` (bindings), written `EditorID (xxxxxx)` for `DiaryOfMine.esm` and
  `EditorID (Plugin|xxxxxx)` otherwise.
- Old native port: `src\Generator.cpp` of Diary Of Mine Framework (reproduces 8.4.1).

Terms
- "raw rank" = `Actor.GetFactionRank(f)`: the stored rank, negative when the actor is not a member.
- "member" = `Actor.IsInFaction(f)` (the NG convention is `Forms::InFaction`: an entry whose rank is not -1; see
  open question Q2).
- `U()` = one call of `RandomUniform()`, the seeded generator. "engine RNG" = `Utility.RandomFloat/RandomInt`,
  which is not seeded and cannot be reproduced.
- Defaults are script property defaults. `Settings.json` is only loaded from an MCM button.

---

## 0. Papyrus semantics the port has to mirror

| Topic | Rule |
|---|---|
| Int | signed 32 bit; `+ - *` wrap silently (the generator relies on this, section 2.2). `%` is the C remainder (sign of the dividend). |
| Float | IEEE single. Every operation is a separate single-precision operation in source order: no double intermediates, no fused multiply-add, no reordering (`/fp:precise` or `/fp:strict`, no `/fp:fast`). |
| `x as int` (float) | truncation toward zero. |
| `i as float`, int op float | the int is converted to single first (round to nearest). |
| Float literals | `0.6`, `0.3`, `0.02` ... are singles: write `0.6f`, not `0.6`. |
| String `==` | case-insensitive. `StringUtil.Find(s, sub)` is case-insensitive too and returns -1 when `s` is empty. |
| `DOM_Util.SetFactionRank(a, f, r)` (`DOM_Util:418`, imported: an unqualified `SetFactionRank(...)` in the generator is this one) | `f == None`: nothing. `r > 127`: rank 127. `r > 0`: rank r. `r <= 0`: `RemoveFromFaction` if a member. **A value of 0 is never stored.** |
| `akRef.SetFactionRank(f, r)` | the engine function: stores r as is, including 0 and negative values. |
| `DOM_Util.GetFactionRankFloat` (`:407`) | not a member: 0.0. Else the rank as float, +256 when negative. |
| `DOM_Util.GetFactionRankInt` (`:453`) | not a member: 0. Else the raw rank. |
| `DOM_Util.GetFactionRankDate` (`:393`) | not a member of the days faction: 0.0. Else days + months + years ranks **added without scaling** (quirk). |
| `JsonUtil` | file names are relative to `Data\SKSE\Plugins\StorageUtilData\`. Keys are case-insensitive (stored lower-case). Values live in typed sections: `int`, `float`, `string`, `intList`, `floatList`, `stringList`, `formList`. A missing key returns the default argument; a missing list returns an empty array. |
| Script variables | `seed`, the `__xxx` arrays and the `readJSON...` toggles are fields of the one `DOM_Generator` instance (quest `DOM02Topic`, 0ED87C): shared by all actors and all script threads, and saved with the game. |

Property bindings that are easy to get wrong: `DOM_Generator.DOM01` is `DOM_Core` (quest `DOM01`, 000D61),
`DOM04` is `DOM_Diary` (98EAFB), `DOMPAH` and `DOMZaz` are scripts on the `DOM01` quest.

---

## 1. Entry points and call graph

### 1.1 Entry points

| Entry | Line | Called from | Result |
|---|---|---|---|
| `GetNPCTraits(Actor)` | 4660 | 21 call sites: `DOM_Mind.SetPersonality:1083`, `DOM_Keys:10394` (`isOverwhelmed`), `DOM_Core` (3211, 3888, 4177, 4296, 5106, 6403, 6425, 6712, 6723, 8329), `DOM_API` (7), `DOM_Interactor:1091`, two perk / dialogue fragments, and the generator itself | float[12]; generates and stores everything on the first call for an actor |
| `Get{Place,Job,Employer,Trainer,Class}OfOriginIndex` | 9555, 9310, 9444, 9477, 9528 | `GetTraitBonusForActor`, the virginity defaults, `GetNPCWealth`, `DOM_Core.CloneOrNot:8880-8884` | origin index, cached in a faction |
| `GetVirginStatus(Actor)` | 7798 | `DOM_Mind.SetPersonality:1158`, `WriteActorJSON` | int[5] |
| `GetTrainingStatsFromFactionsOrRead`, `GetTrainingStatsFromFactions` | 6690, 6853 | `DOM_Mind.SetPersonality:1096-1097` | training / counter factions and mind state |
| `ReadBaseTraits(Actor)` | 5643 | `DOM_Mind.SetPersonality:1086` | float[12], -1 = no base value |
| `SetMemories(DOM_Mind)` | 6124 | `DOM_Mind.SetPersonality:1180` | diary memories from the JSON file |
| `GetNumberOfKinks`, `GetHiddenKinksNumber`, `GetHiddenKink`, `GetKnownKinksNumber`, `GetKnownKink` | 3677, 7046, 7126, 7086, 7167 | `DOM_Mind.SetKinks` family | kink count and JSON kinks |
| `Restore_Persona`, `ReadActorJSON`, `Alter_*`, `Zombie_Persona`, `EraseMemoryActor` | 9085, 5826, 8914-9145 | spells and MCM buttons | not on the capture path |

`GetPersonalityGenerated:5089` and `GetPersonalityReadOrGenerated:5110` ("ignore the factions") are only reached
from `ReadActorJSON` for an actor that is not a DoM actor.

### 1.2 First contact: `GetNPCTraits` (4660-4696)

```
GetNPCTraits(a)
|- a == None                      -> empty array
|- member of DOMHasPersonality    -> (rank 0: wait 1 s up to 10 times; still 0 after 10 s: force rank 1)
|                                    return GetTraitsFromFactions(a)                 [nothing generated]
|- a.SetFactionRank(DOMHasPersonality, 0)                                            ["being generated"]
|- unique && !readJSONForUniques, or !unique && !readJSONForSpawned
|    -> GetPersonalityFromFactionOrGenerated(a)                       5041
|- else GetPersonalityFromFactionOrReadOrGenerated(a)                 5061
|    |- OpenActorJSON(a) == "" -> GetPersonalityFromFactionOrGenerated(a)
|    |- GetTraitsFromFactionOrReadOrGenerated(a)                      5284   [message box, section 5.3]
|    |- SetNPCTraits(a, traits); a.SetFactionRank(DOMHasPersonality, 1)
|    |- SetVirginStatus(a, GetVirginStatusReadOrGenerated(a))         7460
|    |- GetTrainingStatsFromFactionsOrRead(a)                         6690
|    `- GetActorKinksRead(a)                                          6214
`- CheckPotentialSlaverFaction(a, traits)                             4727

GetPersonalityFromFactionOrGenerated(a)                               5041
|- GetTraitsFromFactionOrGenerated(a)                                 5454
|    |- GetTraitsGenerated(a)                                         5511   [always runs, always draws]
|    |    |- seed from DOMRandomSeed / local FormID                           (section 2.2)
|    |    |- 12 x Random3N
|    |    |- GetTraitBonusForActor(a)                                 4308
|    |    |    |- GetTraitBonus(list) x N, Random3*Bonus
|    |    |    `- Get{Place,Job,Employer,Trainer,Class}OfOriginIndex + DOM04.Get*OfOriginName
|    |    |- 1 x RandomUniform (submissive / dominant)
|    |    `- 3 x Random3PlaceBonus (Morality, Confidence, Assistance)
|    `- a trait whose faction the actor is already a member of keeps the faction rank
|- SetNPCTraits(a, traits)                                            4698
|- a.SetFactionRank(DOMHasPersonality, 1)
|- SetVirginStatus(a, GetVirginStatusGenerated(a))                    7518   [up to 5 x RandomUniform]
`- DOMPAH.CheckTrainingFactions(a)                                    [returns at once without paradise_halls.esm]
```

`CheckPotentialSlaverFaction` runs only on the generating call, never when the traits are read back.

### 1.3 Capture path

`DOM_SlaveManager.AddActor:453-460` -> `DOM_Mind.AfterAssign:603` -> `ClearValues:848` -> `SetProperties` ->
`SetPersonality(newActor):1072`:

```
SetPersonality
|- save GetBaseActorValue aggression / confidence / assistance / morality; SetActorValue("aggression", 0)
|- TraitsArray = DOMGenerator.GetNPCTraits(akRef)           1083   -> SetDefaultTraits (DOM_Mind:22026)
|- DOMGenerator.ReadBaseTraits(akRef)                       1086   -> SetBaseTraits   (DOM_Mind:22041)
|- CheckFacets()                                            1090   45 facets + 45 inverse facets (script state)
|- DOMGenerator.GetTrainingStatsFromFactionsOrRead(akRef)   1096   only with a JSON file
|- DOMGenerator.GetTrainingStatsFromFactions(self)          1097   factions -> mind
|- lifestyle orders from factions                           1101-1150
|- DOMGenerator.GetVirginStatus(akRef) -> SetVirginStatus   1158   (DOM_Mind:22065 -> SetVirginStatusFactions)
|- IntegrateSexLabStats / ResetSexLabStats, outfit          1161-1173
|- SetPunishmentReasonsFromFactions, SetPraiseReasonsFromFactions
|- SetKinks(0)                                              1177   DOM_Mind:18139 (section 4.3)
|- CheckMood, CheckFactions
`- DOMGenerator.SetMemories(self)                           1180
```

Before that, `DOM_Core.CloneOrNot:8880-8884` reads the five origin indices (before the vanilla job factions are
removed) and writes them back with `Set*OfOrigin` at 8912-8916.

Two timing facts decide what a captured actor gets:

1. **Traits are usually generated before the capture.** `DOM_Keys.isOverwhelmed:10394`, the info dialogues and
   the price / recruit checks all call `GetNPCTraits`. `SetPersonality` then only reads the factions back.
2. **If the first call is the one in `SetPersonality`** (for example an unconscious target, where `isUnaware` is
   skipped), `LockActor` has already set morality, confidence and assistance to 0 with `SetAV`
   (capture-behaviour-contract.md, step C2). The three "AI data" adjustments of section 3.4 then all take their
   `x < 1` branch.

---

## 2. Random number generator

### 2.1 The seeded generator (4615-4656)

One script variable, `int seed = 0` (4617). `RandomUniform` is a 32-bit linear congruential generator. The `.pex`
contains exactly: `imul t, 1103515245, seed`; `iadd t, t, 12345`; `imod t, t, -2147483648`; `assign seed, t`;
`cast f, seed`; `fdiv f, f, 2147483648.0`; `Math.Abs(f)`. The source literal `0x80000000` is the int
-2147483648, so the modulo does nothing except turn INT32_MIN into 0.

```cpp
std::int32_t seed;                       // shared state

static std::int32_t ModMin(std::int32_t v) { return v == INT32_MIN ? 0 : v; }

float U() {                              // RandomUniform:4651
    seed = ModMin(std::int32_t(0x41C64E6Du * std::uint32_t(seed) + 12345u));
    return std::fabs(float(seed) / 2147483648.0f);
}
float Three()            { float r = U(); r = r + U(); r = r + U(); return r; }   // (U()+U()+U()), left to right
float Random3N() {                       // 4626
    if (DOM_Core.RandomFlat)  return 102.0f * U() - 1.0f;                 // 1 draw
    return 34.0f * Three() - 1.0f;                                        // 3 draws, range -1 .. 101
}
float Random3P(float x)  { float r = Three(); r = r / 3.0f; r = r * 2.0f; return r * x; }   // 3 draws
float Random3Bonus(float x)       { return Random3P(x); }                          // 4610, Player list only
float Random3GenderBonus(float x) { return Random3P(x) * DOM_Core.trait_gender_bonus; }   // 4580
float Random3RaceBonus(float x)   { return Random3P(x) * DOM_Core.trait_race_bonus; }     // 4585
float Random3AgeBonus(float x)    { return Random3P(x) * DOM_Core.trait_age_bonus; }      // 4590
float Random3JobBonus(float x)    { return Random3P(x) * DOM_Core.trait_job_bonus; }      // 4595
float Random3ClassBonus(float x)  { return Random3P(x) * DOM_Core.trait_class_bonus; }    // 4600
float Random3PlaceBonus(float x)  { return Random3P(x) * DOM_Core.trait_place_bonus; }    // 4605
```

Notes
- The sign of the result is dropped by `Math.Abs`, so `U()` is in [0, 1]. **1.0 is reachable**: `float(seed)`
  rounds to 2147483648.0 for |seed| above 2147483583.
- The multiplication by 0x41C64E6D overflows on almost every call; the wrap-around is the algorithm.
- `Random3*Bonus` reads the setting after the three draws. All six settings default to 1.0 (MCM sliders 0..100
  in steps of 0.1; `Settings.json` keys `TraitGenderBonus`, `TraitRaceBonus`, `TraitAgeBonus`, `TraitJobBonus`,
  `TraitClassBonus`, `TraitPlaceBonus`). `Settings.json` also holds `traitaidatabonus`; no 8.5.6f script reads it.
- `RandomTriangle:4621` (`50.0*(U()+U())`), `RandomGaussianApprox:4641` (`25.0*(U()+U()+U()+U())`),
  `RandomFlat():4646` and `Random3P:4636` have no caller in any script.
- `DOM_Util.Random3G / RandG100 / RandG50 / RandG1` (`DOM_Util:731-749`) use the engine RNG. They are used by
  training code, not by generation.

### 2.2 Seeding (`GetTraitsGenerated:5526-5551`)

```cpp
TESNPC* base  = actor.GetLeveledActorBase();          // see Q1
int32  local  = GetLocalFormID(base);                 // DOM_Util:845
int32  formID;
if (!base.IsUnique() || DOM_Core.seedUniques) {       // seedUniques default false
    if (actor.IsInFaction(DOMRandomSeed))             // BACA28
        seed = actor.GetFactionRank(DOMRandomSeed);
    else {
        seed = (int32(Utility.RandomFloat(0.0, 1.0) * 256.0f) % 256) - 128;   // engine RNG, -128 .. 127
        actor.SetFactionRank(DOMRandomSeed, seed);                             // raw, negative values included
    }
    formID = seed + local;
} else
    formID = local;
seed = ModMin(int32(4257u * uint32(formID + 68) + 1013904223u));   // 0x10A1, 0x44, 0x3C6EF35F
```

```cpp
int32 GetLocalFormID(Form f) {            // pex: LogicalAnd(id, -16777216) == -33554432
    if (!f) return 0;
    int32 id = f.GetFormID();
    return ((id & 0xFF000000) == 0xFE000000) ? (id & 0x00000FFF) : (id & 0x00FFFFFF);
}
```

- New in 8.5.6f: a base from a light plugin (FExxxyyy) contributes only its 12-bit id. 8.4.1 used
  `id & 0x00FFFFFF` for everything, so the same ESL NPC gets a different seed in the two versions.
- `4257 * (formID + 68)` overflows 32 bits for local ids above about 0x7B2C0; the wrap is relied on.
- A unique NPC (with `seedUniques` off) always produces the same seed on every machine. A non-unique one is
  fixed by the pair (DOMRandomSeed rank, local id of its base).
- DOMRandomSeed is in `FactionsToSaveWhenCloning` (`DOM_Core:9377`), so a clone keeps the original's value.

### 2.3 Order of draws in one first-contact generation

Counts are for `RandomFlat` off; with it on each `Random3N` is one draw.

| # | Where | Draws |
|---|---|---|
| 1 | `Traits[0..11] = Random3N()` in index order (5554-5567) | 12 x 3 |
| 2 | `GetTraitBonusForActor`: for each applicable list, in the order of section 3.3, for i = 0..12 ascending: one `Random3*Bonus` per **non-zero** entry | 3 per non-zero entry |
| 3 | bonus loop at i == 9: `U() > 0.5` (5576) | 1 |
| 4 | Morality adjustment (5593-5603) | 3, always |
| 5 | Confidence adjustment (5605-5615) | 3, always |
| 6 | Assistance adjustment (5617-5623) | 3, or 0 when the value is exactly 1 |
| 7 | virginity defaults (section 4.1), no-JSON path: vaginal, oral, anal, same, gang | 0 or 1 each |

Step 7 has no seed of its own: it continues the stream left by step 6.

### 2.4 Shared state, and what "bit-identical" can mean

- `seed` is one variable for the whole game. A virginity default drawn outside a generation (JSON path, or
  `GetVirginStatus` for an actor whose virgin factions were removed) continues whatever stream the last
  generation left; on a new game that is `seed = 0`, so the first `U()` is 12345 / 2^31.
- Papyrus releases the script between the native calls inside `GetTraitsGenerated`
  (`HasKeywordString`, `IsInFaction`, `GetAV`, JsonUtil ...). Two generations running at the same time
  interleave their draws. The original is deterministic only when a generation is not interrupted; a native
  implementation that generates atomically reproduces exactly that case.
- Reference values computed from this specification (a float32 emulation, **not** captured from the game), for
  a base with the given local id, no bonuses, `RandomFlat` off:

| local id | DOMRandomSeed | seed after seeding | U1, U2, U3 (float bits) | `Random3N` #1..#4 (float bits) |
|---|---|---|---|---|
| 0x0A2C8E | not used (unique) | -442350735 | 3E084AAB 3E041231 3F4B1C5A | 420B8B64 428898C4 428038A3 42A9558A |
| 0x013BBF | not used (unique) | 1358291266 | 3F3CBE6B 3F7C09A3 3F6705C7 | 42B072AC 41F3A142 41E770B4 420FFF30 |
| 0x03DEE5 | -128 | 2093517736 | 3E40F94A 3F2CE0DD 3F30CC8B | 424F653C 4210019B 41B5969C 4259A1E4 |
| 0x03DEE5 | 127 | 2094603271 | 3EF26AFB 3F239A69 3F66F5C6 | 42870082 41814655 423E79BF 424FC3F7 |

  For 0x0A2C8E the seed is -1703816508 after three draws and -120815987 after the twelve `Random3N`.

---

## 3. Traits

### 3.1 Layout of the trait array

`float[12]`. Index 12 exists only in the bonus tables.

| i | `traitnames[i]` (JSON key) | Meaning (low / high) | Property | Form | Extra input at generation |
|---|---|---|---|---|---|
| 0 | honesty | sly / honest | DOMTraitHonesty | 174C98 | Morality (3.4) |
| 1 | emotionality | calm / anxious | DOMTraitEmotionality | 174C99 | |
| 2 | extraversion | shy / lively | DOMTraitExtraversion | 174C9A | |
| 3 | agreeableness | grumpy / gentle | DOMTraitAgreeableness | 174C9B | Assistance (3.4) |
| 4 | conscientiousness | lazy / thorough | DOMTraitConscientiousness | 174C9C | |
| 5 | openness | shallow / open | DOMTraitOpenness | 174C9D | |
| 6 | wilfulness | weak / wilful | DOMFacetWilfulness | 174C9F | `+ soulSize * 2.0` |
| 7 | toughness | delicate / tough | DOMFacetToughness | 174CA2 | `+ (GetAV("Stamina") - 200.0) / 20.0` |
| 8 | sensuality | frigid / sensual | DOMFacetSensuality | 174CA1 | |
| 9 | submissivity | dominant / submissive | DOMFacetSubmissivity | 174CA3 | bonus[9] or minus bonus[12] |
| 10 | boldness | needy / bold | DOMFacetBoldness | 174C9E | Confidence (3.4) |
| 11 | smartness | stupid / smart | DOMFacetSmartness | 174CA0 | `+ (GetAV("Magicka") / 10.0 - 100.0) / 10.0` |
| 12 | Dominance | bonus tables only | none | none | subtracted from trait 9 |

- The rank stored in each faction is `int(clamp(value, 0, 100))`, truncated, written with the engine
  `SetFactionRank` (so 0 is stored as rank 0).
- The faction order comes from the FormList DOMListHEXACOFactions (1FBFD8), which the script **fills at run
  time** (`FillHEXACOFactionsList:473`, `Revert` + 12 `AddForm`). Native code should use the fixed order above,
  not the list content of the ESM.
- `soulSize` = `PO3_SKSEFunctions.GetActorSoulSize(actor)` converted to float. `GetAV` is the current value,
  including damage and buffs.
- The 45 personality facets ("modifiers") are not stored anywhere; they are computed from the 12 values
  (section 3.7).

### 3.2 `GetTraitsGenerated` (5511-5641)

```cpp
float xs = actor.GetAV("Stamina") - 200.0f;
float xm = actor.GetAV("Magicka") / 10.0f - 100.0f;
float xx = float(GetActorSoulSize(actor));
/* seeding, section 2.2 */
for (i = 0; i < 6; ++i) T[i] = Random3N();
T[6]  = Random3N() + xx * 2.0f;
T[7]  = Random3N() + xs / 20.0f;
T[8]  = Random3N();
T[9]  = Random3N();
T[10] = Random3N();
T[11] = Random3N() + xm / 10.0f;
float B[13] = GetTraitBonusForActor(actor);              // section 3.3
for (i = 0; i < 13; ++i) {
    if (i == 9) { if (U() > 0.5f) T[9] = T[9] + B[9]; else T[9] = T[9] - B[12]; }
    else if (i < 12) T[i] = T[i] + B[i];
}
/* AI data, section 3.4 */
for (i = 11; i >= 0; --i) T[i] = clamp(T[i], 0.0f, 100.0f);
```

### 3.3 `GetTraitBonusForActor` (4308-4578)

`GetTraitBonus(name):4303` is `JsonUtil.FloatListToArray("Diary Of Mine/PersonalityTraits.json", name)`: the
`floatList` entry with that key (case-insensitive), or an empty array. Every list is applied with the same loop:

```cpp
for (i = 0; i < 13 && i < list.size() && i < traitnames.size() /* 13 */; ++i)
    if (list[i] != 0.0f) B[i] = B[i] + Random3XBonus(list[i]);
```

The gender list is the exception: it **assigns** `B[i]`, and sets 0.0 for a zero entry.

| Order | Condition | List key | Helper (setting) |
|---|---|---|---|
| 1 | `base.GetSex() == 1` / otherwise | `Female` / `Male` | Random3GenderBonus (trait_gender_bonus) |
| 2 | `actor.HasKeywordString("ActorTypeAnimal")` | `Animal` | Random3RaceBonus (trait_race_bonus) |
| 3 | `HasKeywordString("ActorTypeCreature")` | `Creature` | Random3RaceBonus |
| 4 | `HasKeywordString("ActorTypeUndead")` | `Undead` | Random3RaceBonus |
| 5 | `actor == PlayerRef` | `Player` | Random3Bonus (no setting) |
| 6 | `IsElder` else `IsYoungAdult` else `IsChild` (first that holds) | `Elder` / `YoungAdult` / `Child` | Random3AgeBonus (trait_age_bonus) |
| 7 | `IsVampire` (new in 8.5.6f, independent of 6) | `Vampire` | Random3AgeBonus |
| 8 | for j in 0..16: `GetNormalRace(base race) == raceforms[j]` | `racedescs[j]` | Random3RaceBonus |
| 9 | `GetPlaceOfOriginIndex`; name = `DOM04.GetPlaceOfOriginName`; name != "" | name | Random3PlaceBonus (trait_place_bonus) |
| 10 | `GetJobOfOriginIndex`; `GetJobOfOriginName` != "" | name | Random3JobBonus (trait_job_bonus) |
| 11 | `GetEmployerOfOriginIndex`; `GetEmployerOfOriginName` != "" | name | Random3JobBonus |
| 12 | `GetTrainerOfOriginIndex`; `GetTrainerOfOriginName` != "" | name | Random3ClassBonus (trait_class_bonus) |
| 13 | `GetClassOfOriginIndex`; `GetClassOfOriginName` != "" | name | Random3ClassBonus |

Where the tables come from
- All bonus lists are `floatList` entries of `PersonalityTraits.json` (223 lists; 13 values each, in trait
  order 0..12). The file is shipped; the script writes it only when it is missing (`WriteTraitBonusFile:1965`).
- `Animal` has 26 values in the shipped file (the class list "Animal" was appended to the type list of the same
  name). Only the first 13 are used, for both the type and the class.
- The names used as keys in rows 9-13 come from `Descriptions.json` (`placedescs`, `jobdescs`,
  `employerdescs`, `trainerdescs`, `classdescs`), indexed by the rank of the **DOM_Diary** origin factions
  (same forms as the generator's, plus DOMClassOriginFaction D88A1B). Section 4.4 gives the index rules.
- Row 9 always applies: `GetPlaceNameByIndex:4267` returns `"Skyrim"` for an index below 0 or out of range, and
  the list `skyrim` exists (4 non-zero values, 12 draws). In 8.4.1 the fallback was `"unknown place"`, which
  has no list.
- Race lists (row 8), from `racedescs` / `raceforms` / `racevampireforms`:

| j | List key | `raceforms[j]` | `racevampireforms[j]` |
|---|---|---|---|
| 0 | Aedroth | AedraRaceAE.esp\|005900 | AedraRaceAE.esp\|01EE14 |
| 1 | Akaviri | Vardens Akaviri Race.esp\|000D62 | \|00182F |
| 2 | Argonian | Skyrim.esm\|013740 | Skyrim.esm\|08883A |
| 3 | Breton | Skyrim.esm\|013741 | Skyrim.esm\|08883C |
| 4 | Dremora | DaedraRaceAE.esp\|002F99 | \|002F9A |
| 5 | Daedra Seducer | DaedraSeducerRace.esp\|000D62 | \|000807 |
| 6 | Dark Elf | Skyrim.esm\|013742 | Skyrim.esm\|08883D |
| 7 | High Elf | Skyrim.esm\|013743 | Skyrim.esm\|088840 |
| 8 | Imperial | Skyrim.esm\|013744 | Skyrim.esm\|088844 |
| 9 | Khajiit | Skyrim.esm\|013745 | Skyrim.esm\|088845 |
| 10 | Nord | Skyrim.esm\|013746 | Skyrim.esm\|088794 |
| 11 | Orc | Skyrim.esm\|013747 | Skyrim.esm\|0A82B9 |
| 12 | Redguard | Skyrim.esm\|013748 | Skyrim.esm\|088846 |
| 13 | Seducer | SuccubusRaceLite.esp\|000D62 | \|01F4D0 |
| 14 | Snow Elf | Dawnguard.esm\|00377D | snowelf.esp\|00CE0C |
| 15 | Succubus | Succubus Race.esp\|00080A | \|000816 |
| 16 | Wood Elf | Skyrim.esm\|013749 | Skyrim.esm\|088884 |

  The script source loads the Dremora pair from `DremoraRaceAE.esp` (`Initialize:404`), the shipped JSON names
  `DaedraRaceAE.esp`. The JSON wins because the file exists. Whether an entry of a missing plugin keeps its
  slot is open question Q3.

Predicates (all new or changed in 8.5.6f)

```
GetRaceString(a)   7238  base = a.GetLeveledActorBase(); "" if base or race is None;
                         else race.GetName() + " " + MiscUtil.GetRaceEditorID(race)
GetNormalRace(r)   7223  r without keyword Vampire (Skyrim.esm|0A82BB) -> r;
                         else raceforms[i] for the first i with racevampireforms[i] == r; else r
IsSameRace(a, b)   7320  both not None and equal
IsElder(a, rs)     7367  base race == ElderRace (Skyrim.esm|067CD8), or rs contains "Old" or "Elder"
IsYoungAdult(a,rs) 7330  member of YoungAdultFaction (a hidden property nothing ever assigns: always None);
                         rs == "" -> rs = GetRaceString(a); rs == "" -> false;
                         rs contains "Teen", "Teeen" or "YoungAdult"
IsChild(a, rs)     7346  a.IsChild(); else as above with "Child" or "Kid"
IsVampire(a, rs)   7288  member of VampireFaction (Skyrim.esm|027242); or base race has keyword Vampire;
                         or base race is one of racevampireforms; or rs (computed when "") contains "Vampire"
```

`IsElder` does not compute the race string when it is passed as "".

### 3.4 Actor-value adjustments (5592-5623)

`x = actor.GetAV(name)`; the int literals are converted to float.

| AV | Trait | `x < 1` | `x < 2` | `x < 3` | else |
|---|---|---|---|---|---|
| Morality | 0 honesty | `- Random3PlaceBonus(25)` | `- Random3PlaceBonus(10)` | `+ Random3PlaceBonus(10)` | `+ Random3PlaceBonus(25)` |
| Confidence | 10 boldness | `- ...(25)` | `- ...(10)` | `+ ...(10)` | `+ ...(25)` |

| AV | Trait | `x < 1` | `x > 1` | `x == 1` |
|---|---|---|---|---|
| Assistance | 3 agreeableness | `- Random3PlaceBonus(15)` | `+ Random3PlaceBonus(15)` | nothing, no draw |

All three are scaled by `trait_place_bonus`, not by a setting of their own.

### 3.5 Factions first: `GetTraitsFromFactionOrGenerated` (5454-5509)

1. `T = GetTraitsGenerated(actor)` — unconditionally. The draws are consumed and DOMRandomSeed is written even
   if all twelve factions already hold a value.
2. For i = 0..11: if the actor is a member of trait faction i, `T[i] = raw rank`.
3. Clamp every value to 0..100.

`GetTraitsFromFactions:5430` (used once DOMHasPersonality is set) returns the twelve raw ranks as floats with no
membership test and no clamp: a missing faction gives a negative value.

### 3.6 Writing: `SetNPCTraits` (4698-4725)

```
akActor = DOM01.GetActor(a)                       // DOM_Core:2825; None unless a is a registered DoM actor
if akActor != None:  akActor.mind.SetHEXACOValues(T); return        // branch B
clamp every T[i] to 0..100                                          // branch A
for i < min(T.length, DOMListHEXACOFactions.GetSize()):
    a.SetFactionRank(list[i], T[i] as int)
```

Branch B (`DOM_Mind.SetHEXACOValue:12637`, per trait): clamp to 0..100; if the mind already holds exactly that
value, **nothing is written**; else if `__HEXACO_Base[i] < 0` the base becomes the old value, otherwise the new
value is limited to `base +/- DOM_Core.trait_variation` (`CheckBase:12617`, default 25.0, key `TraitVariation`);
store, `a.SetFactionRank(list[i], value as int)`, recompute the dependent facets, send the mod event
`HEXACOChange`.

During the first `SetPersonality` of a capture branch A is the one that runs: the alias is not in
`actorArray` yet and `recently_added__actor` is set only after `AfterAssign` returns
(`DOM_SlaveManager:457-463`; `GetActor` logs "This is expected if actor is being captured"). See Q4.

After `SetNPCTraits` the caller sets DOMHasPersonality (D5B117) to rank 1.

What the mind keeps (script state, not factions): `SetDefaultTraits:22026` copies the returned array (the
unrounded floats on a generating call, the integer ranks otherwise); `SetBaseTraits:22041` sets the base to the
JSON `base_<trait>` value or, where that is -1, to the current trait.

### 3.7 Derived facets (not stored)

```cpp
float GetFacet(float t, float a, float b) {      // 600
    float f = 3.0f * t + 2.0f * a + b;
    f = f / 600.0f;                              // 0 .. 1
    f = clamp(f, 0.0f, 100.0f);
    return FacetToModifier(f);                   // DOM_Util:664
}
float FacetToModifier(float f) {
    if (f < 0.34f) { if (f < 0.08f) return f*0.1f + 0.0005f; if (f < 0.16f) return f*0.4f + 0.016f; return f*0.2f + 0.092f; }
    if (f < 0.66f) return f;
    if (f < 0.84f) return f*0.8f + 0.328f;
    if (f < 0.92f) return f*6.25f - 3.75f;
    return f*25.0f - 20.0f;
}
```

`GetFacetByIndex(k, T):616` takes three signed 1-based trait numbers from `facetmod1/2/3[k]`: positive n reads
`T[n-1]`, negative n reads `100 - T[-n-1]`. `GetInverseFacetByIndex:660` negates all three numbers first. Both
return 0.5 for a bad index or an array shorter than 12. `IsFacetDependsOn(k, itrait):583` is true when
`itrait < 0` or `itrait + 1` equals the absolute value of one of the three numbers.

| k | facetnames | facetinverse | mod1 | mod2 | mod3 | | k | facetnames | facetinverse | mod1 | mod2 | mod3 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 0 | humility | | 1 | 7 | 10 | | 23 | contentment | resentment | 4 | -12 | -11 |
| 1 | mercy | insensitivity | 1 | -8 | 12 | | 24 | dutifulness | defiance | 5 | -7 | -12 |
| 2 | greed avoidance | greed | 1 | -9 | 11 | | 25 | diligence | | 5 | 8 | -10 |
| 3 | modesty | | 1 | 10 | -9 | | 26 | ease | | 5 | 9 | -11 |
| 4 | sincerity | | 1 | 11 | -8 | | 27 | perfectionism | | 5 | 10 | 7 |
| 5 | fairness | criminality | 1 | -12 | 7 | | 28 | prudence | recklessness | 5 | -11 | -8 |
| 6 | panic | | 2 | -7 | 12 | | 29 | organization | | 5 | -12 | 9 |
| 7 | fearfulness | bravery | 2 | -8 | -11 | | 30 | independance | authority | 6 | 7 | 8 |
| 8 | sentimentality | | 2 | 9 | -8 | | 31 | inquisitiveness | | 6 | 8 | 7 |
| 9 | reactivity | | 2 | 10 | 9 | | 32 | appreciation | | 6 | 9 | 11 |
| 10 | dependence | | 2 | -11 | -7 | | 33 | discernment | manipulation | 6 | -10 | 12 |
| 11 | anxiety | cool | 2 | 12 | 10 | | 34 | creativity | | 6 | 11 | 9 |
| 12 | liveliness | | 3 | -7 | 9 | | 35 | originality | discipline | 6 | 12 | -10 |
| 13 | self-esteem | humbleness | 3 | 8 | -10 | | 36 | vaginal | | 1 | 9 | 4 |
| 14 | composure | naivety | 3 | -9 | 11 | | 37 | intimidate | | 2 | 8 | -1 |
| 15 | sociability | | 3 | 10 | -8 | | 38 | Anal | | 3 | 10 | -6 |
| 16 | social boldness | | 3 | 11 | 12 | | 39 | oral | | 4 | 9 | 5 |
| 17 | ingenuity | | 3 | -12 | -7 | | 40 | controller | | 5 | -10 | -1 |
| 18 | gentleness | | 4 | -7 | 10 | | 41 | pretender | | 6 | 12 | -1 |
| 19 | patience | impatience | 4 | 8 | 7 | | 42 | Orgasm | | 9 | 11 | 10 |
| 20 | flexibility | | 4 | 9 | -12 | | 43 | Combat | | 11 | 7 | 12 |
| 21 | forgiveness | | 4 | 10 | -8 | | 44 | addiction | | -7 | -5 | -8 |
| 22 | empathy | | 4 | 11 | 9 | | | | | | | |

`GetNPCFeelings:7828` / `GetFlatModifier:7850`: feeling i (0..5) = `ModifierToFacet` (`DOM_Util:692`) of facet
`7*i`, using the inverse facet for i == 2 and i == 5.

### 3.8 `CheckPotentialSlaverFaction(a, T)` (4727-4765), on the generating call only

DOMPotentialSlaverFaction (1E368C). `T` is the array just produced (unrounded floats).

1. Raw rank == 1 and not a member of DOMActorFaction (58FC50): return.
2. `a.GetRelationshipRank(player) >= 4`: rank 1.
3. Member of DOMMoodInlove (BACA2E) or DOMMoodLoyal (BACA30): rank 1 if the raw ranks of DOMTrainSubmission,
   DOMTrainRespect and DOMTrainResignation are all above 70, else remove.
4. `T[0] < 34.0 && T[5] < 50.0`:
   `ins = GetFacetValueByName(a, "insensitivity")` — the inverse of facet 1, computed from a nested
   `GetNPCTraits`, which by now returns the **integer** faction ranks;
   `rank = (150.0 - T[0]*2.0 - T[5] + (ins - 1.0)*100.0) / 2.0`;
   `m = DOM01.GetEnforcerModifier(PlayerRef)` (the player's own mind, not analysed here);
   `rank = m > 0.1 ? rank / m : rank * 10.0`;
   `rank > 127`: nothing is written (the value is capped and then dropped — quirk); `rank < 1`: remove;
   else `SetFactionRank(int(rank))`.
5. Otherwise remove if a member.

`GetFacetValueByName:4834` caches only the last name looked up in the normal facet list; functionally it is
"index in `facetnames`, else index in `facetinverse`, else 0.5".

---

## 4. Other generated state

### 4.1 Virginity

Status values: 0 virgin, 1 losing it in the current scene, 2 taken by the player, 3 taken by someone else,
4 "not a virgin for a long time". FormList DOMListVirginFactions (1F6ED7), filled at run time
(`FillVirginFactionsList:529`):

| List index | Faction | Form | JSON status key (`virginstatus`) | JSON flag key (`virginnames`) |
|---|---|---|---|---|
| 0 | DOMVirginVaginal | 283C0C | virginvaginalstatus | virginvaginal |
| 1 | DOMVirginGangbang | 91A3C6 | virgingangbangstatus | virgingangbang |
| 2 | DOMVirginAnal | 283C0E | virginanalstatus | virginanal |
| 3 | DOMVirginOral | 283C0D | virginoralstatus | virginoral |
| 4 | DOMVirginSame | 2951B9 | virginsamestatus | virginsame |

Default functions (7535-7796). Each returns, in this order:

1. member of its own faction: the raw rank (no draw);
2. its toggle off (`DOM_Core.virginVToggle / AToggle / OToggle / SToggle / GToggle`, default true): 4;
3. vaginal only: `HasAssociation(Spouse (Skyrim.esm|0142CA))` or `HasAssociation(Courting (Skyrim.esm|01EE23))`:
   4; else raw rank of DOMTrainVaginal (BACA3E) >= 1: 3;
4. `chance` = base value; `rs = GetRaceString(a)`;
   vaginal, anal, oral, gang: `IsElder`: `chance += 0.3`; else `IsYoungAdult || IsChild`: return 0;
   same: `IsYoungAdult || IsChild`: return 0 (no elder bonus);
5. anal only: spouse `+0.2`, else lover `+0.1`;
6. `jobs` = raw rank of DOMJobOriginFaction, `emps` = raw rank of DOMEmployerOriginFaction; if **both** are
   negative: `jobs = GetJobOfOriginIndex(a)`, `emps = GetEmployerOfOriginIndex(a)`;
7. `emps > 0` adds the court bonus; then the first matching job row;
8. `return U() < chance ? 4 : 0` — one draw.

| | Vaginal 7535 | Anal 7593 | Oral 7650 | Same 7701 | Gang 7749 |
|---|---|---|---|---|---|
| base chance | 0.6 | 0.2 | 0.4 | 0.05 | 0.05 |
| `emps > 0` | +0.1 | +0.2 | +0.3 | +0.02 | +0.02 |
| `jobs < 4` | +0.2 | +0.2 | +0.2 | +0.02 | +0.02 |
| `jobs == 4` | +0.3 | +0.2 | +0.1 | +0.01 | +0.01 |
| `jobs == 9` | +0.2 | +0.2 | +0.1 | (next row) | (next row) |
| `6 <= jobs <= 15` | | | | +0.01 | +0.01 |
| `jobs == 25` | +0.3 | +0.3 | +0.3 | +0.01 | +0.01 |
| `jobs == 30 or 31` | | +0.1 | +0.1 | | |
| `jobs == 40 or 41` | +0.3 | +0.3 | +0.3 | +0.02 | +0.02 |

`jobs < 4` is also true for 0 and for a negative raw rank, so an actor without a job gets the "nobility" bonus.

Two producers, with **different index orders**:

- `GetVirginStatusGenerated:7518` (no JSON): `v[0] = Vaginal(); v[1] = Oral(); v[2] = Anal(); v[3] = Same();
  v[4] = Gang()` — that is also the draw order.
- `GetVirginStatusReadOrGenerated:7460` (JSON file found and `ReadJSONVirginityToggle`): for list index
  i = 0..4: `s = int[virginstatus[i]]` (default -1); `s >= 0`: `v[i] = s`; else `f = int[virginnames[i]]`:
  1 -> 0, 0 -> 4, anything else -> the default function **of list index i** (vaginal, gang, anal, oral, same).
  Without a file it calls the five default functions in list order.

Writing: `SetVirginStatusFactions:7034` writes `v[i]` to list faction i with the engine `SetFactionRank` when
`v[i] >= 0`.

Consequences
- On the no-JSON path the array from `GetVirginStatusGenerated` is written by list index, so the factions get:
  Vaginal <- vaginal result, **Gangbang <- oral result, Anal <- anal result, Oral <- same-sex result,
  Same <- gang result**. This permutation is part of the original behaviour; a port that wants the same
  factions has to keep it.
- 8.5.6f stores status 0 as rank 0 (8.4.1 used `DOM_Util.SetFactionRank`, which removed the faction for 0 and
  made a virgin be re-rolled on every call). After the first write every default function returns its own
  faction rank and no further draw happens.
- `GetVirginStatus:7798` (capture path): picks the producer (`Generated` when unique and `!readJSONForUniques`,
  or not unique and `!readJSONForSpawned`, or `!ReadJSONVirginityToggle`; else `ReadOrGenerated`), then
  overwrites `v[i]` with the raw rank of list faction i for every faction the actor is a member of.
  `DOM_Mind.SetVirginStatus:22065` copies that into `TRAINING_Virginity` and calls
  `SetVirginStatusFactions` again.

### 4.2 Training statistics and counters

Nothing is generated. Without a per-NPC JSON file the capture path writes no training faction at all; an absent
faction reads as 0.

- `SetNPCDefaultTraining:4773` / `SetNPCDefaultStat:4767` (rank 0 in 19 training and timer factions for a
  non-member) are called **only** from `Alter_Training:9155` (a spell effect), not at first contact or capture.
- `GetTrainingStatsFromFactionsOrRead:6690` returns at once unless `ReadJSONTrainingToggle` or
  `ReadJSONRelationshipToggle` is on **and** `OpenActorJSON` finds a file. Then:
  1. `DOMPAH.CheckTrainingFactions` (no-op without Paradise Halls);
  2. relationship: `playerrelationship` raises the relationship rank to the player, never lowers it;
  3. (needs `ReadJSONTrainingToggle`) for list index i = 6..25 except 18..25, i.e. 6..17:
     `DOM_Util.SetFactionRank(list[i], int(max(raw rank, float[trainingnames[i]])))` (member), or the JSON value
     / 0 (not a member) — `GetTrainingFloat:6473`;
  4. `trauma` and `enslaved` (float, days): `GetTrainingDate:6453` = max(days + 30*months + 360*years from the
     three factions, JSON), then split back by `GetFactionOrJSONDateValue:6619` (below 31: days only; up to 12
     months: days + months; else years / months / days, each capped at 127) and written with the engine
     `SetFactionRank` (zeros stored);
  5. the 13 PAH-compatible statistics through `DOMPAH.has*Training` / `Get*FromFaction`, same max rule, written
     with `DOM_Util.SetFactionRank` in the order submission, fear, humiliation, anger, resignation, respect,
     pose, oral, vaginal, anal, combat, house, work;
  6. counters: for i < min(list size, `counternames` size) `DOM_Util.SetFactionRank(list[i],
     max(raw rank, int[counternames[i]]))` (`GetTrainingInt:6489`);
  7. if raw DOMNbSex < raw DOMNbRape: DOMNbSex = DOMNbRape.
- `GetTrainingStatsFromFactions(mind):6853` copies factions into the mind: `TRAINING_Stats[6..17]`
  (`GetFactionRankFloat`), the two timers (`GetFactionRankDate`), the 13 statistics (PAH getters; house and
  work with `GetFactionRankFloat`), and each counter raised to the faction rank when that is higher.
- Lists, filled at run time: DOMListTrainingFactions (1FBFD9), 28 entries in the order of
  `FillTrainingFactionsList:493` (keys `trainingnames`: xsubmission, xfeartraining, xhumiliation,
  xangertraining, xresignation, xrespecttraining, ylovedesire, yloyalworship, ylovefascination,
  yloyalabsolution, yloyaldevotion, yloveadmiration, wskillenforcer, wskillpersuader, wskilldepraver,
  wskillpredator, wskillslaver, wskilldeceiver, zVaginalTraining, zSexTraining, zAnalTraining, zOralTraining,
  zPoseTraining, zHouseTraining, zWorkTraining, zCombatTraining, Trauma, Enslaved). DOMListCounterFactions
  (1F6ED6), **35** entries in 8.5.6f (`FillCounterFactionsList:541` adds DOMNbBoughtSlaves, 2D0C06, as index
  34; its early-out still tests for 34, so the list is rebuilt on every `Initialize`).

### 4.3 Kinks

Eight hidden slots, DOMHiddenKink0..7 (8BA098, 8BA099, 8BA09A, 8BA09B, 8E28A7, 8E28A8, C9FBE3, C9FBE4), rank =
kink index. Eight known slots, DOMKnownKink0..7 (8C429E, 8C429F, 8C42A0, 8C42A1, 8E28A9, 8E28AA, C9FBE5,
C9FBE6; `DOM_Core` properties). Kink index = position of the key in `KinkReasons.json` -> `kinksList`
(`Kink000` .. `Kink127`; `DOM_Core.SetJSONKinkReasons:1812`). Each entry has `reason` and optionally
`reason_male`; index 0 is "no kink"; 11 entries (98, 99, 112, 114-118, 120, 121, 127) are "unknown kink".
A kink is **valid** when `GetJSONKinkReasonIndexByName(GetJSONKinkReasonNameByIndex(k, sex)) == k`, which
rejects the "unknown kink" entries (the name lookup returns the first of them, 98).

**All kink randomness uses the engine RNG.** Only the rules can be reproduced, not the values.

First contact with a JSON file — `GetActorKinksRead:6214` (needs `ReadJSONKinksToggle`):
`k = GetHiddenKinksNumber(a, base.GetSex(), 8)` (0 unless the unique / spawned read toggle allows it; else
1 + the highest slot index whose JSON value resolves to an index > 0); for i < k:
`kink = GetHiddenKink(a, sex, i)`; if > 0: `a.SetFactionRank(DOMHiddenKink<i>, kink)`.
`GetHiddenKink:7126`: `int["hiddenkink<i>"]` > 0 and valid; otherwise `string["hiddenkink<i>"]` looked up by
name (female names first, then male); accepted when 0 < kink < 127. The shipped NPC files use the string form.

Capture — `DOM_Mind.SetKinks(0):18139` (after `ClearValues` emptied the mind's slots, `hidden_kinks_nb = -1`):

1. `SetHiddenKinksFromFactions:17819`: for slot 0..7, member and `1 < rank < 127` and valid and not yet held:
   `AddHiddenKink(rank)`. **Rank 1 ("being whipped") is skipped when read back** (quirk).
2. `SetHiddenKinksFromJSON(0):17991`: if `GetHiddenKinksNumber > 0`, for i in 0..7:
   `AddHiddenKink(GetHiddenKink(i))` when > 0.
3. `SetHiddenKinksRandom:18012`: `n = DOMGenerator.GetNumberOfKinks(a) - hidden_kinks_nb`, capped at 8; the
   player gets 0 unless `kinksPlayerSubToggle` or `kinksPlayerDomToggle`. Loop until n attempts-with-result:
   `RandomFloat()*100.0 < Traits[9] + 25.0` -> `RandomInt(1, 80)` (submissive) else `RandomInt(81, 126)`
   (dominant); accept when valid and `DOM_Core.FilterKink:1160` passes and `AddHiddenKink` succeeds; after more
   than 10 consecutive failures the slot is given up.
4. `SetKnownKinksFromFactions:17905`: a known-slot rank becomes known when `1 < rank < 127`, it is a held
   hidden kink, not yet known, and valid.

`AddHiddenKink:18165`: first empty slot gets the kink and `a.SetFactionRank(DOMHiddenKink<slot>, kink)`; an
already held kink fails; with all slots full a "small" kink (`40 <= k < 50`, `DOM_Util.IsSmallKink:369`) fails,
any other replaces the first small kink held.

`FilterKink`: index 1..127 with a real name; player: below 100 needs `kinksPlayerSubToggle`, from 100
`kinksPlayerDomToggle`; NPC: 60 / 64 / 65 need a family relationship when the base is unique; 57 not for
ActorTypeCreature, 58 not for ActorTypeAnimal, 59 not for a non-ghost ActorTypeUndead; then the per-sex MCM
filter array (`actorSex % 2`), everything allowed while the array was never created.

`GetNumberOfKinks:3677`: 0 for `IsChild`. `rs == ""`: `RandomInt(0, 4)`. Otherwise the range of the first j
with `GetNormalRace(base race) == raceforms[j]` (no match: 0), then +1 for `IsVampire`, -1 for `IsElder`,
floor 0:

| j | Race | Range | | j | Race | Range | | j | Race | Range |
|---|---|---|---|---|---|---|---|---|---|---|
| 0 | Aedroth | 3-6 | | 6 | Dark Elf | 2-5 | | 12 | Redguard | 1-4 |
| 1 | Akaviri | 0-6 | | 7 | High Elf | 3-6 | | 13 | Seducer | 4-7 |
| 2 | Argonian | 0-5 | | 8 | Imperial | 1-5 | | 14 | Snow Elf | 2-7 |
| 3 | Breton | 1-6 | | 9 | Khajiit | 0-2 | | 15 | Succubus | 5-7 |
| 4 | Dremora | 3-7 | | 10 | Nord | 1-4 | | 16 | Wood Elf | 2-6 |
| 5 | Daedra Seducer | 4-7 | | 11 | Orc | 0-3 | | | | |

The count is rolled again on every `SetKinks`; a later roll can only add kinks.

### 4.4 Origin

Factions (the generator and `DOM_Diary` properties are bound to the same forms): DOMPlaceOriginFaction
(B2DF58), DOMJobOriginFaction (B2DF59), DOMEmployerOriginFaction (B2DF5A), DOMTrainerOriginFaction (B2DF5B),
DOMClassOriginFaction (D88A1B, `DOM_Diary` only). Rank = index.

Common shape: `rank = raw rank; if rank >= 0 return rank;` evaluate; `Set*OfOrigin(a, rank)`, which is
`DOM_Util.SetFactionRank` for `rank >= 0` (9270-9308). **Index 0 is therefore never stored** and is evaluated
again on every call. No random draw is involved.

Name lookups (`DOM_Diary:195-218` -> generator 4206-4272), `idx` = raw rank of the DOM_Diary faction:

| Kind | Rule |
|---|---|
| place | `0 <= idx < placedescs.size()` -> `placedescs[idx]`, else `"Skyrim"` |
| job | if `jobdescs.size() < 100 && idx >= 100`: `idx -= 40`; `0 < idx < size` -> `jobdescs[idx]`, else `""` |
| employer, trainer, class | `0 < idx < size` -> entry, else `""` |

**Place** (`GetPlaceOfOriginIndex:9555`): first matching faction, in this order; no match returns 0 without
writing.

| Order | Faction (Skyrim.esm unless noted) | Code rank | `placedescs[rank]` as shipped |
|---|---|---|---|
| 1-13 | TownDarkwaterCrossing 028183, TownKynesgrove 028182, TownHelgen 028176, TownDragonBridge 02817B, TownStonehills 02817E, TownAngasMill 0284B7, TownKarthwasten 02817A, TownOldHroldan 028179, TownIvarstead 028185, TownShorsStone 028184, TownRiverwood 013481, TownRorikstead 028174, CollegeofWinterhold 01F259 | 21-33 | Darkwater Crossing ... The College of Winterhold |
| 14-22 | TownWindhelm 028173, TownFalkreath 028177, TownSolitude 02817C, TownMorthal 02817D, TownDawnstar 02817F, TownMarkarth 028178, TownRiften 028186, TownWhiterun 028172, TownWinterhold 028181 | 15, 2, 16, 17, 18, 19, 20, 8, 9 | Windhelm, Falkreath, Solitude, Morthal, Dawnstar, Markarth, Riften, Whiterun, Winterhold |
| 23-29 | TownLoreiusFarm 0284B8, TownBarleydarkFarm 03874C, TownSalviusFarm 0284B4, TownGoldenglowEstate 02A451, TownMerryfairFarm 02A452, TownSarethiFarm 02A454, TownSnowShodFarm 02A450 | 34-40 | Loreius Farm ... Snow-Shod Farm |
| 30-32 | TownHalfMoonMill 029DB2, TownIrontreeMill 029DB1, TownHeartwoodMill 02A453 | 41-43 | Half-Moon Mill, Irontree Lumber Mill, Heartwood Mill |
| 33-36 | TownCidhnaMinePrisoner 0284AE, TownKolskeggrMine 0284B0, TownLeftHandMine 0284AF, TownSoljundsSinkhole 0284B5 | 44-47 | **Kolskeggr Mine, Left Hand Mine, Soljund's Sinkhole Mine, Narzulbur** |
| 37-40 | TownNarzulbur 02C006, TownDushnikhYal 0284B1, TownMorKhazgur 0284B2, TownLargashbur 02C005 | 48-51 | **Dushnikh Yal, Mor Khazgur, Largashbur, Raven Rock** |
| 41-42 | DLC2CrimeRavenRock (Dragonborn.esm\|018279), DLC2SkaalVillageCitizen (Dragonborn.esm\|018F9A) | 52, 53 | **Skaal Village, Castle Volkihar** |
| 43-45 | DLC1VampireCrime (Dawnguard.esm\|017F71), DLC1VampireCompanion (\|018C4F), DLC1SeranaCrime (\|0137BA) | 54 | **Aleswell** |
| 46-60 | BSHeartland.esm (soft, `ReadFactions:430`): Aleswell 06EDFA, Anvil 0F0FEA, Applewatch 001D6C, Bravil 0F0FE9, BrinaCross 061B5D, Bruma 003A04, Cheydinhal 0F0F65, Chorrol 0F0F64, Greenwood 06DA2E, ImperialCity 0F0F68, Kvatch 0F0F60, Leyawiin 0F0F66, MountainWatch 06EDF9, Skingrad 0F0F67, Weye 0F0F69 | 55-69 | **Anvil ... Weye for 55-68; 69 is out of range -> "Skyrim"** |
| 61-74 | CrimeFactionEastmarch 0267E3, Falkreath 028170, Haafingar 029DB0, Hjaalmarch 02816D, Pale 02816E, Reach 02816C, Rift 02816B, Whiterun 0267EA, Winterhold 02816F, Orcs 028713, CidhnaMine 10B1FC, Greybeard 10F72B, Imperial 028848, KhajiitCaravans 10CEE9 | 1-14 | the East March ... Tamriel |

The shipped `placedescs` has 69 entries (0..68). The script's own writer adds "Cidhna Mine" a second time at
position 44 with duplicates disallowed, so every name from 44 on sits one index lower than the code assumes.
Use the array as shipped: all town lists carry the same bonus values, so only the displayed name (and the bonus
of rank 69) is affected. The vampire test at order 43 uses DLC1VampireCrimeFaction; the crime-hold block (the
whole of 8.4.1's function) now comes last.

**Job** (`GetJobOfOriginIndex:9310`): first match; no match stores nothing and returns 0.

| Rank | Condition | Rank | Condition |
|---|---|---|---|
| 1 | JobJarlFaction | 24 | JobStewardFaction |
| 2 | GovRuling | 25 | JobBardFaction |
| 3 | GovExiled | 26 | JobJewelerFaction |
| 4 | BanditFaction | 27 | JobApothecaryFaction |
| 5 | ForswornFaction | 28 | JobTailorFaction |
| 6 | CWImperialFaction or CWImperialFactionNPC | 29 | JobMerchantFaction |
| 7 | CWSonsFaction or CWSonsFactionNPC or CrimeFactionSons | 30 | CaravanMerchant |
| 8 | DarkBrotherhoodFaction | 31 | JobFletcherFaction |
| 9 | ThievesGuildFaction or CrimeFactionThievesGuild | 32 | JobBlacksmithFaction |
| 10 | CompanionsFaction | 33 | JobFarmerFaction |
| 11 | WerewolfFaction | 34 | HunterFaction |
| 12 | SilverHandFaction | 35 | JobLumberjackFaction |
| 13 | BladesFaction | 36 | JobMinerFaction |
| 14 | VigilantOfStendarrFaction | 37 | GuardDialogueFaction |
| 15 | ArenaFaction | 38 | FavorJobsBeggarsFaction |
| 16 | ThalmorFaction | 39 | JobFenceFaction |
| 17 | NecromancerFaction | 40 | JobInnkeeperFaction |
| 18 | WarlockFaction | 41 | JobInnServer |
| 19 | **`IsVampire(a, "")`** (8.4.1: VampireFaction or DLC1VampireCrimeFaction) | 42 | PlayerHousecarlFaction |
| 20 | JobCourtWizardFaction | 49 | HagravenFaction |
| 21 | JobJusticiar | 50 | TravellingWenches / ...Judgement / ...Collected faction (soft, `DOM_Core`) |
| 22 | JobPriestFaction | 51 / 52 | TravellingWenchesServant / ...Patrol faction (soft) |
| 23 | JobOrcWiseWomanFaction | 60-64 | DLC1ThrallFaction (Dawnguard.esm\|0162F7), AygasSlaveType, HydraSlave, VanillaBanditsSlave, VanillaBanditsExSlave (soft) |
| | | 65 | `DOMZaz.isZazSlave` (soft) or DOMNotPlayerSlaveFaction (D6A419) |
| | | 66 | `DOMZaz.isZazSlaver` (soft) or DOMNotPlayerSlaverFaction (EEB1A9) |

All vanilla factions are `Skyrim.esm` forms bound in `forms.json` under `dom_generator`. `jobdescs` has 67
entries; "a Hagraven" (49) and the placeholders 43-48 have no bonus list, placeholders 53-59 do.

**Employer** (`:9444`): 1 DawnstarWhiteHallFaction, 2 FalkreathJarlsLonghouseFaction, 3
MarkarthCastleServantsFaction or MarkarthKeepFaction, 4 MorthalLonghouseFaction, 5 RiftenMistveilKeepFaction, 6
SolitudeBluePalaceFaction or SolitudeBluePalaceServants, 7 WhiterunDragonsReachServants, 8 WindhelmPalace, 9
WinterholdJarlFaction.

**Trainer** (`:9477`): 1 Alteration, 2 Conjuration, 3 Destruction, 4 Illusion, 5 Restoration, 6 Enchanting,
7 Alchemy, 8 Speechcraft, 9 Smithing, 10 OneHanded, 11 TwoHanded, 12 Block, 13 HeavyArmor, 14 LightArmor,
15 Marksman, 16 Sneak, 17 Lockpicking, 18 Pickpocket (`JobTrainer<Skill>Faction`).

**Class** (`GetClassOfOriginIndex:9528`):

```
rank = raw rank of DOMEmployerOriginFaction        // quirk: the EMPLOYER faction, not the class faction
if rank >= 0 return rank
cls = base.GetClass().GetName()
rank = first i in 0..classdescs.size()-1 with StringUtil.Find(cls, classdescs[i]) >= 0, else 0
DOM_Util.SetFactionRank(a, DOM04.DOMClassOriginFaction, rank)
```

Consequences of the quirk, both part of the original behaviour:
- An actor with a stored employer (1..9) never gets a class faction from this function, and the function
  returns the employer index.
- `DOM_Core.CloneOrNot:8884/8916` stores that return value with `SetClassOfOrigin`, so a court employee is
  captured with class index = employer index (for example 7 = "Wizard" for Dragonsreach staff).

`classdescs`: 0 Placeholder00, 1 Archer, 2 Missile, 3 Warrior, 4 Melee, 5 Barbarian, 6 Hero, 7 Wizard, 8 Mage,
9 Conjurer, 10 Sorcerer, 11 Warlock, 12 Witchblade, 13 Priest, 14 Monk, 15 Shaman, 16 Mystic, 17 Bard,
18 Assassin, 19 Nightblade, 20 Rogue, 21 Thief, 22 Scout, 23 Ranger, 24 Blade, 25 Vigilant, 26 Guard,
27 Soldier, 28 Mercenary, 29 Brigand, 30 Bandit, 31 Elementalist, 32 Necromancer, 33 Nightingale,
34 Spellsword, 35 Predator, 36 Animal, 37 Flame, 38 Frost, 39 Storm. The first match in this order wins
("Bandit Archer" -> 1).

### 4.5 Markers

| Faction | Form | Meaning |
|---|---|---|
| DOMHasPersonality | D5B117 | rank 0 = generation running (other threads wait up to 10 s), rank 1 = traits are in the factions |
| DOMRandomSeed | BACA28 | per-actor seed offset -128..127 of a non-unique NPC (or any NPC with `seedUniques`) |
| DOMPotentialSlaverFaction | 1E368C | section 3.8 |

Both are in `FactionsToSaveWhenCloning`.

### 4.6 Names

The generator does not name anyone. `DOM_Core.NameGenerator:9054` (called from `CloneAndCopyActor:8992` for a
non-unique original that is not in DOMNameChangedFaction (F6EC5B) and whose display name equals its base name,
when `renameToggle`) picks with the engine RNG from JContainers arrays: `Names\<Gender><RaceName>.txt`, then
`Data\PAHE\<Gender><RaceName>.txt`, then `Names\<Gender>.txt`, then `Data\PAHE\<Gender>.txt`; the clone gets
DOMNameChangedFaction rank 3. Shipped: `FemaleBreton`, `FemaleImperial`, `FemaleNord`, `FemaleRedguard` only.
The JSON key `fullname` renames an actor only in `GetTrainingStatsForcedRead:6798` (explicit "read JSON" of a
DoM actor). The display name matters to the generator in one place: it is part of the JSON file name.

### 4.7 Wealth and race value (not on the capture path)

`GetNPCWealth:9210`: `wealthlevel` from the JSON file if present; else `jobwealth[jobs]` (20.0 out of range),
x10 with an employer, x2 as a trainer, x2 / x10 for a player / private slaver; `int(value *
DOM_Core.wealth_modifier)` + gold carried. `GetRaceSexMultiplier:4115` uses `racemalevalue` /
`racefemalevalue` by race index, x0.3 for a vampire, x1.8 / x0.5 for an elder.

---

## 5. JSON overrides

### 5.1 File lookup: `OpenActorJSON` (4875-4956)

```
base = a.GetLeveledActorBase()
name = a.GetDisplayName(), or base.GetName() when that is ""
sex  = base.GetSex()
id   = ConvertIDToHex(GetLocalFormID(base))      // 8 lower-case hex digits, e.g. "0001db8f"; "00000abc" for an ESL
player = PlayerRef.GetDisplayName()
candidates, first hit wins:
  1. Diary Of Mine/<player>/<id>_<name>.json     (only when player != "")
  2. Diary Of Mine/<player>/<id>.json            (only when player != "")
  3. Diary Of Mine/NPC/<id>_<name>.json          new in 8.5.6f
  4. Diary Of Mine/NPC/<id>.json                 new in 8.5.6f
  5. Diary Of Mine/<id>_<name>.json
  6. Diary Of Mine/<id>.json
a candidate is a hit when JsonUtil.JsonExists(file)
  and int["gender"] (default sex) == sex                                   new in 8.5.6f
  and, for the candidates without a name in the file name: string["fullname"] (default name) == name
none: ""
```

- The plugin is **not** part of the key: only the local id and the display name. Among the 2625 shipped files
  26 ids are used by more than one file (up to 13), told apart by name. `pluginname`, `plugin`, `id`,
  `base_id_hex` and `basename` are written for information and never read.
- The id is that of `GetLeveledActorBase` (Q1).
- `OpenActorDefaultJSON:4958` tries 3, 4, 1, 2, 5, 6 and is used only for the description / journal fallback.
- Exports go to candidate 1 (`WriteActorJSON:5728`, `WriteJSON:5937`), or with an unnamed player to
  `Diary Of Mine/NPC/...` (`WriteActorJSON`) / `Diary Of Mine/...` (`WriteJSON`). `WriteJSON` runs when a DoM
  actor is released or transferred (`writeJSONRelease`, `writeJSONTransfer`, default true). A re-captured NPC
  therefore finds its own exported persona first.

### 5.2 When the file is used

| Setting (`DOM_Generator`, default true) | Effect when off |
|---|---|
| `readJSONForUniques` / `readJSONForSpawned` | `GetNPCTraits` and `GetVirginStatus` take the no-file path for unique / non-unique actors; `GetHiddenKinksNumber` returns 0 |
| `readJSONTraitsToggle` | traits are not read (the file is still used for the rest) |
| `readJSONTraitsWarning` | no message box |
| `ReadJSONVirginityToggle`, `ReadJSONTrainingToggle`, `ReadJSONRelationshipToggle`, `ReadJSONKinksToggle`, `ReadJSONMemoriesToggle` | that part is not read |

`GetTrainingStatsRead:6513-6517` and `SetMemories:6133-6137` test `is_unique && !readJSONForSpawned` in their
second branch (it should be `!is_unique`), so `readJSONForSpawned` wrongly blocks uniques and never blocks
spawned actors there.

### 5.3 Traits from the file

`GetTraitsFromFactionOrReadOrGenerated:5284` (first contact) and `GetTraitsReadOrGenerated:5137`
(`Restore_Persona`, `ReadActorJSON`):

```
if readJSONTraitsWarning:
    file = OpenActorJSON(a)
    if file != "":
        button = DOMPersonalityReadModeMessage.Show()      // 12C5D8 "Load actor personality from JSON file?"
        0 "Yes":                    readJSONTraitsToggle = true
        1 "Yes [Don't ask again]":  readJSONTraitsToggle = true;  readJSONTraitsWarning = false
        3 "No [Don't ask again]":   file = ""; readJSONTraitsToggle = false          (keeps asking - quirk)
        else (2 "No"):              file = ""; readJSONTraitsToggle = false; readJSONTraitsWarning = false
elif !readJSONTraitsToggle: file = ""
else: file = OpenActorJSON(a)
if file == "":  return GetTraitsFromFactionOrGenerated(a)   // resp. GetTraitsGenerated(a)
for i in 0..11:
    T[i] = member of trait faction i ? raw rank : GetTraitValueFromJSON(file, i)   // the Restore variant ignores factions
clamp to 0..100
```

With default settings the message box opens in the middle of the first `GetNPCTraits` for every NPC that has a
file. When the traits come from the file `GetTraitsGenerated` does not run: no seeding, no draw, no
DOMRandomSeed, and the virginity defaults that are still needed draw from the stale stream (section 2.4).

`GetTraitValueFromJSON(file, i):5201` — `x = float[traitnames[i]]` (default -1); `x > 0` returns x; otherwise
the fallback chain (each "-1" step is taken when the value is not > 0, the last step has default 50.0):

| i | Chain after `traitnames[i]` |
|---|---|
| 0 | honesty |
| 1 | emmotionality; emotionality; `100 - calmness` |
| 2 | extraversion |
| 3 | agreeableness; gentleness; kindness; nice |
| 4 | conscientiousness |
| 5 | openness |
| 6 | willpower; wilpower |
| 7 | toughness |
| 8 | sensuality |
| 9 | submissivity; submitivity; `100 - dominance` |
| 10 | boldness |
| 11 | smartness; intelligence |

A stored value of exactly 0 (or negative) counts as missing. The shipped NPC files all carry the 11 plain names
plus `willpower` (index 6 is found through the fallback; two files also have `wilfulness`).

`ReadBaseTraits:5643`: `float["base_" + traitnames[i]]` (default -1) for i = 0..11, or all -1 without a file;
negative -> -1, above 100 -> 100. Only `WriteJSON` writes these keys.

### 5.4 Other keys read

| Area | Keys | Reader |
|---|---|---|
| identity | `gender` (int), `fullname` (string) | `OpenActorJSON` |
| virginity | `virgin*status` (int, 0..4), `virgin*` (int, 1 = virgin, 0 = not) | 4.1 |
| relationship | `playerrelationship` (int) | 4.2 |
| training | `trainingnames[0..25]` (float), `trauma`, `enslaved` (float, days) | 4.2 |
| counters | `counternames[0..34]` (int), `number_of_pain` ... `number_of_boughtslaves` | 4.2 |
| kinks | `hiddenkink0..7`, `knownkink0..7` (int index or string name) | 4.3 |
| memories | `description`, `journal`, `memory_capture_*`, `memory_origin_txt`, `memory_abuse_*<n>` | `SetMemories:6124` |
| wealth | `wealthlevel` (float) | `GetNPCWealth` |
| forced read only | `fulltitle`, `fullgender` | `GetTrainingStatsForcedRead:6771` |

Keys present in the shipped NPC files: the twelve trait keys (all 2625), `description`, `journal`, `fullname`
(all), `virgin*` (643 / 585), `hiddenkink0..3` (584 / 584 / 403 / 25), `gender` (141), `trauma` (9), and one
file with training and counter values.

---

## 6. Old native port reuse map

"Same" = the function body is identical in 8.4.1 and 8.5.6f after removing comments, whitespace and letter
case (compared with a scratch script over both source trees).

### 6.1 Generator functions in `Generator.cpp`

| C++ (line) | Papyrus it reproduces | 8.5.6f vs 8.4.1 | Verdict |
|---|---|---|---|
| `UtilSetRank` 54, `UtilRankFloat` 68, `UtilRankInt` 77, `UtilRankDate` 82 | `DOM_Util.SetFactionRank`, `GetFactionRankFloat`, `GetFactionRankInt`, `GetFactionRankDate` | same | reuse as is |
| `Script` / `Bound` 111-218 | reads properties and variables of the live `DOM_Generator` object (`seed`, `__traitNames`, `__classDescs`, `DOM01.*`) | n/a | obsolete as a mechanism if NG owns this state; the data it fetched is listed in sections 2-4 |
| `Contains` 236 | `StringUtil.Find(...) >= 0` | n/a | reuse as is |
| `IsYoungAdult` / `IsChild` / `IsElder` (string) 244-246 | `IsYoungAdult`, `IsChild`, `IsElder` | changed | re-check: now take the actor; `IsChild` tests `Actor.IsChild()` first, `IsElder` tests `ElderRace` first, empty race string is computed / returns false (3.3) |
| `RaceString` 248 | race string | moved into `GetRaceString`, same text | reuse; add the "" result for a missing base / race; base per Q1 |
| `BonusTable` / `Bonus` 261-298 | `GetTraitBonus` | same | reuse as is |
| `Ctx::Load` 314 | context | n/a | re-check: uses `GetTemplateBase()` where Papyrus uses `GetLeveledActorBase()` (Q1) |
| `Ctx::Uniform` 356, `Three` 366, `Random3P` 374, `Random3Scaled` 382, `Random3N` 384 | `RandomUniform`, `Random3P`, `Random3Bonus`, `Random3*Bonus`, `Random3N` | same | reuse as is |
| `EngineRandomFloat` 393 | `Utility.RandomFloat()` for a new DOMRandomSeed | same | reuse as is (not reproducible by nature) |
| `PlaceOfOrigin` 402 | `GetPlaceOfOriginIndex` | changed | re-check: 60 town / DLC / Cyrodiil branches added before the 14 hold branches (4.4) |
| `JobOfOrigin` 426 | `GetJobOfOriginIndex` | changed | re-check: rank 19 is `IsVampire(a, "")` |
| `EmployerOfOrigin` 557, `TrainerOfOrigin` 592, `ClassOfOrigin` 618 | `Get{Employer,Trainer,Class}OfOriginIndex` | same | reuse as is (the employer-faction quirk is kept) |
| `OriginName` 644 | `DOM_Diary.Get*OfOriginName` + `Get*NameByIndex` | `GetPlaceNameByIndex` changed | re-check: the place fallback is `"Skyrim"` (has a bonus list, adds 12 draws), not `"unknown place"` |
| `HasKeywordString` 663 | `Form.HasKeywordString` | n/a | reuse as is |
| `TraitBonusForActor` 669 | `GetTraitBonusForActor` | changed | re-check: Vampire list added after the age lists; race matched by form through `GetNormalRace` (was a substring search of the race string, which could match several lists); age predicates take the actor |
| `TraitsGenerated` 740 | `GetTraitsGenerated` | changed | re-check: `GetLocalFormID` (12-bit id for light plugins) in all three places |
| `kTraitFactions` 825 | DOMListHEXACOFactions order | same | reuse as is |
| `HasAssociation` 831 | `DOM_Core.HasSpouse` / `HasLover` | same | reuse; base per Q1 |
| `JobsAndEmployers` 845 | the jobs / emps block of the virginity defaults | same | reuse as is |
| `VirginDefault` 865 | the five `Get*VirginDefaultStatus` | changed | re-check: only the age predicates changed; chances and order are the same |
| `TrainingFloat` 989, `TrainingInt` 999, `FactionOrJsonDate` 1009 | `GetTrainingFloat`, `GetTrainingInt`, `GetTrainingDate` + `GetFactionOrJSONDateValue` | same | reuse as is |
| `kPahStats`, `TrainingNative`, `PahGet` 1058-1106 | `DOM_PAH.has*Training` / `Get*FromFaction` | same | reuse as is |
| `ActorJsonNames` 1132 | `OpenActorJSON` | changed | re-check: six candidates (two new `NPC/` ones), `gender` and `fullname` checks, `GetLocalFormID` |
| `GenTraitsGenerated` 1155 | wrapper of `TraitsGenerated` | - | follows `TraitsGenerated` |
| `GenTraitsFromFactions` 1168 | `GetTraitsFromFactions` | same | reuse as is |
| `GenTraitsFromFactionsOr` 1184 | faction overlay of `GetTraitsFromFactionOrGenerated` / `...OrReadOrGenerated` | first same; second changed only in how the JSON values are read | reuse; the JSON values now come from `GetTraitValueFromJSON` (5.3); add the final clamp |
| `GenSetTraitFactions` 1200 | `SetNPCTraits`, branch A | same | reuse; the 0..100 clamp of 4707-4717 was left in Papyrus and has to move in; branch B is not covered |
| `GenVirginGenerated` 1214 | `GetVirginStatusGenerated` | same | reuse as is (keeps the V, O, A, S, G order) |
| `GenVirginReadOrGenerated` 1233 | `GetVirginStatusReadOrGenerated` | a log line removed | reuse as is |
| `GenVirginFromFactions` 1261 | last loop of `GetVirginStatus` | same | reuse as is |
| `GenSetVirginFactions` 1277 | `SetVirginStatusFactions` | changed | re-check: now the engine `SetFactionRank` (0 is stored), was `DOM_Util.SetFactionRank` |
| `GenTrainingFromJson` 1296 | `GetTrainingStatsFromFactionsOrRead` after the relationship step | same | reuse as is (list sizes are data: 35 counters now) |
| `GenTrainingFromFactions` 1349 | `GetTrainingStatsFromFactions` | same | reuse as is |
| `GenOriginIndex` 1624 | dispatcher of the five origin functions | - | follows them |
| `GeneratorMode`, `PersonalityJSON`, `FirstUse`, `Who`, `VerifyFloats`, `VerifyInts` | plumbing of the hybrid 8.4.1 build | n/a | obsolete; a compare mode like `Verify*` is worth keeping while Papyrus still runs |

### 6.2 Other code in the same file (outside this contract)

| C++ | Papyrus | 8.5.6f vs 8.4.1 | Verdict |
|---|---|---|---|
| `PRemoveFromFaction`, `PGetRankInt`, `PGetRankFloat`, `PSetRankInt`, `PSetRank`, `PSetIntFaction`, `PSetBoolFaction`, `PSetInFactionAsInt`, `PSetRankFloat` 1785-1849 | `DOM_Util` faction helpers | same (`DOM_Util` only gained functions) | reuse as is |
| `ZazIsRestraint`, `Restraints` | `DOM_ZAZ.IsItemRestraint`, `hasKeyword*` | same | reuse as is |
| `ZazFindCuffs` | `DOM_ZAZ.FindCuffs` | a local variable removed, same loop | reuse as is |
| `CollectEquipment`, `EquipSaveForms`, `SaveEquipmentSnapshot`, `FinishEquipmentSnapshot`, `EquipMissing` | `DOM_Equip.SaveCurrentEquipment` / `RestoreCurrentEquipment` | changed | re-check: both loops now run from the last item to the first |
| `CleanEnemyFactions` | `DOM_Core.RemoveFromEnemyFactions`, `IsEnemyFaction` | same | reuse as is |
| `CloneSaveFactions`, `CloneRestoreFactions`, `CloneCopyFactions`, `HideClone` | `DOM_Core.SaveFactions1/2`, `RestoreFactions`, `copyFactions`, clone hiding | same | obsolete if NG does not clone |
| `PIsFollower`, `PMightHaveFamily` | `DOM_Core.IsFollower`, `mightHaveFamilyOrFriend` | same | reuse as is |
| `PFactionRanks` | helper (rank or -9999) | n/a | reuse as is |

### 6.3 8.5.6f functions on the first-contact / capture path that the old C++ does not cover

- Orchestration: `GetNPCTraits` (including the DOMHasPersonality lock), `GetPersonalityFromFactionOrGenerated`,
  `GetPersonalityFromFactionOrReadOrGenerated`, the dispatcher part of `GetVirginStatus`.
- `SetNPCTraits` branch B (`DOM_Mind.SetHEXACOValues` / `SetHEXACOValue` / `CheckBase`).
- `CheckPotentialSlaverFaction`, `GetFacetValueByName`, `GetFacetByIndex`, `GetInverseFacetByIndex`,
  `GetFacet`, `IsFacetDependsOn`, `DOM_Util.FacetToModifier` / `ModifierToFacet`.
- New in 8.5.6f: `DOM_Util.GetLocalFormID`, `GetTraitValueFromJSON`, `GetRaceString`, `GetNormalRace`,
  `GetRaceVampire`, `IsVampire`, `IsSameRace`, `GetRaceIndex`, the actor-based `IsElder` / `IsYoungAdult` /
  `IsChild`, `ReadFactions` (BSHeartland factions), `OpenActorDefaultJSON`, `GetDescription`, `GetJournal*`,
  `GetActorDescription`, `GetActorJournal`.
- `ReadBaseTraits`, `SetMemories`.
- Kinks: `GetActorKinksRead`, `GetHiddenKinksNumber`, `GetHiddenKink`, `GetKnownKinksNumber`, `GetKnownKink`,
  `GetNumberOfKinks` (changed: by race form, new ranges), and on the mind side `SetKinks`,
  `SetHiddenKinksFromFactions`, `SetHiddenKinksFromJSON`, `SetHiddenKinksRandom` (changed: retry counter also
  for filtered kinks), `AddHiddenKink` (now returns bool), `AddHiddenKinkInSlot`, `SetKnownKinksFromFactions`,
  `DOM_Core.FilterKink` (changed: rejects nameless kinks), the kink name lookups.
- Mind state: `SetDefaultTraits`, `SetBaseTraits`, `CheckFacets`, `DOM_Mind.SetVirginStatus` (changed: now
  writes the factions).
- `DOM_PAH.CheckTrainingFactions` (only with Paradise Halls).

### 6.4 Tooling gap found on the way

`tools\psclib.py` (`RE_FUNC`) does not match a return type written with a space before the brackets. Three
functions are therefore missing from `port-map.json` and from `docs\upstream-diff-8.4.1.md`:
`DOM_Generator.GetTraitBonusForActor` (`float [] Function`, line 4308 — changed between the versions),
`DOM_Core.SaveFactions1` and `SaveFactions2` (`Int [] Function`, 9557 / 9584 — same).

---

## 7. Open questions

Nothing below was guessed in the sections above; where a section depends on one of these it says so.

- **Q1. Which base does `GetLeveledActorBase()` return for a leveled actor?** The usual SKSE idiom
  `GetLeveledActorBase().GetTemplate()` implies it is the run-time base (FF-prefixed FormID) and not the
  template. The old port uses `Actor::GetTemplateBase()` (the template from `ExtraLeveledCreature`) for the
  FormID, `IsUnique`, sex, race, class, name and relationships. If the two differ, the old port's seed and JSON
  id differ from Papyrus for every leveled NPC. One log line in game (`GetLeveledActorBase().GetFormID()` of a
  bandit) settles it. Not verified here.
- **Q2. `IsInFaction` for ranks of -2 and below.** DOMRandomSeed stores -128..127. The NG / old-port
  convention is "member unless the rank is -1". If the engine's `IsInFaction` is false for every negative rank,
  half of the non-unique NPCs would draw a new seed on each generation (visible only when traits are generated
  again, for example after a persona reset). Also unverified: what `GetFactionRank` returns after
  `RemoveFromFaction` (-1 or -2); the generator only tests `>= 0`, `< 0` and `== 1`, so this does not change
  section 3 or 4.
- **Q3. `JsonUtil.FormListToArray` with forms of missing plugins.** `raceforms` / `racevampireforms` name five
  optional race plugins. If unresolved entries are dropped instead of kept as `None`, every index after them
  shifts against `racedescs`, `racemalevalue` and the ranges of `GetNumberOfKinks` (a Nord would read the list
  of another race). Section 3.3 and 4.3 assume the positions are kept.
- **Q4. Can `SetNPCTraits` take branch B during the first `SetPersonality`?** By the registration order in
  `DOM_SlaveManager.AddActor` it cannot, but a concurrent `UpdateActorArray` (game load, another capture) could
  register the alias early. In branch B a fresh alias has `__HEXACO_Base[i] == 0.0` (not negative), so every
  trait would be limited to `trait_variation` (25). `ClearValues` does not reset the trait and base arrays of a
  reused alias either. Not observed, only derived from the code.
- **Q5. JsonUtil type handling.** Whether `GetFloatValue` finds a value stored in the `int` section (one
  shipped file has `trauma` there) and whether `GetIntValue` on a string-valued kink key returns the default
  (assumed in 4.3) was not checked against the PapyrusUtil source. Also assumed: `JsonExists` is true exactly
  when the file is on disk or already loaded.
- **Q6. `Utility.RandomFloat(0.0, 1.0)` upper bound.** If 1.0 can be returned the new seed is -128 through the
  `% 256`; harmless either way.
- **Q7. The message box.** With default settings the original asks "Load actor personality from JSON file?"
  inside `GetNPCTraits`. The old native build replaced it with a setting (`PersonalityJSON`). What NG does is a
  design decision, not derivable from the source.
- **Q8. `DOM_PlayerAlias.GetEnforcerModifier`** (the divisor in 3.8) comes from the player's own mind and was
  not analysed.
- **Q9. Order of `JsonUtil.PathMembers`** for `kinksList`. Kink indices assume the keys come back sorted
  (`Kink000` .. `Kink127`), as they are in the file.
- **Q10. Interleaving.** How often two generations actually overlap in the original (section 2.4) is unknown.
  When they do, the Papyrus result is not reproducible by any implementation.
- **Q11. `Actor.GetAV` at generation time.** The values depend on when the first `GetNPCTraits` happens
  (section 1.3, point 2). Whether NG should generate before `LockActor` zeroes the AI data is a design
  decision; the original does both, depending on the path.
