# Port notes: the leftovers (DOM_Actor, DOM_Interactor, DOM_Animator, DOM_Diary, DOM_Generator, DOM_MCM, DOM_MessageWidget, DOM_SlaverManager, DOM_BurlapSack, DOM_Mind, fragment scripts)

Contract: `docs-rest-contract.md` (copy root). Build of this copy: DLL MD5 C99A456C069BA8AD81ABFAB05FECFE9E
(6 068 736 bytes), no errors, no warnings in project files; no private strings in the DLL. `check_handlers`: 4084 handlers, 0 misses, 0 handled
twice. `gen_mind_shims.py` still reproduces `MindShims.cpp` byte for byte. Nothing was run in game.

## Unhandled natives, before -> after (tools\unhandled.py)

| Script | before | after | left (why) |
|---|---|---|---|
| DOM_Actor | 473 | 38 | grab / inspection, bathers, slaver sex / orgy training, hsh_home_cell |
| DOM_Interactor | 95 | 35 | grab / inspection, bathers, DressUpNPC / UnDressNPC |
| DOM_Animator | 58 | 0 | |
| DOM_Diary | 112 | 1 | NotifyFriendship |
| DOM_Generator | 141 | 32 | NPC training (TrainActorNPC + D* terms, TrainMasters, *OnHit, Alter_Training, SetNPCDefault*), IsWillingToHaveSexWith, personality files, SetMemories, GetJournal1/2 |
| DOM_MCM | 83 | 0 | |
| DOM_MessageWidget | 37 | 0 | |
| DOM_SlaverManager | 25 | 0 | |
| DOM_BurlapSack | 6 | 0 | |
| DOM_Mind | 6 | 0 | |
| DOMFarmHand* (6 scripts) | 14 | 0 | |
| DOMLeashPointScript / DOMMagicLeash* (4) | 20 | 0 | |
| DOMBookNecromancersOath, DOMDrelaScript, DOMQuestNote1/2, SBCDOMEnslave | 8 | 0 | |
| **scope** | **1078** | **106** | |
| whole table | 1801 | 829 | out of scope: DOM_Core 383, DOM_Keys 255, DOM_PlayerAlias 53, DOM_SlaveManager 32 |

Of the 972 handled: 526 with code (port or route), 446 `Shim::Quiet` - internals whose only callers were DoM's own
core scripts (now native); each Quiet group names where the work is done.

