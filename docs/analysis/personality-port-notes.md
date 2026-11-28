# Personality generator port - notes for the merge

Diary of Mine 8.5.6f `DOM_Generator` (plus the parts of `DOM_Mind`, `DOM_Util`, `DOM_Diary`, `DOM_Core` it needs) as
native code in Chains of Dominion. Specification: `docs\analysis\generator-contract.md`.

Build: `BUILD OK build\windows\x64\releasedbg\ChainsOfDominion.dll 1610752 bytes, MD5 83188CA0C73FFF5D727EDFDA4D127E1C`.
The DLL contains no local paths or machine names (checked as ASCII and UTF-16).

## New files

| File | What |
|---|---|
| `src\Personality.h` | public API: `Define`, `Install`, `Save` / `Load` / `Revert`, `Ensure`, `OnCaptured` (+ `Profile`), facet helpers, `GetNumberOfKinks`, `GetLocalFormID` |
| `src\Personality.cpp` | generator, origins, virginity, kinks, JSON training read, facets, self-test, all Shim handlers |
| `src\PersonalityData.h/.cpp` | JsonUtil emulation over `Data/SKSE/Plugins/StorageUtilData` (typed sections, case-insensitive keys, cache by file time) and the tables of `PersonalityTraits.json`, `Descriptions.json`, `KinkReasons.json` |

No existing module was changed except `src\main.cpp`.

## main.cpp lines to merge

```cpp
#include "Personality.h"                                   // after #include "PanelModule.h"

CoD::Personality::Install();                               // kDataLoaded, right after CoD::Registry::LoadTables();
                                                           // (Forms::Load and Settings::Load ran before)
CoD::Personality::Define();                                // plugin load, after CoD::Bridges::Define(), before
                                                           // SKSE::GetPapyrusInterface()->Register(...)
CoD::Personality::Save(a_serde);                           // save callback, after CoD::Bridges::Save(a_serde);
CoD::Personality::Revert();                                // revert callback, after CoD::Bridges::Revert();
} else if (type == 'PGEN') {                               // load callback, before the 'BQUI' branch
    CoD::Personality::Load(a_serde, version, length);
```

Co-save record `'PGEN'` version 1: one `int32` - the shared `seed` of the generator stream (DOM_Generator's script
variable). Revert / new game: seed 0, as the script variable starts. Nothing else the Papyrus object kept across calls
matters: `last_mod_name/index` of `GetFacetValueByName` is a pure cache, `readJSONTraitsWarning/Toggle` are replaced by
a setting (Q7), the `__xxx` arrays are read from the JSON files at data load.

## Wiring for the main session (not done here)

- `std::array<float,12> Personality::Ensure(RE::Actor*)` = `GetNPCTraits`. First call generates and writes everything,
  later calls read the trait factions back. `nullptr` returns all zeros.
- `Profile Personality::OnCaptured(RE::Actor*)` - the generated part of `DOM_Mind.SetPersonality`, in the original order:
  `GetNPCTraits` -> `ReadBaseTraits` (base = JSON `base_<trait>` or the trait) -> `GetTrainingStatsFromFactionsOrRead`
  -> `GetVirginStatus` + `SetVirginStatusFactions` -> `SetKinks(0)` (hidden kinks from factions, from JSON, random,
  then known kinks from factions) on empty slots, as after `ClearValues`. It returns what the mind would keep
  (traits, base traits, virginity, the 8 hidden / 8 known kink slots); a caller that only wants the factions can ignore
  the return value (`Personality::OnCaptured(actor);` compiles). Not done: memories, diary, SexLab stats, outfit, mood,
  `CheckFacets` (facets are computed on demand by `GetFacetByIndex`).
- Both must run on the main thread. Everything takes one recursive lock, so a generation is never interleaved
  (contract 2.4). Q11 (generate before or after `LockActor` zeroes morality / confidence / assistance) is the caller's
  decision: the generator reads the AVs at the moment it runs, as the original.

