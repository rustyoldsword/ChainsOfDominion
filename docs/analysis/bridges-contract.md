# Bridges contract: devices, Paradise Halls, public API and the libraries

Diary of Mine 8.5.6f, sources in `mods\PAH Diary Of Mine\Scripts\Source` (read only). Line letters used in the code
comments: **Z** DOM_ZAZ, **D** DOM_ZAD, **P** DOM_PAH, **API** DOM_API, **EV** DOM_SendEvt, **U** DOM_Util,
**EU** DOM_EquipUtil, **E** DOM_Equip, **A** DOM_Actor, **K** DOM_Keys, **I** DOM_Interactor.

## 1. Who calls these scripts at run time

All of Diary of Mine's core scripts are native shims, so a library function is reached only by:

| Caller | What it calls |
|---|---|
| Passthrough dialogue fragments | `DOM_Util.GetFactionRank / SetFactionRank / RemoveFromFaction` (17 fragments: Kimli quest, thugs, abduction perk/effect, quest ends), `DOM_Util.SendMessage2` (info effects, Diary.cpp), `DOM_Equip.CheckAndTransferOutfit` (DOMSlaveTransferOutfit, Clothes.cpp), `DOM_PAH.isPAHPlayerSlave / MoodInfo / TrainingMessage` (DOMMoodInfoEffect, DOMTrainingInfoEffectScript), `DOM_PAH.GetResignation/SubmissionFromFaction` (DOMThugSlaveHire), `DOM_PAH.MoveActorToDOM / MoveActorToPAH / SummonSlaves / SummonRunnerSlaves` (DOMSlaveMoveTo*, DOMMagicSummon*) |
| Device fragments (DOM_Keys / DOM_Interactor shims) | `DOMSlaveGag` I.DoEquipGag, `DOMSlaveRemoveGag` I.DoRemoveGag, `DOMSlaveBlindfold / RemoveBlindfold` K.DOMDoEquipBlindfold / DOMDoRemoveBlindfold, `DOMSlaveCuffs{Back,Front,Crossed,Boxtied,Yoke,Armbinder}` K.DOMDoWearCuffs(0..5), `DOMSlavePlug{Anal,Vaginal}` / `DOMSlaveRemovePlug*` K.DOMDoEquipPlug / DOMDoRemovePlug |
| Other mods' scripts shipped as sources only (no .pex in the mod) | `dse_dm_QuestDeviceManager` (Display Model 3) Z.DSE_DM_Register/UnregisterActor; `pahcore`, `BB_*`, `wseffect*` P / U functions |
| Other mods through the API | everything of DOM_API, the "DOMOn..." mod events of DOM_SendEvt (none in the owner's load order: searched `mods\*\Scripts\Source`) |
| The slave panel (native) | the tie-up menu's gag / plug / blindfold / cuffs branches (K 3649-3864) |
| The native modules | Clothes (device tests, equip rules), Mind (device flags), Captivity (release, capture, behaviour events) |

## 2. DOM_ZAZ (138 natives) and DOM_ZAD (34) - `src\Devices.*`

| DoM | Lines | Native |
|---|---|---|
| Initialize: ZaZ / HSH / AYGAS / Leash / SBC / Defeat / DM3 forms and keywords, keyword additions, ZaZ version, furniture list | Z 192-480, D 39-96 | `Devices::Install` (kDataLoaded), `Devices::OnGame` (PAH's dwarven-device keyword, a PAHCore property) |
| AddKeywordToForm / RemoveKeywordOnForm / AddFormToList / RemoveFormFromList | Z 482-522, D 98-118 | memory-only keyword and list edits, as PO3 did |
| Furniture getters (ZaZ, else AYGAS / HSH quest properties, else DoM's own) | Z 524-722 | read now; AYGAS / HSH properties through `Vm::Property` |
| Item getters: leash collars, collars, ankles, cane, cuffs by smartness, cuffs, yoke, armbinder, gags, blindfolds, hoods, plugs | Z 724-1006, D 120-126 | `Devices::Gag / Blindfold / Plug / WristRope / CuffsRope` + local |
| has* (flag faction, else worn), worn* (keywords), Defeat, furniture / milking tests, punishment weapon | Z 1008-1225, 1457-1540, D 128-283 | `Devices::Worn* / Has*` |
| hasKeyword* / Is* item tests | Z 1227-1455, D 285-398 | `Devices::IsItem*` |
| Find / GetEquipped Cuffs, Collar, Gag, Blindfold | Z 1542-1649 | worn only (bug fix, 4) |
| ZaZ slave / slaver / gag-talk factions | Z 1651-1705 | live factions (another mod's) |
| DSE_DM_Register / UnregisterActor | Z 1707-1726 | logged only (on-duty states not ported) |
| RegisterForSexLab, Write/ReadConfig (ZaZ's zbfSexLab) | Z 1728-1747 | by name, only with ZaZ |
| AddExtFurniture | Z 1749-2089 | returns at once for ZaZ 8+ (every SE ZaZ); the lists for older ZaZ are not carried |
| D.GetRenderedDevice / ManipulateGenericDevice (zadLibs) | D 261-273 | ManipulateGenericDevice by name when DD is loaded; GetRenderedDevice has no native answer (no caller in DoM) |

Device orders on a captive (A) and on anyone else (K / I branches):

| Order | DoM | Native |
|---|---|---|
| gag on / off, chosen gag | K 3865, I 571-638, A 5786-5846, 6537-6560 | `PutGag / TakeGag` |
| blindfold on / off, chosen blindfold or hood | K 3813, 4545-4593, A 5848-5882, 6562-6585 | `PutBlindfold / TakeBlindfold` |
| plugs | K 3796, 3846, 4595-4658, A 5884-6003, 6701-6717 | `PutPlug / TakePlug / TogglePlug` |
| cuffs back / front / crossed / boxtied / yoke / armbinder, uncuff | K 3830, 7619-7651, A 6006-6074, 6587-6699, 8447-8670 | `ToggleCuffs / Uncuff` |
| SetBondageDeviceStatus (the sheet flags dialogue reads) | A 4687-4744 | `RefreshStatus`, called by Clothes' ApplyEquipmentEffects |
| release: ExitCuffed | A 1298 | `OnRelease`, called by Captivity::Release |

Shim natives taken: all of DOM_ZAZ / DOM_ZAD; DOM_Interactor DoEquipGag / DoRemoveGag / UnEquipGag; DOM_Keys DOMDoGag,
DOMDoPlug, DOMDoEquipPlug, DOMDoRemovePlug, DOMDoEquipBlindfold, DOMDoRemoveBlindfold, DOMDoWearCuffs, DOMDoUnCuff;
DOM_Actor EnterGagged, ExitGagged, EquipGag, RemoveGag, EnterBlindfolded, ExitBlindfolded, EquipBlindfold,
RemoveBlindfold, EnterPlugged, ExitPlugged, EnterCuffed, ExitCuffed, HasCuffs, IsCuffed, EquipCuffs, RemoveCuffs and
the get/set of has_* (20 flags) and is_bounded.

Soft dependencies (each may be missing): ZaZAnimationPack.esm, Devious Devices - Assets/Integration.esm,
dse-buttplug.esp, Leash.esm, PAH_HomeSweetHome.esp, PAH_AndYouGetASlave.esp, paradise_halls.esm, SBC (keyword
"SBCK0977"), Defeat (keywords), Display Model (keyword), _GSPoses.esp, Dawnguard.esm.

## 3. DOM_PAH (143) - `src\Pah.*`

| DoM | Lines | Native |
|---|---|---|
| Initialize, EnsurePAHStarted, DOM_HasPAH, DOMPAH.esp stage 10 | P 129-307 | Install (FormIDs) + OnGame (PAHCore properties, global, stage) |
| has / is / worn / keyword tests, factions copy DoM <-> PAH, Get*FromFaction, has*Training | P 309-1036 | factions, live for PAH's, Registry for DoM's |
| messages: behaviour, feelings, mood | P 1038-1101, 1236-1266 | native texts |
| capture flags, clear factions, training factions | P 1103-1124, 1402-1463 | native |
| leash point, summon, release slave, slave count, actor data | P 1126-1234, 1386-1400, 366-386 | PAHCore by name (summon / release / leash point / NpcEval) |
| transfer PAH <-> DoM, MoveActorTo*, TrainingMessage, MoodInfo, InfoTrainingAdjust, menus, group orders | P 1333-1382, 1465-1700, 1994-2975 | not ported (need PAH slave objects): logged when PAH is loaded, no-ops without it (as DoM) |
| PAHSlave Train* | P 1800-1990 | on the alias's own properties (Vm property access) |
| Write/Read config, WriteSaveFaction | P 1268-1331 | JsonUtil by name |

## 4. DOM_API (76) and DOM_SendEvt (35) - `src\Api.*`

DOM_API keeps every name and signature (API 146-926): traits through Personality (and Mind for a captive), mood and
training through Mind, price through the diary text module, wheel helpers through UIExtensions' UIWheelMenu quest,
notifications through the message-level settings. The global switches are DOM_SendEvt's own auto properties, the per
actor switches DOM_Actor's (both saved with the game). Events:

| Event name | Arguments after the sender | Sent from |
|---|---|---|
| `DOMOn<order>` (global, switch by signature) | as the signature | DOM_SendEvt.SendDOMExternalEvent*, every DOM_Actor.SendExternalEvent* |
| `DOMOn<event><formid>` (per actor) | as the signature | DOM_SendEvt.SendActorExternalEvent*, DOM_Actor.SendExternalEvent* when the actor's switch is on |
| `DOMOnEvent<order><formid>` | order, type, flag / amount, reason, type | SendDOMOrder / SendDOMEvent (MCM switches sendDOMOrders / sendDOMEvents) |
| `DOMOnCaptured` (SSB) | mood, is player slave | Captivity's first words to a new slave (A 1502) |
| `DOMOnReleased` (SSB) | mood, obedient | Captivity::Release (A 1314-1336) |
| `DOMOnBehaviourChange` (SS) | behaviour | Captivity::SetBehaviour (A 18224) |

Mood, training, orgasm, sex, punishment, praise and diary events stay with the mind's code (DOM_Mind / DOM_Actor
callers): `Api::ActorEvent` is the call for them.

## 5. DOM_Util (69), DOM_EquipUtil (43), DOM_Equip (87) - `src\Util.*`, `src\Items.h`, `src\Clothes.cpp`

DOM_Util: factions (content factions through the Registry, others live), texts, tags, location, weather, facing and
placing, random numbers, GS pose tables (GetTestPose generated into `src\UtilTestPoses.inl`). Five functions stay with
Personality.cpp (GetLocalFormID, ConvertIDToHex, FacetToModifier, ModifierToFacet, IsSmallKink), three with Diary.cpp
(FindSplitPoint, SendMessage, SendMessage2). DOM_EquipUtil: Items.h (moved out of Clothes.cpp unchanged) plus Util.cpp.
DOM_Equip: the clothing orders were Clothes.cpp already; the remaining library natives are registered there
(`DefineLibrary`), with the owner's rule applied to every equip, gift, clone and restore.
