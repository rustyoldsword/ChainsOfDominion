# Contract: the leftovers of Diary of Mine 8.5.6f (Chains of Dominion)

Scope: every native that `tools\unhandled.py` listed as unhandled for DOM_Actor, DOM_Interactor, DOM_Animator,
DOM_Diary, DOM_Generator, DOM_MCM, DOM_MessageWidget, DOM_SlaverManager, DOM_BurlapSack, DOM_Mind and the fragment
scripts with natives (DOMFarmHand*, DOMBookNecromancersOath, DOMDrelaScript, DOMQuestNote1/2, DOMLeashPointScript,
DOMMagicLeash*, SBCDOMEnslave) - 1078 natives. Not in scope: DOM_Core, DOM_Keys, DOM_SlaveManager, DOM_PlayerAlias
(another port), the player-as-slave journal (owner's decision).

Source: `mods\PAH Diary Of Mine\Scripts\Source` (8.5.6f). Line references: A = DOM_Actor, I = DOM_Interactor,
AN = DOM_Animator, D = DOM_Diary, G = DOM_Generator, MCM = DOM_MCM, W = DOM_MessageWidget, SM = DOM_SlaverManager,
B = DOM_BurlapSack, K = DOM_Keys, C = DOM_Core.

## 1. Who can reach a native (the rule for "port", "route", "quiet")

Every DoM core script is a shim of natives, so a native runs only when (a) a pass-through fragment script calls it,
(b) the engine sends an event to a script with natives (OnRead, OnDeath, OnEffectStart, OnContainerChanged, OnLoad,
dialogue Fragment_N), (c) native C++ asks for it (the order bus, the mind's `aa_*` hooks, the slave panel, the
other port's DOM_Keys / DOM_Core code through the C++ APIs below), or (d) another mod calls it by name. Measured
(scratch tools, by name over the 451 fragment sources and every enabled mod's .pex): 14 DOM_Actor natives and a
handful of the others are named by fragments; no enabled mod outside the DoM family references the core scripts.

- **Port** (real code): what (a)-(c) reach - drinks, the burlap sack, the leash point and the Leash Framework leash,
  friends / old friends / rivals / witnesses, the skin marks, the magic effects' Alter_*, the stranger answers and
  obedience of DOM_Interactor, the slaver roster, the fragments, the widget, the generator's names / prices / facets.
- **Route**: an entry point whose work an earlier block already does under its own name (Clothes, Devices, Sex,
  Bathing, Captivity, Animator, ActorAlias states) gets a handler that calls that code.
- **Quiet** (`Shim::Quiet`, with the reason next to it): internals whose only callers were DoM's own core scripts
  (now native) - their work is done by the native code named in the comment. Nothing can call them.
- **Left unhandled**: DoM features this port does not have (section 9). They answer the type's default and are
  counted in `ChainsOfDominion_unported.json`, so a call in game shows up.

## 2. Drinks (A 9011-9420, 17683-17860; I 806, 3057; A 4948)

`Drinks::Interact(target, abuser, type)` = I 3057 Interact_Drink. Captive: "alcohol" = OrderDrink (gift menu of
`DOM_Core.AlcoholicDrinksExtendedList`, the given item is drunk by Clothes' OnItemAdded through `Drinks::OnGift`),
"love" / "lust" / "lash" / "mind" = Drink*Potion, "narcotic" = GetANarcotic + DrinkNarcoticPotion, "" = OrderDrinkThis
with None (the best potion she or the abuser carries, A 9125 order). An NPC: the I 3057 branch on its faction ranks.
Rules kept: the potion is taken from the abuser when she has none (GetObjectFrom), equipping a potion drinks it, the
paired JSON scene (`DOMDrink*`) when `dualAnimToggle` and she is not devoted, else her pose and a cough by facets,
DrinkAlcohol's four outcomes (cough / barely / struggles / full bottle) by toughness / wilfulness and the alcohol level,
`IngestAlcohol(amount * GetAlcoholModifier)`, `IngestNarcotic`, the drunk idles (`DOM_Core.IdleDrunkStart/Stop`).

## 3. The burlap sack (B 1-51, K 11067-11290, A 3053-3075, A 18747 wait_in_bag)

`Sack::PutIn(target, carrier, inPlace, alert)`: NPC or creature, not a child, not mounted; a captive must be able to
animate and not be in training; a free NPC may be rescued by a witness (K 10268, `AlarmToggleWitness3`). A sack is
placed (`DOM_Core.DOMBurlapSack`), named "Sack with <name>", the victim's behaviour is stored (restrained_in_furniture
-> tied), the captive enters wait_in_bag (or a free NPC gets `DOMActionInContainer` 1 and `DOMNbBondage` +1), the
victim goes to `DOMTonyMarker`; not in place: the sack goes into the carrier's inventory. `Sack::TakeOut`: tied
victims stay tied and gagged, others get their behaviour back; out next to the sack (or the carrier), visible again,
the sack is deleted 2 s later; a free NPC may call for help (`AlarmToggleAbduction2`). DOM_BurlapSack's natives keep
victim / behaviour / container per sack reference (co-save 'REST'); OnContainerChanged puts the sack armour on its
carrier. The perk `DOMBurlapSackPerk` is given by `HasBurlapSackPerk` (C 2700).

## 4. The leashes (A 6431-6535, 17865-17910; DOMMagicLeash*, DOMLeashPointScript)

Leash point per slave (saved). DOMMagicLeashToEffect / ...Explosion pick the nearest `DOMLeashPoint` within 300 or
clear the slave's point; DOMMagicLeashEffect keeps the slave within 300 of her point (every 0.5 s; out of range:
the leash sound / field explosion, stagger when the point is behind her, else a push back, then wait at the point;
3 s refire). DOMLeashPointScript removes an unused point 0.5 s after load. Leash Framework (`Leash.esm` / `.esp`):
EnterLeashed (the leash collar `DOMLeashNeckChain`, ApplyLeash, `DOMIsLeashed`, follow), ExitLeashed, ExitLeasher,
CheckLeashed - Papyrus calls by name only when the plugin is loaded.

## 5. Friends, old friends, rivals, witnesses (A 9818-10985, 14537-14575; C TrainWitnesses)

`Friends::TrainFriends(slave, reason, type, amount)` = the mind's `aa_TrainFriends`: every attentive captive within
2000 (any captive for a public humiliation or a sacrifice) learns as a witness (TrainWitness: rival topic + respect
for a rival, else TrainForReason and a fearful / sad / angry mood by MOD_*); friends within 3000 learn by the
friendship strength (TrainForFriend), x4 for a public humiliation. `Friends::OnFriendGone` runs before ActorExtras
forgets a gone captive: each friend reacts (FriendIsDead - a sacrifice is honoured / angers / crushes; FriendIsFreed),
keeps an old friendship (16 slots, saved), and the old friend becomes a friend again when she is a captive again
(CheckOldFriendship). Rivals: SetMyRival / SetMeRival / ClearRivals / CheckRivals, IncrementFling / Chat / Rape.

## 6. Skin marks (A 15312-16640)

Through DoM's own SlaveTats pack (`DoM.json`: DoMSlap, DoMChoke, DoMBlush, DoMDrool) with
`SlaveTats.simple_add_tattoo` / `simple_remove_tattoo`: slapped face (level = hits / 24 + 1, 5 levels, 64 updates per
fade step), spanked ass / slapped breasts (a quarter more alpha per hit), choke (4 levels by sex), blush and drool
(by blushF/MToggle, playerApplyBlush / Drool). Applied after a punishment by its type's tattoo (Interactions.cpp) and
by the mind's blush / drool hooks. IsShamed (A 4660): naked, shame clothes, lingerie or bound.

## 7. The rest of DOM_Actor, DOM_Interactor, DOM_Animator, DOM_Generator, DOM_Diary

Routes to Clothes (EquipInventory*, the Set*Status setters -> `Clothes::RefreshStatus`, has_heels / lingerie /
shame clothes), Devices (plugs, cuffs, Anim_BoundStart*), Captivity (furniture orders, ExitTieUpSoft), Animator (the
abduction, undress and drink scenes), Bathing (OnOrderBathing, dirt, wetness), the masturbate state (MasturbateHarder
ported). The order bus gets the 47 orders DoM's DoOrder had that the earlier blocks did not serve. DOM_Animator: the
furniture description lists (DOM_Keys' pose wheels), knockout / post-rape lists, GetPoseFromArray, the free camera.
DOM_Generator: the Descriptions.json name tables and colours, getActorPrice / getActorFullPrice, WillObey of an NPC,
GetModifiers / GetInverseModifiers, the training / counter faction views, wealth, Alter_Lust / Pain / Persona /
Virginity and EraseMemoryActor of an NPC. DOM_Diary: the GetOwner* words (the diary's own owner helpers).

## 8. MCM, widget, slavers, fragments

- DOM_MCM: no MCM (every setting is in the SKSE Menu Framework page). Version string, PlayerAddItemOnce, the
  distance / direction strings; the SkyUI events and page builders are quiet (DOM_MCM is no SKI_ConfigBase here).
- DOM_MessageWidget: HUD lines; the look properties are kept per widget, the SkyUI events are quiet.
- DOM_SlaverManager: the roster is the slaver aliases of DOM01 (`actorAliases` / `targetAliases`); Recruit (DoM's
  refusals, same NPC - never a clone), AddActor (a captive is freed first), ReleaseActor, the index / alias getters.
  The recruit perk by `HasRecruitPerk`. A recruited slaver is a DoM actor (registry `kSlaver`, mind with is_slaver,
  alias state): every thug line reaches it through the DOM_Actor natives as for a slave slot (19.12).
- DOMFarmHand* (DOMFarmhands.esp, Creation Club farm): on duty work / overseer, trainer links, the farm manager's
  Hire / Dismiss by name. SBCDOMEnslave (DOMSBC.esp): a filled black soul gem, SBC follow off, Captivity enslaves.
- DOMQuestNote1 / 2 (stage 20 / 30), DOMBookNecromancersOath (factions or the read flag cleared), DOMDrelaScript
  (the noise, Kimli's call for help), DOM_Mind's OnEndPunishment / OnEndSex / OnExperiencePain / OnToldOff.

## 9. Not ported here (stay unhandled)

The inspection / grab (A / I Interact_Grab and its Check* / Receive* / WillReceive* / GetAnim*), the bathers
(Interact_BathActor / BathClient / ShowerHose and their checks), the sex and orgy training of slavers (Enter*Training,
EnterFetch*, GetNextTrainee*, GetSupplementaryTrainee*, MasturbateOrRestrainTrainees), the training of free NPCs
(G TrainActorNPC and its D* terms, TrainMasters, TrainActor*OnHit, Alter_Training, SetNPCDefault*), G
IsWillingToHaveSexWith, the personality files (ReadActorJSON / WriteActorJSON / ReadJSON / WriteJSON, Restore_Persona /
Zombie_Persona of an NPC, GetJournal1 / 2), G SetMemories, I DressUpNPC / UnDressNPC, A hsh_home_cell, D
NotifyFriendship.

## 10. State and threads

Co-save record 'REST' v1 (new): sacks, old friends, marks, leash points; a save without it loads with them empty; an
unknown version is skipped. Everything runs on the main thread; DoM's `Utility.Wait` steps go through
`Rest::After` (run from the 100 ms ticker, nothing re-queues an SKSE task). Papyrus calls of other mods (SlaveTats,
LeashFramework, MiscUtil, the farm manager, SBC, VampireFeedProxy) are dispatched by name and only reach a mod that
is there. No actor base is written.