## Settings

Added (own): `PersonalityFromJson` - bool, default 1, page "Chains of Dominion", section "Personality". Replaces
`readJSONTraitsWarning` + `readJSONTraitsToggle` (Q7). The schema entries `ReadJSONTraitsWarning` and
`ReadJSONTraitsToggle` are now read by nothing; `tools\gen_settings.py` should mark them `dropped` ("replaced by
PersonalityFromJson") - not done here (main tree).

Read from DoM's schema: `RandomFlat`, `TraitGenderBonus`, `TraitRaceBonus`, `TraitAgeBonus`, `TraitJobBonus`,
`TraitClassBonus`, `TraitPlaceBonus`, `seedUniques`, `ReadJSONForUniques`, `ReadJSONForSpawned`,
`ReadJSONVirginityToggle`, `ReadJSONTrainingToggle`, `ReadJSONRelationshipToggle`, `ReadJSONKinksToggle`,
`VirginVToggle` / `VirginGToggle` / `VirginAToggle` / `VirginOToggle` / `VirginSToggle`, `KinksPlayerSubToggle`,
`KinksPlayerDomToggle`. `TraitVariation` is not used (branch B of `SetNPCTraits`, not ported).

## Shim handlers added (99 + 1 quiet)

All names and signatures were checked against `data\shim-table.json` (script, source name, parameter count / types);
all form names against `forms.json` bindings; all setting keys against `settings-schema.json`.

- **DOM_Generator (83):** GetNPCTraits, GetTraitsFromFactions, GetTraitsGenerated, GetTraitsFromFactionOrGenerated,
  GetTraitsFromFactionOrReadOrGenerated, GetPersonalityFromFactionOrGenerated,
  GetPersonalityFromFactionOrReadOrGenerated, GetTraitValueFromJSON, ReadBaseTraits, CheckPotentialSlaverFaction,
  GetTraitBonus, GetTraitBonusForActor, RandomUniform, RandomFlat, Random3N, Random3P, Random3Bonus,
  Random3GenderBonus, Random3RaceBonus, Random3AgeBonus, Random3JobBonus, Random3ClassBonus, Random3PlaceBonus,
  RandomTriangle, RandomGaussianApprox, GetRaceString, IsChild, IsElder, IsYoungAdult, IsVampire, IsSameRace,
  GetNormalRace, GetRaceVampire, GetRaceIndex, GetPlaceOfOriginIndex, GetJobOfOriginIndex, GetEmployerOfOriginIndex,
  GetTrainerOfOriginIndex, GetClassOfOriginIndex, SetPlaceOfOrigin, SetJobOfOrigin, SetEmployerOfOrigin,
  SetTrainerOfOrigin, SetClassOfOrigin, GetPlaceNameByIndex, GetJobNameByIndex, GetEmployerNameByIndex,
  GetTrainerNameByIndex, GetClassNameByIndex, GetVaginalVirginDefaultStatus, GetGangVirginDefaultStatus,
  GetAnalVirginDefaultStatus, GetOralVirginDefaultStatus, GetSameVirginDefaultStatus, GetVirginStatusGenerated,
  GetVirginStatusReadOrGenerated, GetVirginStatus, SetVirginStatusFactions, SetVirginStatus,
  GetTrainingStatsFromFactionsOrRead, GetNumberOfKinks, GetHiddenKinksNumber, GetKnownKinksNumber, GetHiddenKink,
  GetKnownKink, GetActorKinksRead, OpenActorJSON, OpenActorDefaultJSON, GetFacet, GetFacetByIndex,
  GetInverseFacetByIndex, IsFacetDependsOn, GetFacetValueByName, GetFacetValueByIndex, GetFlatModifier, GetNPCFeelings,
  GetFacetIndexByName, GetInverseFacetIndexByName, GetFacetNameByIndex, GetInverseFacetNameByIndex,
  GetModifierNameByIndex, GetInverseModifierNameByIndex, GetTraitNameByIndex
- **DOM_Diary (5):** GetPlaceOfOriginName, GetJobOfOriginName, GetEmployerOfOriginName, GetTrainerOfOriginName,
  GetClassOfOriginName
- **DOM_Core (6):** GetJSONKinkReasonNameByIndex, GetJSONKinkReasonIndexByName, GetJSONKinkReasonName,
  GetJSONKinkReasonNameForMales, GetJSONNumberOfKinkReasons, FilterKink; `Quiet`: SetJSONKinkReasons (the table is
  loaded natively at data load)
- **DOM_Util (5, static):** GetLocalFormID, ConvertIDToHex, FacetToModifier, ModifierToFacet, IsSmallKink

The Random* handlers share the native seed with the generation (the Papyrus object no longer exists).

`tools\check_handlers.py` was not run: it reads `src\` of the main tree only (ROOT = the script's parent folder, no
src argument). The same checks were done for this copy with a scratch script (0 misses), and its regexes would not see
these handlers anyway (they go through small `G/D/K/U` lambdas around `Shim::On`).

## Self-test (Install)

Reproduces contract 2.4: for the four rows (0x0A2C8E unique, 0x013BBF unique, 0x03DEE5 with DOMRandomSeed -128 and
127) the seed after seeding, U1..U3 and Random3N #1..#4 as float bits, plus the 0x0A2C8E seed after 3 draws
(-1703816508) and after 12 Random3N (-120815987). Expected log line: `personality: self-test 34/34`. A mismatch logs
each wrong value and `self-test n/34 - the generator does NOT reproduce ...`. The same RNG code was compiled with MSVC
in a scratch program and printed exactly the contract table. `Personality.cpp` has `#pragma fp_contract(off)` and
`float_control(precise, on)` because CommonLib builds itself with `/fp:contract`.

Per generation: `personality: <name> <formid> traits h e x a c o / w t s sub b sm (seed <start seed>[ offset <DOMRandomSeed>], generated|from json)`.
Per capture: `personality: captured <name> <formid> - virginity ..., hidden kinks n [8 slots], known n`.

## Contract quirks kept

- Seeded generator bit for bit: 32-bit wrap, `imod 0x80000000` only turning INT32_MIN into 0, `|seed/2^31|` (1.0
  reachable), float32 in source order, `Random3*Bonus` reads its setting after the draws.
- Seeding with `GetLocalFormID` (12-bit id for light plugins) in the seed, the JSON id and `ConvertIDToHex`;
  `4257*(formID+68)` wraps; new DOMRandomSeed from the engine RNG, written raw (negative values included).
- `GetTraitsFromFactionOrGenerated` always generates (all draws, DOMRandomSeed written) before the faction overlay.
- Trait 9: `U() > 0.5` adds bonus[9], else subtracts bonus[12]; AI-data adjustments scaled by `TraitPlaceBonus`;
  Assistance exactly 1: no draw.
- Gender list assigns (0.0 for a zero entry), the other lists add; `Animal` list uses its first 13 of 26 values;
  race lists matched by form through `GetNormalRace`, every matching slot applies (no break).
- `GetPlaceNameByIndex` falls back to "Skyrim" (which has a bonus list: 12 extra draws); `placedescs` used as shipped
  (names from 44 on one index lower - only names / the bonus of rank 69 are affected).
- Place: first match in the 8.5.6f order (towns ... BSHeartland soft factions ... holds); no match returns 0 unstored.
  Job: rank 19 = `IsVampire(a, "")`; soft factions (wenches, AYGAS, Hydra, vanilla-bandit slaves incl. the
  Hydra-tests-but-MoreBanditCamps-loads branch of DOM_Core:1712, ZaZ). Index 0 is never stored (`DOM_Util.SetFactionRank`).
- `GetClassOfOriginIndex` reads the EMPLOYER faction (returns the employer index for court staff).
- `GetJobNameByIndex` `-40` shift for idx >= 100 while `jobdescs` < 100.
- Virginity: `GetVirginStatusGenerated` order V, O, A, S, G written by list index (Gangbang <- oral, Oral <- same,
  Same <- gang); ReadOrGenerated uses the list index for the default function; status 0 stored with the engine
  SetFactionRank; `jobs < 4` true for no job (nobility bonus); vaginal: spouse/courting -> 4, DOMTrainVaginal >= 1 -> 3;
  same-sex has no elder bonus; anal spouse +0.2 / lover +0.1.
- `CheckPotentialSlaverFaction`: only on the generating call; `rank > 127` -> nothing written; `insensitivity` from a
  nested `GetNPCTraits` (integer ranks by then).
- `SetHiddenKinksFromFactions` skips rank 1; `AddHiddenKink` small-kink (40..49) replacement; random kinks give a slot
  up after more than 10 failures (also for filtered kinks); valid kink = name/index round trip; `GetHiddenKink`
  without the unique/spawned test (only `GetHiddenKinksNumber` has it).
- `GetTrainingStatsFromFactionsOrRead`: pose asks `hasRespectTraining` (DOM_Generator 6393), indices 6..17 only,
  house/work/combat via `GetFactionRankFloat`, dates split back with 127 caps and zeros stored, DOMNbSex raised to
  DOMNbRape.
- `GetFacetValueByIndex` negative index uses `-ifacet+1` (as the original).
- `ReadBaseTraits`: negative -> -1, above 100 -> 100.

## Decisions on the open questions

- **Q1 (`GetLeveledActorBase`)**: `Actor::GetActorBase()` - the reference's own base object. For a leveled actor that
  is the temporary base the engine built (FF id), which is what Papyrus `GetLeveledActorBase()` returns (the SKSE
  idiom `GetLeveledActorBase().GetTemplate()` exists exactly because it is not the template). `GetTemplateBase()`
  (ExtraLeveledCreature's template, used by the old port) is NOT used. Used for local id (seed, JSON file id), IsUnique,
  sex, race, class, name, relationships. Consequence to check in game: a leveled NPC's local id is the low 24 bits of
  its FF base, so its seed depends on the spawn and no `NPC\<id>.json` matches it. One log line settles it (compare
  `GetActorBase()` and `GetTemplateBase()` ids of a bandit); switching is a one-line change in `Base()`.
- **Q2**: DOM factions: member = registry rank >= 0. DOMRandomSeed: any value stored in the sheet counts (so -1..-128
  keep the NPC's seed); a live rank is used only when the sheet has none and it is not -1.
- **Q3**: `raceforms` / `racevampireforms` keep their 17 positions; a race of a missing plugin is `nullptr`.
- **Q7**: no message box. `PersonalityFromJson` (default on) = "Yes [Don't ask again]".
- **Q8**: `DOM01.GetEnforcerModifier(PlayerRef)` is not ported; the neutral divisor 1.0 is used (branch `rank / m`).
  Commented in `CheckPotentialSlaverFaction`.
- **Q5** (JsonUtil types): sections are kept strictly apart (a float read does not see an `int` key) - the one shipped
  file with `trauma` in the `int` section therefore reads 0 for it. JsonExists = file on disk.
- **Q9**: `kinksList` members in sorted key order (nlohmann sorts objects; the file is Kink000..Kink127 anyway).
- **GetNPCTraits rank 0** ("being generated"): the original waits up to 10 s then forces rank 1. Native generation is
  atomic, so rank 0 can only be a leftover of an interrupted Papyrus run: it is set to 1 at once (logged).

## Not ported (and why)

- `SetNPCTraits` branch B (`DOM_Mind.SetHEXACOValues` with `trait_variation`) - there is no native mind; branch A is
  what runs at first contact and during the first SetPersonality. No `SetNPCTraits` handler is registered.
  Same for `GetModifiers` / `GetInverseModifiers` (they return the mind's facets for a DoM actor).
- `GetPersonalityGenerated`, `GetPersonalityReadOrGenerated`, `GetTraitsReadOrGenerated`, `Restore_Persona`,
  `ReadActorJSON`, `ReadJSON`, `Alter_*`, `Zombie_Persona`, `EraseMemoryActor` - persona reset / MCM paths, not on the
  capture path.
- `WriteActorJSON`, `WriteJSON`, `SetJSON*FromFaction`, `SetMemories`, descriptions / journals, wealth, price,
  `GetRaceSexMultiplier` - export and diary, outside this task.
- `GetTrainingStatsRead`, `GetTrainingStatsForcedRead`, `GetTrainingStatsFromFactions(DOM_Mind)` (copies factions into
  the mind), the `Get*Training(file, actor)` / `GetTraining{Float,Int,Date}` / `GetFactionOr*` / `GetFactionFrom*`
  helpers as handlers (used natively inside `GetTrainingStatsFromFactionsOrRead` only).
- In `GetTrainingStatsFromFactionsOrRead`: Paradise Halls (`DOMPAH.CheckTrainingFactions`, PAH factions) - only the
  "PAH not installed" path; the SexLab merge of `readSexlabValuesToggle` into oral / vaginal / anal; raising the
  relationship rank to the player from `playerrelationship` (no native setter found in CommonLib; no shipped file has
  the key) - logged when a file asks for it.
- `Fill*FactionsList` / `Initialize` / `ReadDescriptionsFile` / `ReadTraitBonusFile` / `ReadFactions`: native code uses
  the fixed orders and its own tables; the FormLists `DOMListHEXACOFactions` etc. are NOT filled. If remaining Papyrus
  reads those lists at run time, the main session may want them filled natively (or the readers ported).
- `DOM_Core.SetFilterKink` and the per-sex MCM kink filter arrays: they do not exist in NG, so `FilterKink` treats them
  as "never created" (all allowed), as the original does before the MCM page was opened.
- Kink arousal / training-stat lookups, `GetKinkMessage`, `DOM_Mind` kink functions as handlers (they work on the
  mind's slots; the capture-time rules are inside `OnCaptured`), `GetOccupationOfOriginName`, `GetRaceName`,
  `WillObey`, `GetReactionChance`, `IsWillingToHaveSexWith`, `SetNPCDefaultTraining/Stat`.

## Unsure

- **`HasKeywordString("ActorType...")` on an Actor** (bonus lists Animal / Creature / Undead): implemented as the
  contract says (`Actor::HasKeyword`). I believe SKSE's `Form.HasKeywordString` casts the form to `BGSKeywordForm`,
  which an Actor reference is not - then the original never applies these three lists. Not verified (no SKSE source
  here); if confirmed, remove the three `add(...)` calls in `TraitBonusForActor`.
- `GetRelationshipRank` = `4 - BGSRelationship::GetRelationship(base, playerBase)->level`, 0 without one; uses the
  Q1 base for both. Runtime relationships set by scripts are assumed to be found by the same engine lookup.
- Names come from `GetDisplayFullName()`; file names are converted through the ANSI code page like PapyrusUtil's narrow
  paths. Names with characters a file name cannot hold just find no file.
- Raw rank of a non-member is the registry's -2 (Papyrus answers a negative value too; only `>= 0`, `< 0` and `== 1`
  are tested by the generator).
- Every NPC that gets a personality gets a registry sheet entry (DOMHasPersonality, traits, origins, seed ...), so the
  `PERS` co-save record grows with every NPC talked to - by design of the registry, but worth watching.
- The shim natives are assumed to run on the main thread (Shim.h says so); `Ensure` / `OnCaptured` from other threads
  are not safe (they touch actors and the registry).
- Not tested in game. Nothing was installed into `mods\`.