How reachability was measured (scratch scripts, not kept): every unhandled native of the scope searched by name in the
451 fragment sources (`passthrough.json`), in DOM_Keys / DOM_Core / DOM_SlaveManager / DOM_PlayerAlias (the other
port's callers), and every mod's `.pex` outside the DoM family (none references a core script).

## Files

New (all mine, no merge conflict): `src\Rest.h` (public API), `src\RestInternal.h`, `src\RestCore.cpp` (frame, delayed
steps, co-save 'REST' v1), `src\ActorDrinks.cpp`, `src\ActorSack.cpp`, `src\ActorLeash.cpp`, `src\ActorFriends.cpp`,
`src\ActorMarks.cpp`, `src\ActorRoutes.cpp`, `src\RestInteractor.cpp`, `src\RestAnimator.cpp`, `src\RestGenerator.cpp`,
`src\RestDiary.cpp`, `src\RestWidget.cpp` (widget + MCM), `src\RestSlavers.cpp`, `src\RestFragments.cpp`,
`docs-rest-contract.md`, this file.

Shared files touched (each change is small; merge by hand):
- `src\main.cpp`: `#include "Rest.h"`; `Rest::Define()` after `Bathing::Define()`; `Rest::Install()` after
  `PanelModule::Install()`; `Rest::OnGame()` after `PanelModule::OnGame()`; `Rest::Tick()` after `PanelModule::Tick()`;
  `Rest::Save` / `Revert` next to ActorAlias'; `'REST'` branch in the load loop.
- `src\ActorExtras.cpp`: `#include "Rest.h"`; new `FriendshipOf` / `MakeFriends` / `Unfriend` (wrappers of the anonymous
  helpers); `ClearFriends` first calls `Friends::OnFriendGone(a_actor, -1)`; `Order()` gets one more branch before
  "not native": `else if (RestOrder(...)) {}`.
- `src\ActorInternal.h`: declarations of the above, of `RestOrder` and of the ActorBehaviours exports.
- `src\ActorBehaviours.cpp`: at the end, exports `TrainerOf`, `Untrain`, `SecureTraineesOf`, `PoseTraineesOf`,
  `OnDutyOrder` (wrappers of its anonymous functions).
- `src\Clothes.cpp` / `.h`: `#include "Rest.h"`; `OnAdded` asks `Drinks::OnGift` first (A 4948 gift branch); at the end
  `RefreshStatus`, `WearsShameClothes`, `WearsLingerie`, `WearsHeels`.
- `src\Captivity.cpp`: `#include "Rest.h"`; the DOM_Actor handlers EnterFollowPlayer / EnterFollow / EnterWait /
  EnterWaitSandbox serve a captive or a recruited slaver (`Registry::kSlaver`) through `SetBehaviour`;
  ReleaseOrDelete on a slaver slot is `Slavers::Dismiss` (19.12: `Slavers::Order` is gone).
- `src\Util.cpp` / `.h`: `FormAlcoholLevel` (wrapper of the anonymous `AlcoholLevel`).
- `src\Personality.cpp` / `.h`: `RaceStringOf`, `IsYoungAdultActor`, `IsElderActor`, `IsChildActor` (wrappers).
- `src\Sex.cpp` / `.h`: `StartPlain` (StartScene for two actors without a mind).
- `src\Bathing.cpp` / `.h`: `Wetness`, `SetWet` (wrappers).
- `src\Interactions.cpp`: `#include "Rest.h"`; after a punishment's animation `Marks::Apply(akRef, tat)`; `aa_TrainFriends`
  -> `Friends::TrainFriends`; `aa_Anim_GetPlayerHug` -> `Rest::Hug`.
- `src\MindSex.cpp`: `#include "Rest.h"`; `aa_TryApply/RemoveBlush/Drool` -> `Marks`.
- `src\Mind.cpp`: `#include "Rest.h"`; `aa_is_shamed` -> `Marks::IsShamed`.
- `src\MindCore.cpp`: `#include "Rest.h"`; `ChooseDrunkIdle` (M 575: Wait(5 * MOD_Prudence), Anim_DrunkReset).
- `src\legacy\Actions.cpp`: includes; routes `DOMDoAbuseMenu 1` (upkeep: 0 bathing, 5 drink), `DOMDoPutInBag`, `KO 2`
  (sack), `KO 3` (hire); the old "2 sack and 3 hire have no native code yet" comment shortened.
- `tools\check_handlers.py` (`handler_sites`, used by `unhandled.py` too): the `for (const char* name : {...})` pattern
  accepts any loop variable; new patterns: such a loop through a one-letter wrapper, a quiet-list lambda `Q({ ... })`,
  loops over `std::pair` / `std::tuple` lists. Without them most of the new registrations were invisible to both tools
  (and to the "handled twice" test). Re-running the tools on the main tree after the merge may show a few more
  handlers of the earlier blocks that were registered in such loops before.

Note for the merge: the main tree's `check_handlers` counts 3853 handlers with the old tool, this copy 3546 with the
old tool before the tool change - the main tree moved on after the copy was made.

## For the DOM_Keys / DOM_Core / DOM_SlaveManager / DOM_PlayerAlias port (use these, do not port them again)

| DoM function there | C++ here |
|---|---|
| K DOMDoDrink(t, type) | `Drinks::Interact(t, player, type)` ("alcohol", "love", "lust", "lash", "mind", "narcotic"; "" = best potion) |
| C FindAlcoholInInventory / GetFormAlcoholLevel / IsANarcotic | `Drinks::AlcoholLevel`, `Drinks::IsNarcotic` |
| K DOMDoPutInBag / DOMDoPutInBagActor(t, carrier, alert) / DOMDoPutInBagInPlace | `Sack::PutIn(t, carrier, inPlace, alert)` |
| K DOMDoTakeOutOfBag(carrier, sack, tieup, anim) / DOMPickUpBag / DOMDoSackMenu | `Sack::TakeOut`, `Sack::PickUp`, `Sack::VictimOf`, `Sack::IsSack` |
| K DOMDoLeash / DOMDoUnleash / DOMDoAttachLeash | `Leash::Attach(slave, holder)`, `Leash::Detach(slave)` |
| C IsLeashPointInUse / ClearLeashPoint / LeashPointInUse / clearing_leash_point | `Leash::PointOf`, `Leash::SetPoint` (the spell now toggles; the flag is gone) |
| C TrainWitnesses | inside `Friends::TrainFriends` (do not train witnesses a second time) |
| C reads of friendArray / GetBestFriend / GetFriendType | `Friends::FriendsOf`, `Friends::BestFriend`, `Friends::FriendType` |
| C Recruit / AddActor / slaver GetActor | `Slavers::Recruit`, `Slavers::Add`, `Slavers::Release`, `Slavers::IsSlaver`, `Slavers::All` |
| C SendNotification* to the widget | `Widget::Show(text, player)` |
| C RegisterPerks (sack, recruit) | given by `Rest::OnGame` (HasBurlapSackPerk, HasRecruitPerk) - give only wake-up / abduction there |
| K DOMDoMasturbate while masturbating | the DOM_Actor native MasturbateHarder (ActorRoutes.cpp) |
| K DOMDoNPCSlaveMenu (G IsWillingToHaveSexWith) | not ported |

## What is ported (DoM lines)

- **Drinks** (A 9011-9420, 17683-17860, 4948; I 806, 3057): see the contract section 2. Log: `drinks: <name> <id> drank
  <item> (level x, amount y)`, `drinks: <name> <id> drank the <type> potion`, `drinks: ... (not a captive) drank ...`.
- **Burlap sack** (B 1-51, K 11067-11290, A 3053-3075): contract section 3. Log: `sack: <name> <id> put in sack <ref>
  carried|in place (behaviour kept: '<b>')`, `sack: <name> <id> taken out of sack <ref>`, `player: perk DOMBurlapSackPerk added`.
- **Leashes** (A 6431-6535, 17865-17910, DOMMagicLeash*, DOMLeashPointScript): section 4. Log: `leash: <name> <id> leash
  point <ref>|none within 300`, `leash: ... leash point cleared`, `leash: ... leashed (Leash Framework)`.
- **Friends / old friends / rivals / witnesses** (A 9818-10985, 14537-14575, C TrainWitnesses): section 5. Log:
  `friends: <name> <id> learns that <other> (<rel>) died|was freed`.
- **Skin marks** (A 15312-16640): section 6. Log: `marks: <name> <id> <kind>`.
- **DOM_Actor routes** (A 2204-2310, 2560-3710, 5233-5770, 5884-6010, 6898, 7745-7800, 8352-8670, 9001, 11036-11950,
  12989, 13625, 14329, 15516-15680, 17599-17680): section 7.
- **DOM_Interactor** (I 177-240, 432-500, 563, 640-705, 829-960, 1001-1150, 1327, 1894, 2342-2392, 3226, 3283).
- **DOM_Animator** (AN 1062-1300, the JSON readers, 2200 free camera).
- **DOM_Generator** (G 3981-4300, 4861, 5089-5198, 6504-7032, 7378-7447, 7863-7895, 8038-8075, 8371-8470,
  8914-9266).
- **DOM_Diary** (D 3864-4001 GetOwner*).
- **DOM_MCM** (MCM 1819, 3124-3180, 6981), **DOM_MessageWidget** (W 15-351), **DOM_SlaverManager** (SM 23-520),
  fragments: section 8. Log: `slavers: N slaver slot(s) in <quest>`, `slavers: <name> <id> recruited into slaver slot N
  (follows the player)`, `slavers: ... released from slaver slot N`, `rest: <quest> stage 20 (note read)`, `rest: the
  player took the Necromancer's oath`, `rest: memory of <name> <id> erased`.
- Start: `rest: drinks, burlap sack, leash point, friends / witnesses, skin marks, slavers, MCM / widget natives ready
  (sack found|MISSING, leash point found|missing)`.

## DoM bugs fixed (each commented "DoM bug, fixed" at the line)

1. A 9381-9386 OwnerDropAndDeleteObject unequipped the bottle from the slave while the trainer held it, and read a trainer
   that may be None.
2. A 9262-9270 OrderDrinkFormNoAnim drank first and only then said "alcohol free beverage".
3. A 9145 GetAPotion moved a potion from the owner before the love-interest test failed (an unused potion stayed with her).
4. DOMMagicLeashToEffect 31 / DOM_Core 10600: `clearing_leash_point = true` every time, nothing set it back - the spell
   could only clear; the leash point was set by nothing. The spell now toggles.
5. A 10022 / 10026 ClearRivals: `myRival == None` / `meRival == None` compared instead of assigning.
6. A 9922-9931 TrainFriends: `do_train` left unset for a devoted friend who is a slave while the victim is not devoted -
   a devoted friend never reacted.
7. A 15985 TryUpdateSpank set the spank mark's alpha from the breast slap's alpha.
8. G 4868 GetFacetValueByIndex: the inverse branch read index `-ifacet + 1` instead of `-ifacet - 1`.
9. G 8063 WillObey (NPC): the training rank 0..100 went into `(1 - training)` - the answer was always false for any
   trained NPC.
10. G 8441-8452 getActorFullPrice applied the vampire and elder factors a second time (GetRaceSexMultiplier has them).
11. G 7887 GetInverseModifiers returned the mind's HEXACO_Facets (not the inverse ones) for a captive.
12. I 947 AnswerWhatToSex: `rel > 4` can never be true, and the second facet (0..1) was compared with RandomFloat() * 100.
13. I 1031-1043 MoodReactionFactor: training ranks (0..100) passed to GetReactionChance as 0..1 values.
14. I 1101 WillObey (NPC): the same `-ifacet + 1` index.
15. SBC 33 (SBCDOMEnslave): `GetItemCount(DA01SoulGemBlackStar) >= 0` is always true - the Black Star test (it spawns a
    bandit and traps its soul) ran for every player.
16. MCM 3128 getAnglePlayer: `angle = 360.0 - angle` (gave 460 for -100: "north" instead of west).

## Deviations

- Paired drink scenes: Animator plays a key's scenes from the first (DoM played scene 1 when forced, 2.. when devoted).
- Slap level 3 is always "2" + "3" (DoM kept whatever first mark the cheek had, so fading down from 4 showed "4" + "3").
- The marks are applied by name from DoM's SlaveTats pack, not from hand-built JContainers maps (same textures).
- The sack: the stored behaviour is restored through the matching order (follow / wait / sandbox / tie up); the states
  that need a place (pose, work, jail) come back as wait.
- WillObey of an NPC / GetTrainingByIndex read the training faction only (the actor's JSON values were read into the
  factions at capture); GetWealthFromJSON answers -1 (8.5.6f's files carry no wealth level).
- The slaver roster has no script arrays: it is read from the aliases each time. Since 19.12 a recruited slaver is a
  DoM actor like a captive (header of `RestSlavers.cpp`): registry flag `kSlaver` with its slot / target alias, a
  mind (`Mind::OnRecruited`, is_slaver, saved in 'MIND'), the alias state and the behaviour setter (follow, wait,
  sandbox, guard, camp / travel, punish and sex-train its trainees, the order bus), and its exits (dismiss, release,
  death, emptied slot, older saves adopted at load). The slaver slots use the same package template as the slave
  slots (DOM1ActorAliasPackage001 -> DOM0ActorAliasPackageTemplate).
- A slaver has no bundle here: DOMThugOpenBundle / the bundle key open its inventory (DoM: a bundle of its own).
- A slaver dismissed in dialogue (A 1296 ReleaseOrDelete, is_freed = true by default) is not marked a freed slave
  (DoM wrote DOMHistoryFaction 2 / DOMActorFamilyHistory 5): it keeps the slaver's 3 / 4 (M 1266).
- SBCDOMEnslave: only a filled black soul gem pays (the Black Star route is not used).
- DOM_MessageWidget: one HUD line per message; font / colour / size / position are kept but not drawn.
- DOM_MCM: no MCM; the settings file import / export and the debug buttons (ResetAllDiaries, GetSlaverEquipment ...) have
  no counterpart (the SKSE Menu Framework page writes Settings.user.json). The slaver kit of GetSlaverEquipment (summon /
  info / hose spells, bow, sword, staff, potions) is therefore not handed out - the leash spells too.
- DOM_Interactor.Interact_Sex between two NPCs without a mind: `Sex::StartPlain` (DoM's StartSexlabWithArrays with no
  DOM_Actor), DoM's undress of the NPC first (UnDressNPC) is not ported (the frameworks strip).
- MasturbateHarder starts the masturbate state in the kneeling band when she is not masturbating yet.

## Found in other blocks, not changed here (for audit\BACKLOG.md)

- `src\Clothes.cpp` HasJewelry (E 2546): sums the jewelry value and then `return false;` - DOMHasJewelry never gets a
  value from it.

## Risks for the first test

1. Punishments now leave SlaveTats marks and every punishment / scold trains the witnesses and friends nearby: more
   mood changes and HUD lines among captives. Without SlaveTats the mark calls do nothing (no error expected).
2. A sack dropped in the world is a non-persistent placed reference (as in DoM): if the cell resets it, the victim stays
   in DoM's hidden cell until the next load, where `OnGameSack` puts her next to the player (`sack: ... is gone with ...`).
3. Slavers (19.12): every thug order runs the DoM behaviour machine on the slaver (log `captivity: <name> <id> <old>
   -> <new> (<why>)`, `mind: <name> <id> has a slaver's mind`, `slavers: <name> <id> dismissed|released from slaver slot
   N`). Not seen in game yet: the slaver's mood swings and friendships now run (DOM_Mind / DOM_Actor gates as in DoM).
4. Papyrus calls by name to other mods were not run: SlaveTats.simple_add/remove_tattoo, LeashFramework.ApplyLeash /
   DisconnectLeash / UnleashAll / GetLeashHolder, MiscUtil.SetFreeCameraState, the farm manager's Hire / Dismiss, SBC,
   vampirefeedproxy.VampireFeed, Actor.ShowGiftMenu.
5. The panel and the knocked-out menu now offer "Put in bag", "Drink this", "Bathing", "sack" and "hire" (no longer grey).
6. Registration order: `Rest::Define` runs last. `check_handlers` (with the new patterns) finds no native handled twice,
   but a registration through a computed name it cannot read would still be replaced silently (Shim::On overwrites).
7. Co-save 'REST' v1 is new: an older build loading a newer save skips it (sacks, old friends, marks, leash points lost).
