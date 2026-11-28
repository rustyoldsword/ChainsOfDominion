# Diary of Mine 8.5.6f — capture / behaviour contract of the original Papyrus

Scope: what the ORIGINAL scripts do in the start-up, capture, behaviour, tie-up and release flows, written so
that the same engine-visible state can be produced from C++. Read-only analysis; nothing was changed.

Sources
- Papyrus: `mods\PAH Diary Of Mine\Scripts\Source\*.psc` (cited as `Script.Function:line`).
- Records: `DiaryOfMine.esm` through `inventory\esm-forms.json`, `esm-vmad.json`, `esm-conditions.json`,
  `esm-dialogue.json`, `condition-forms.json`.
- Three things the dumps do not contain were read straight from the ESM with `tools\esmlib.py` (read-only):
  quest alias definitions (flags, alias packages, override lists), the procedure tree of the package template,
  and the dialogue branch records (DLBR).
- JSON data: `SKSE\Plugins\StorageUtilData\Diary Of Mine\Animations.json`.

Notation
- Forms are `EditorID (xxxxxx)`; the six hex digits are the local FormID in `DiaryOfMine.esm`. Forms of other
  plugins are written `EditorID (Skyrim.esm|xxxxxx)`.
- "prop X -> Y" means the script property is called X but is bound to the form with EditorID Y.
- "soft" = only if the named optional mod is installed; the script keeps `None` otherwise and skips the call.
- Defaults are the property defaults in the script source. The MCM can change them; `Settings.json` is only
  loaded from an MCM button (`DOM_MCM.LoadSettings:6539`, caller at 5124), never at start-up.

Property-name trap (matters when reading the sources): `DOM01` and `DOM02` are not the same thing everywhere.

| In script | `DOM01` is | `DOM02` is |
|---|---|---|
| DOM_Core | DOM_SlaverManager (quest DOM01) | DOM_SlaveManager (quest DOM02Topic) |
| DOM_Keys, DOM_SendEvt | DOM_SlaverManager | DOM_SlaveManager |
| DOM_Actor, DOM_Mind, DOM_SlaveManager, TIF fragments | DOM_Core | (reached as `DOM01.DOM02`) |

---

## 1. Game start / load init

### 1.1 Quests

All DoM quests are Start Game Enabled (`esm-forms.json`, `start_game_enabled: true`). Priority and stage data
were read from the QUST `DNAM` / `INDX` subrecords.

| Quest | FormID | Flags | Priority | Quest scripts | Aliases |
|---|---|---|---|---|---|
| DOM01 | 000D61 | 0x11 | 93 | DOM_API, DOM_ZAZ, DOM_Equip, DOM_Core, DOM_ZAD, DOM_SlaverManager, DOM_PAH, DOM_SendEvt, DOM_MCM | 71 |
| DOM02Topic | 0ED87C | 0x11 | 92 | DOM_Generator, DOM_Sexlab, DOM_Dialogue, DOM_Keys, DOM_Animator, DOM_Interactor, DOM_Bathing, DOM_Ostim, DOM_SlaveManager | 267 |
| DOM04 | 98EAFB | 0x11 | 95 | DOM_Diary | 142 (diary text and book aliases, no scripts) |
| DOM03Quest | 35D5CB | 0x411 | 80 | QF_DOM03Quest_0835D5CB | 8 (Kimli side quest; alias `Drela` has DOMDrelaScript) |
| DOMMessageWidget0..19 | 033230, 1CF282..1CF28A, A9B1B2..A9B1BB | 0x111 | 0 | DOM_MessageWidget (SKI_WidgetBase) | 0 |

Flags as decoded with the xEdit table: 0x1 Start Game Enabled, 0x10 Starts Enabled, 0x100 Run Once, 0x400 Warn
on alias fill failure. DOM01, DOM02Topic and DOM04 each have stages 0 and 10 and objective 0; the scripts call
`SetObjectiveDisplayed(0)` (`DOM_Core.OnInit:1247`, `DOM_SlaveManager.Initialize:52`,
`DOM_SlaverManager.Initialize:40`).

### 1.2 Aliases of the two actor quests

Alias flags decoded with the xEdit table (0x02 Optional, 0x08 Allow Reuse in Quest, 0x10 Allow Dead, 0x40
Essential, 0x80 Allow Disabled, 0x100 Stores Text, 0x200 Allow Reserved, 0x400 Protected). Please confirm the
flag names once in xEdit; the raw values are exact.

**DOM01 (000D61), 71 aliases**

| Alias (id) | Count | Flags | Scripts | Alias data |
|---|---|---|---|---|
| PlayerAlias (1) | 1 | 0x0 | DOM_Actor, SKI_PlayerLoadGameAlias, DOM_PlayerAlias, DOM_Mind | Forced ref = player |
| EssentialRef (37) | 1 | 0x4A | none | Essential |
| fSlave (82), fFamily (83) | 2 | 0x14A | none | Essential, Stores Text |
| rSlave (19), rFamily (20) | 2 | 0x30A | none | used by DOM_SlaveManager as `slave_tmp` / `family_tmp` |
| thug001..thug032 | 32 | 0x40A | DOM_Actor, DOM_Mind | Protected; package `DOM1ActorAliasPackageNNN`; override lists, see 3.5 |
| thug_target001..032 | 32 | 0x9A | none | per-slaver target |
| players_target (84) | 1 | 0x9A | none | target alias of the player's DOM_Actor |

**DOM02Topic (0ED87C), 267 aliases**

| Alias (id) | Count | Flags | Scripts | Alias data |
|---|---|---|---|---|
| PlayerAlias (0) | 1 | 0x0 | none | Forced ref = player |
| PlayerCombatTarget (1) | 1 | 0x10A | none | |
| EssentialRef (136) | 1 | 0x14A | none | Essential |
| slave001..slave128 | 128 | 0x50A | DOM_Actor, DOM_Mind | Protected, Stores Text; package `DOM2ActorAliasPackageNNN`; override lists |
| slave_target001..128 | 128 | 0x9A | none | per-slave target (follow / travel / sit target) |
| slave_select000..007 | 8 | 0x19A | none | `DOM_Keys.SlaveSelectTarget` |

`DOM_SlaveManager.actorAliases` is slave001..slave128 in order, `targetAliases` is slave_target001..128 in the
same order (checked in `esm-vmad.json`); the slaver manager is the same with thug / thug_target. No alias has
alias factions, spells or keywords; every slave and thug alias has exactly one alias package.

### 1.3 Entry points and call order

First start
1. `DOM_Core.OnInit:1230` — `RegisterForMenu("RaceSex Menu")`, waits 1 s, waits while the RaceSex Menu is open,
   `SetObjectiveDisplayed(0)`, calls `OnPlayerLoadInit()`, `RegisterForSingleUpdate(1.0)`.
2. `DOM_PlayerAlias.OnInit:90` — `RegisterForMenu("RaceSex Menu")`.
3. `DOM_Core.OnMenuClose:1268` (RaceSex Menu closed) — `DOMPlayerAlias.UpdatePlayerIdentity()` (re-reads the
   player's name and sex).

Every load
1. `DOM_PlayerAlias.OnPlayerLoadGame:41` — `PreInitializePlayer()`, then `DOM_Core.OnPlayerLoadGame:1327`, which
   waits for the RaceSex Menu and calls `OnPlayerLoadInit()`.
2. `SKI_PlayerLoadGameAlias` on the same alias — `DOM_MCM.OnGameReload:1805` — `DOM_Core.OnGameReload:1302`. It
   calls `OnPlayerLoadInit()` only if step 1 never ran, then `DOM04.NotifyLoadGame()` and
   `RegisterForSingleUpdate(1.0)`.
3. `DOM_Core.OnUpdate:1559` only re-registers itself every `actorUpdateTimerGlobal` (1.0 s); it does no work.

`DOM_Core.OnPlayerLoadInit:1342` is the real initialiser. It is guarded by `on_player_loadgame` (re-entrancy
only) and runs these in order:

| # | Call | Engine-visible result |
|---|---|---|
| 1 | `DOMSendEvt.Initialize`, `DOMGenerator.Initialize` | none found |
| 2 | `DOMPlayerAlias.PreInitializePlayer:540` | removes player from DOMAnimatingFaction (2E1E79); wires script pointers |
| 3 | `SetJSON*` (5 calls) | reads PunishmentTypes / PraisingTypes / PunishmentReasons / PraisingReasons / KinkReasons JSON |
| 4 | `DOMPAH.Initialize`, `EnsurePAHStarted` | global DOM_HasPAH (BB1BAF); may wait up to 100 s for PAHE |
| 5 | `DOMAPI.Initialize`, `DOMDialogue.Initialize`, `DOMEquip.Initialize`, `DOMZaz.Initialize`, `DOMZad.Initialize` | soft-mod forms looked up with `GetFormFromFile` |
| 6 | `DOMSexlab.Initialize` | DOM_HasSexlab (EFF631) = 1 if `SexLab.esm` is loaded, else 0 |
| 7 | `DOMOstim.Initialize` | DOM_HasOstim (EFF630); DOM_UseOstim (2A836F) = 0 if `startSexlabPreferablyPlayer`, else 1; OStim events |
| 8 | `DOMBath.Initialize`, `DOM_Anim.Initialize:1051`, `DOMInteract.Initialize` | animator reads all pose arrays from Animations.json |
| 9 | `DOM_Core.Initialize:1676` | see 1.4 and 1.6; `InitMessageWidgets`, `UpdateAlcoholList`, `WriteSaveFactions` / `ReadSaveFactions` (SaveFactions.json), SlaveTats cache |
| 10 | `DOMPlayerAlias.Initialize:82` | `InitializePlayer:621` once per save, then `InitializeEvts:139` |
| 11 | `DOM04.Initialize` | moves the three "read" diary books to DOMJeremyMarker (ECCA5A) |
| 12 | `DOM02.Initialize(0)` (slave manager) | `UpdateActorArray(true)`: for every filled alias sets DOMActorIndexFaction (CE18EA) and DOMAliasIndexFaction (CE69EB) ranks, calls `RegisterModEvents` (or `ReCheck` if `StartupCheckActor`), `DOM04.CheckDiaryByIndex` |
| 13 | `SetFollowCounters:717` | DOM_FollowersMainGenderType (ED6DA6) = 1 if female followers >= male, else 0 |
| 14 | `DOM01.Initialize` (slaver manager) | same as 12 for thug aliases |
| 15 | `DOMKeys.Initialize:207` | key and mod-event registration, see 1.5 |
| 16 | add-on detection | DOM_HasAYGAS (1F1DD3), DOM_HasHSH (1F1DD2), DOM_HasLeash (27075D) set to 0 or 1 |
| 17 | `ReCheck:1535` | once per save (`recheck_is_done` is never reset): `ReCheck` of the player actor and both managers |
| 18 | `DisplayGameMessage:1287` | first start only: message box "DOM Initialization successful. ..." |

`InitializePlayer` runs the player through the same `AfterAssign(false,false,false)` as a slaver. Visible
results on the player: member of DOMActorFaction (58FC50) (`DOM_Actor.SetProperties:932` is outside the
`akRef != PlayerRef` guard), DOMActorGender (BACA34) rank, DOMHasPersonality (D5B117) and the trait / training
faction ranks, plus a message box "DOM Player <name> creation successful. ...".

### 1.4 What the player receives

`DOM_Core.RegisterSpells:2628`, `RegisterPerks:2694`, `CheckPlayersEquipment:3260`,
`DOM_PlayerAlias.RetrieveDiaries:773`. All toggles default to true.

| Kind | Property -> form | FormID | Toggle | Note |
|---|---|---|---|---|
| Spell | DOMAbductionSpell | ABE8EE | hasAbductionSpell | `AddSpell(x, false)` |
| Spell | DOMDiarySpell | DC0525 | hasDiarySpell | |
| Spell | DOMMenuSpell | 92E7D0 | hasMenuSpell | |
| Spell | DOMMenuPower | 93DAD8 | hasMenuPower | |
| Spell | DOMInfoSpell | BB1B47 | hasInfoSpell | added with the default "verbose" argument |
| Spell | DOMInfoPower | 93DAD7 | hasInfoPower | |
| Spell | DOMDiaryPower | 2AD48C | hasDiaryPower | |
| Perk | DOMWakeupPerk -> DOMInteractPerk | B14A55 | hasWakeUpPerk | perk script DOMInteractionPerk |
| Perk | DOMBurlapSackPerk | F50652 | hasBurlapSackPerk | perk script DOMBodyBagPerk |
| Perk | DOMEnslavePerk | 5D6A6A | hasAbductionPerk | perk script DOMAbductionPerk, see 2.1 |
| Perk | DOMRecruitPerk | CB90E7 | hasRecruitPerk | perk script DOMRecruitThugPerk |
| Weapon | DOMSlap | 404724 | hasSlapTool | one copy; removed if the toggle is off |
| Book ref | DiaryLedgerPlayer -> DoMDiaryRef | 9E4C33 | playerLedgerToggle | `SetAsMyDiary` adds the placed book reference to the player |
| Book ref | DiaryJournalPlayer -> DoMDiaryRefXXX | 1C44AB | playerJournalToggle | same; renamed "Diary of <player>" |

When a toggle is false the spell or perk is removed, and the book is moved to DOMJeremyMarker. DOMMoodInfoSpell
(AAA4BD) is never added; `DOM_PlayerAlias.OnSpellCast:58` only casts it.

### 1.5 Keys

`DOM_Keys.registerKeys:292` registers every key whose property is neither -1 nor 0. `OnKeyDown:464` ignores
input in menu mode, while text input is active and in the Crafting Menu. If `modifierKeyDefault` > 0, that key
or `modifierKey` must be held for any hotkey to work.

| Property | Default (DX scan code) | Plain press | With `modifierKey` held |
|---|---|---|---|
| modifierKey | 42 (Left Shift) | — | — |
| modifierKeyDefault | -1 | — | — |
| abductionKey | 35 (H) | `DOMActorAbduction(crosshair)` | `DOMDoFavor(crosshair)` |
| menu1Key | 21 (Y) | `DOMDoOrderMenu` | `DOMDoStatusMenu` |
| menu2Key | 22 (U) | `DOMDoAbuseMenu` | `DOMDoTrainingMenu` |
| menu7Key | 38 (L) | `DOMDoTrainerManagementMenu`, only if the crosshair actor is a slaver | `DOMDoTrainerAbuseMenu` |
| leashKey | 38 (L) | `DOMDoLeashMe` | `DOMDoUnLeashMe` |
| inventoryKey | 24 (O) | `DOMDoOpenInventory` | `DOMDoOpenInventoryBag` |
| fixmeKey | 37 (K) | `DOMDoFixMe` | `DOMDoAllowOrgasm` |
| all other key properties | -1 | unbound | |

menu7Key and leashKey share scan code 38; the `elseif` chain tests menu7Key first, so the leash branch runs only
when the crosshair actor is not a slaver. The abduction and favor keys are skipped while the player is in a
SexLab scene (`OnKeyDown:747`). The unbound keys (actionKey, diaryKey, menu0/3/4/5/6/8/9/10, bagIn/Out, traits,
feels, status, mood, move, invBag, praise, scold, punish, choke, attention, kneel, favor, ripoff, strip, come,
unLeash, freecam, testPose, follow, followAll) have handlers in the same function.

### 1.6 ModEvent registrations

| Registered by | Event name | Callback | Condition |
|---|---|---|---|
| `DOM_Keys.Initialize:216` | `DOM_TieupAnimation` | OnTieupAnimation | always |
| `DOM_Keys.Initialize:218` | `DOM_UntieAnimation` | OnUntieAnimation | always |
| `DOM_Core.RegisterForLeashEvents:11004` | `LeashFramework_OnActorPulled`, `LeashFramework_OnActorRagdollPulled` | OnLeashPulled, OnLeashRagdollPulled | DOM_HasLeash != 0 |
| `DOM_Sexlab` (lines 128-133) | `HookAnimationEnd_PostRape`, `HookAnimationEnd_PostFornicate` | PostRape, PostFornicate | SexLab |
| `DOM_Ostim.RegisterOStimEvents:185` | `ostim_start`, `ostim_orgasm`, `ostim_end`, `ostim_thread_end`, `ostim_scenechanged` (three spellings), `ostim_actor_orgasm`, `ostim_event` | OnSceneStart ... | OStim.esp |
| `DOM_PlayerAlias.InitializeEvts:139` | six `SSLV ...` events, fifteen `SLTR...` events | OnSimpleSlavery*, OnSubmissiveLola* | SimpleSlavery.esp / submissivelola_est.esp |
| `DOM_Actor.RegisterForWhistleEvents:2052` (per actor) | `DOM<formid>_Whistle_follow`, `DOM<formid>_Whistle_wait` | DOMWhistle | every assigned actor |
| `DOM_Mind.RegisterForSexEvents:10023` (per actor) | `DOM<hexid>_Added` | handleSexEvent | also calls `DOMSexlab.TrackActor(akRef, "DOM"+hexid)` |
| `DOM_Actor.RegisterForDOMEvent:2189` (transient) | `DOMOnEvent<order><formid>` | `OnOrder<order>` | one-shot internal orders (Animate, AnimateAbductionBack/Front/Floor, TieUp, EquipInventory...) |
| `DOM_SendEvt.SendBootstrapEvents:29` | `DOMBootstrap` | OnBootstrap on every actor and mind | no caller found in the DoM sources |

Outgoing "external" events (`DOMOn<name>` and `DOMOn<name><formid>`) are sent only when the
`sendDOMExternalEventToggle*` properties are on; all four default to false.

### 1.7 Globals written at start-up

DOM_HasSexlab (EFF631), DOM_HasOstim (EFF630), DOM_UseOstim (2A836F), DOM_HasPAH (BB1BAF), DOM_HasAYGAS (1F1DD3),
DOM_HasHSH (1F1DD2), DOM_HasLeash (27075D), DOM_FollowersMainGenderType (ED6DA6). DOM_Version (68CF30, value
8.0506) is read only. The MCM writes the threshold globals (DOM_TrainingThreshold*, DOM_HealthPercentage,
DOM_HealthMinValue, DOM_SubmissionMinValue, DOM_RelationShip*Value) only when the option is changed.

---

## 2. Capture sequence

### 2.1 Entry points into `DOM_SlaveManager.Capture`

| Entry | Code | `last_anim` passed | Extra training afterwards |
|---|---|---|---|
| Abduction key | `DOM_Keys.DOMActorAbduction:10553` | last animation of the capture key in Animations.json | `mind.TrainFear(20.0)` |
| DOMEnslavePerk activation | `DOMAbductionPerk.DOMCapture` | `"BleedOutStart"` | `mind.TrainResignation(20.0)` |
| DOMAbductionSpell effect | `DOMAbductionMagicEffect.OnEffectStart` | `"BleedOutStart"` | `mind.TrainAnger(20.0)` |
| Tied non-slave NPC | `DOM_Keys.TieupActorAbduction:10753` | a tie-up pose by DOMActionTied rank | Submission / Humiliation +10..20 |
| Dialogue "Surprise" | `DOM_Keys.DOMActorCaptureFront:10539` | last anim of `DOMCaptureStandingFront` | `TrainFear(20.0)` |

The perk and spell set `DOMBeingCaptured` (1598FF) to rank 2 before calling Capture and remove it on failure.
The perk entry conditions (PERK `PRKC`): DOM_ActivateCombatAbduction (F22D3C) == 1, target not in
DOMActorFaction / DOMActorExcludedFaction / DOMBeingCaptured / PlayerFollowerFaction / CurrentFollowerFaction,
is an actor, not dead, not unconscious, and one of: bleeding out, fleeing, in CaptiveFaction, paralysed
(three paralysis effects), health percentage <= DOM_HealthPercentage (BB1BAE, 0.3), health <= DOM_HealthMinValue
(C866DD, 30).

### 2.2 `DOM_Keys.DOMActorAbduction` (10553-10751)

Refusals, in the order tested. Every refusal except the two "already being processed" ones removes
DOMBeingCaptured from the target and returns None.

| # | Condition | HUD text (`HudNotification`, shown only when `debugMode`) |
|---|---|---|
| 1 | target is None | — |
| 2 | `IsDead()` | "You need the Dead Soul Necromantic abduction spell to enslave dead actors" |
| 3 | `DOMSexlab.IsAnimating(target)` | "Can not abduct at the moment, actor is busy" |
| 4 | in PlayerFollowerFaction (Skyrim.esm|084D1B) | "Can not abduct a follower" |
| 5 | CurrentFollowerFaction (Skyrim.esm|05C84E) rank >= 0 | "Can not abduct a follower" |
| 6 | in DOMActorFaction (58FC50) | "Can not abduct a slave or slaver" |
| 7 | in AygasOwnerFaction (soft) | "Can not abduct a slave owner" |
| 8 | in DOMActorInTransfer (F2CF50) | "Can not abduct a slave or slaver being transfered" |
| 9 | in DOMActorExcludedFaction (8FBDBA) | "Actor is in excluded faction" |
| 10 | `forbidAnimalCapture` and ActorTypeAnimal (default off) | "Animal capture is turned off" |
| 11 | `forbidCreatureCapture` and ActorTypeCreature (default off) | "Creature capture is turned off" |
| 12 | `forbidUndeadCapture` and ActorTypeUndead (default off) | "Undead capture is turned off" |
| 13 | DOMBeingCaptured rank == 1 (manager is busy with it) | — (no faction removal) |
| 14 | DOMBeingCaptured rank == 3 (this function is busy with it) | — (no faction removal) |
| 15 | no ActorTypeNPC / Animal / Creature / Undead keyword, or `IsChild()` | — |
| 16 | `DOMCore.isASlave(target)` (DOMPlayerSlaveFaction, DOMNotPlayerSlaveFaction, PAH / ZaZ / HSH / AYGAS slave factions) | — |
| 17 | `IsOnMount()` | — |

After the checks: `SetFactionRank(DOMBeingCaptured, 3)`.

Awareness
- Unconscious target: `is_unconscious = true`, unaware, not from behind.
- Sleeping (`GetSleepState() > 0`): unaware; waits 2 s if the state is 2 or 4.
- Otherwise: waits 2 s if sitting down or standing up (sit state 2 or 4). If `alarmToggleAbduction` (default
  true) then `is_unaware = isUnaware(target)`, else unaware is forced to true. `is_frombehind` is
  `abs(target.GetHeadingAngle(player)) > 110`.

`isUnaware:10427` returns true on the first hit, each with a notification:
1. relationship rank to the player >= 4;
2. `IsBleedingOut()`;
3. `!PlayerRef.IsDetectedBy(target)`;
4. `RandomFloat()*100 < player Predator skill`;
5. otherwise `isOverwhelmed(target)`.

`isOverwhelmed:10385` (traits come from `DOMGenerator.GetNPCTraits`, an array of 0..100 values):
1. relationship rank >= 4 -> true.
2. `x = RandomInt(34,100)`. If relationship rank > 1 and `x < Honesty[0]` -> true.
3. If the target is in combat, `x -= 34`.
4. `x < Wilfulness[6]` -> false. `x < Toughness[7]` -> false.
5. `x += 34` (always, combat or not). `x < Smartness[11]` -> false. `x < Dominant[9]` -> false.
6. Otherwise true ("You grab an unwary <name>").

Not unaware (10665-10685): remove DOMBeingCaptured, `SendAssaultAlarm()` on the target's crime faction and on
the target (both only if the cell has at least one NPC reference), `SetLookAt(player, true)`,
`StartCombat(player)`, return None.

Capture animation key and message

| Case | Animations.json key | `last_anim` (last entry of `animations1`) | Message |
|---|---|---|---|
| unconscious | DOMCaptureFloor | `DOMBaboFaintF_S` | "You quietly check your fallen prey <name>" |
| from behind | DOMCaptureStandingBack | `DOMBabo_ChokeRape03_A1_S2` | "You sneak behind <name>" |
| sleeping | DOMCaptureSleeping | `DOMZapBedTied` | "You surprise <name> in her sleep" (the male text is overwritten by the female line, 10716-10719) |
| front | DOMCaptureStandingFront | `DOMBabo_ChokeRape03_A1_S2` | "You manage to overwhelm <name>" |

Witness check, `isRescuedByWitness(target, alarmToggleWitness):10268`: false if the victim has relationship
rank >= 4 and DOMTrainSubmission (BACA37) rank >= 84, or if the victim has no crime faction. Otherwise every NPC
reference in the player's cell that shares the victim's crime faction or is family is a candidate, unless it is
a ghost, dead, unconscious, asleep, paralysed, excluded, in transfer, a slave, a DoM actor, a follower, or a
non-family lover of the player. A candidate with line of sight to the player gets `SendAssaultAlarm()` and the
function returns true. A candidate in DOMActionTied makes the whole function return false at once.

- Witness found: no capture. `AnimKnockout(target):10508` runs instead: `SetUnconscious()`, `StopCombat()`,
  `StopCombatAlarm()`, animation events `DOMBaboDefeatKnockOutStart`, 4 s, `DOMBaboDefeatKnockOutLoop`.
- No witness: `SendCaptureAnimationEvent:10948`, then `DOM02.Capture(target, last_anim)`, then
  `mind.TrainFear(20.0)` and `DOM04.NotifyCaptureCircumstances2`.
- A second `isRescuedByWitness(target, alarmToggleWitness2)` follows in both cases; its result is only logged,
  but its assault alarm is real.
- If no DOM_Actor came back, DOMBeingCaptured is removed.

`SendCaptureAnimationEvent`: shows the message through `DOMCore.SendNotification`, makes the victim say
`DOM02TopicAnswerAttack` (2F5B94) through `DOMDialogue.ChooseAttackAnswer:674`, then orders the player's
DOM_Actor to play `AnimateAbductionFloor` / `Back` / `Front` (`DOM_Actor.Anim_Abduction*:7745-7798`). With
`dualAnimToggle` (default true) these play the paired JSON animation (`StartJSONAnimation(target, key, false,
true, false)`, `PlayJSONAnimations(1)`, `EndJSONAnimation(false)`); otherwise
`target.PlayIdleWithTarget(pa_DOMSleeper (136E51) or pa_DOMOverwhelm (136E53), player)`. Last,
`SetUnconscious(false)` if the victim was unconscious.

### 2.3 `DOM_SlaveManager.Capture(captive, last_anim)` (305-396) — ordered effects

Refusals (return None): DOMBeingCaptured rank == 1; in DOMActorExcludedFaction; in DOMActorInTransfer; in
PlayerFollowerFaction; CurrentFollowerFaction rank >= 0; in DOMActorFaction; PAH player slave (soft); HSH house
slave (soft); AYGAS slave (soft). All but the first also remove DOMBeingCaptured.

| Step | Code | Effect |
|---|---|---|
| C1 | 343 | `EssentialRef` (DOM02Topic alias 136) `.ForceRefTo(captive)` — essential while the capture runs |
| C2 | `LockActor:262` | `SetFactionRank(DOMBeingCaptured, 1)`; `SetAV` aggression = 0, confidence = 0, assistance = 0, morality = 0; `AddToFaction(DunPlayerAllyFaction (Skyrim.esm|05A1A4))` |
| C3 | 345-346 | `crime_faction = GetCrimeFaction()`; `SetCrimeFaction(None)` |
| C4 | `MakeActorPlayerFriend:277` | relationship rank to player raised to 0 if negative; `IgnoreFriendlyHits(true)`; `AddToFaction(DOMActorFaction)`; `AddToFaction(DunPlayerAllyFaction)`; PAHECanNotBeCaptured rank 1 (soft) |
| C5 | 348 | only if `last_anim == "BleedOutStart"`: `Debug.SendAnimationEvent(captive, "BleedOutStart")` |
| C6 | `DOM01.CloneOrNot(captive, false)` | see 2.4; returns the same actor when not cloning |
| C7 | 360-375 | clone path only (skipped in NG): clone moved in, original moved to DOMTonyMarker (ECCA73), `KillEssential`, `SetCriticalStage(4)` |
| C8 | 376-382 | `cleanCrimeFaction` false (default): `SetCrimeFaction(crime_faction)` (restored) and remove DOMNoCleanCrimeFaction (3DBF1B). True: `SetCrimeFaction(None)` and DOMNoCleanCrimeFaction rank 1 |
| C9 | `AddActor(actor, last_anim, true)` | see 2.5 |
| C10 | 387 | `EssentialRef.Clear()` |
| C11 | 388-391 | diary only: `DOM04.NotifyCapture`, `NotifyCaptureCircumstances1` |
| C12 | `DOMPlayerAlias.HasCaptured:933` | player Predator skill training 0.5; kink 97 registered on the slave; `number_of_capturedslaves += 1`; witness training of nearby slaves and slavers |

Failure leak worth knowing: if `AddActor` refuses (child, follower, already in an alias, all 128 aliases used) it
returns None after C1-C8 already ran. Nothing in Capture undoes the zeroed actor values, DOMActorFaction,
DunPlayerAllyFaction or `IgnoreFriendlyHits`; only the caller removes DOMBeingCaptured.

### 2.4 `DOM_Core.CloneOrNot` (8846-8917) — everything except the cloning

Clone decision, in order: forced -> clone; dead -> clone; in DOMActorAlreadyCleaned (BB1B42) -> keep; PAH
"cleaned" / AYGAS / HSH (soft) -> keep; unique and `cloneUniqueMode` false (default) -> keep and
`SetFactionRank(DOMNoCloneFaction (2D0935), 1)`; **every other, non-unique actor is cloned**. NG will not clone,
so two side effects of the clone path disappear and need a decision: the original is killed and replaced, and
spawned actors get a generated name (`CloneAndCopyActor:8989`, `renameToggle`, DOMNameChangedFaction rank 3).

Effects that run for every actor:

| Step | Code | Effect |
|---|---|---|
| K1 | 8869-8876 | reads origin data BEFORE cleaning: `DOMPAH.GetActorData` (soft) and the five `DOMGenerator.Get*OfOriginIndex` values (job is derived from vanilla job factions, so it must be read before factions are removed) |
| K2 | `CleanFactions:9772` | if in DOMBeingCaptured: `SetFactionRank(BardAudienceExcludedFaction (Skyrim.esm|10FCB4), 1)` |
| K3 | same | OBIS faction removed and one Glowing Pearl added (soft) |
| K4 | `RemoveFromEnemyFactions:9653` | remove WEPlayerEnemy (Skyrim.esm|01DD0F); then for every faction from `GetFactions(-128,127)`: remove it if `faction.GetReaction(PlayerFaction) == 1` or `faction.GetReaction(CrimeFactionWhiterun (Skyrim.esm|0267EA)) == 1` (`IsEnemyFaction:9765`) |
| K5 | `DOMGenerator.RemoveExtraFactions:6914` | remove IsGuardFaction (Skyrim.esm|086EEE) and GuardDialogueFaction (Skyrim.esm|02BE3B); with `cleanExtraFaction` (default false) also Bandit, Forsworn, Hagraven, Necromancer, Warlock, Vampire factions |
| K6 | 9794-9800 | remove Hydra slave, bandit sex-slave and Immersive Wenches factions (all soft) |
| K7 | 8887-8894 | only if `cleanCrimeFaction` (default false): `SetCrimeFaction(None)`, remove from that faction, remove DOMNoCleanCrimeFaction |
| K8 | 8895-8899 | only for a dead original: add keyword ActorTypeUndead with `PO3_SKSEFunctions.AddKeywordToForm`, DraugrAllyFaction (Skyrim.esm|0E0CDB) rank 1 |
| K9 | 8900-8904 | origin factions, rank = index when >= 0: DOMPlaceOriginFaction (B2DF58), DOMJobOriginFaction (B2DF59), DOMEmployerOriginFaction (B2DF5A), DOMTrainerOriginFaction (B2DF5B), DOMClassOriginFaction (D88A1B) |
| K10 | 8905 | `DOMPAH.SetActorData` (soft) |
| K11 | 8906-8912 | `RemoveEssentialToggle` (default false): `GetLeveledActorBase().SetInvulnerable(false)` and `.SetEssential(false)`. `SetEssentialToggle` (default false): `.SetEssential(true)` |

### 2.5 `DOM_SlaveManager.AddActor(akRef, last_anim, newActor)` (398-470)

Refusals: child; in PlayerFollowerFaction; CurrentFollowerFaction rank >= 0; already in one of the 128 aliases;
no empty alias.

Alias selection: `GetEmptyAliasIndex:250` walks `actorAliases[0..127]` (slave001..slave128 of DOM02Topic) and
returns the first whose `GetRef()` is None. The matching `targetAliases[ind]` becomes `akActor.target`.

| Step | Code | Effect |
|---|---|---|
| A1 | 426-436 | a PAH slave is released from PAH first (soft); an actor that is a DoM slaver is released from its thug alias |
| A2 | 439-441 | `AllowPCDialogue(false)`, `ClearLookAt()`, `AllowBleedoutDialogue(false)` |
| A3 | 444-446 | remove PAHECanBeCaptured (soft); `SetFactionRank(DOMActorFaction, 1)`; remove DOMBeingCaptured |
| A4 | 449-451 | if not in DOMActorGender (BACA34): `CheckGender` sets its rank (0 male, 1 female, +2 for animals / creatures) and calls SexLab `TreatAsMale` / `TreatAsFemale` |
| A5 | 453 | `actor_alias.ForceRefTo(akRef)` — alias package, override lists and the Protected flag apply from here |
| A6 | 456 | `DOM_Actor.setDisplayName:1387`: `akRef.SetDisplayName(name, true)`; for a unique base also `GetBaseObject().SetName(name)` |
| A7 | 457 | `DOM_Actor.AfterAssign(true, newActor, true)` — 2.6 |
| A8 | 460 | `DOM_Mind.AfterAssign(true, newActor, true)` — 2.7 |
| A9 | 461 | `DOM_Actor.SetInitialBehaviour(last_anim)` — 2.8 |
| A10 | 463 | `UpdateActorArray(false)`: DOMActorIndexFaction (CE18EA) rank = position in the compact array, DOMAliasIndexFaction (CE69EB) rank = alias array index; HUD notification "Diary Of Mine - Active slaves: n/128" when `debugMode` (default true) |
| A11 | 464-465 | first `OnUpdate()` and `OnUpdateGameTime()` — start the 3 s real-time and the game-time update loops |
| A12 | `ResetDialogue:12089` | `ClearLookAt()`, `AllowPCDialogue(true)`, `AllowBleedoutDialogue(true)` |
| A13 | 468 | `SetFactionRank(DOMSlaveManagerFaction (A72998), 0)` (0 = main manager) |

### 2.6 `DOM_Actor.AfterAssign(isSlave=true, newActor, playerOwned=true)` (596-696)

| Step | Code | Effect |
|---|---|---|
| F1 | `ClearValues:990` | script state only |
| F2 | `DOMEquip.SetAllowGearFaction(akRef, false, true):2582` | `AddToFaction(DOMShouldNotWearGear (E53242))` |
| F3 | 616-626 | not in DOMActionTied: if `DOMZaz.FindCuffs` finds a restraint worn in slot 59 or anywhere in the inventory, `EquipCuffs` equips it (and `has_cuffs_back = true`); internal behaviour = "flee_and_cower" |
| F3' | 627-644 | already in DOMActionTied: rank 1 -> "tied" (rope cuffs equipped if none), 2 -> "chained", 3 -> "restrained", else "restrained_in_furniture" |
| F4 | `SetProperties:901` | table below |
| F5 | 651-663 | re-enslaved: remove DOMActorFamilyHistory (C1C19F) if rank >= 5; re-apply marks / brand when DOMActorHasTatsMarks (1316D9) / DOMActorHasTatsBrand (145B10) |
| F6 | 664-668 | `DOMPAH.ClearFactions` (soft); remove DOMActorInTransfer (F2CF50) |
| F7 | `SetCrimeFaction:9398` | actor has a crime faction: `SetFactionRank(DOMNoCleanCrimeFaction, 1)` and remove the actor from that faction. No crime faction: remove DOMNoCleanCrimeFaction. Always: `AddToFaction(DunPlayerAllyFaction)`, `SetCrimeFaction(None)` |
| F8 | 673-678 | `SetPlayerTeammate(false)`; `StopCombatAlarm()`; `ActorUtil.ClearPackageOverride(akRef)`; `SetCombatPackageOverride:755`: remove DOMActionFighting (58AB47), `EvaluatePackage()`, `AddToFaction(dunPrisonerFaction (Skyrim.esm|0AA784))` |
| F9 | `RegisterModEvents:2035` | the two whistle events of 1.6 |
| F10 | 684-694 | internal order `CheckFriendshipAfterAssign` when `friendToggle` (default true) |

`SetProperties(isSlave=true, playerOwned=true)` for an NPC:

| Code | Effect |
|---|---|
| 910 | `SetGender` — DOMActorGender rank; SexLab `TreatAsMale` / `TreatAsFemale` |
| 913-915 | `IgnoreFriendlyHits(true)`; `SetFactionOwner(PlayerFaction (Skyrim.esm|000DB1))`; `SetNotShowOnStealthMeter(true)` |
| 916 | `AddToFaction(DunPlayerAllyFaction)` |
| 917-924 | remove MarriageExcludedFaction (Skyrim.esm|047A01), PlayerFollowerFaction, CurrentFollowerFaction, CurrentHireling (Skyrim.esm|0BD738), PotentialFollowerFaction (Skyrim.esm|05C84D), MQ201PartyGuestUnhappy (Skyrim.esm|0BC3E3), DOMActorExcludedFaction (8FBDBA), DOMActorExcludedDialogue (D56016) |
| 925-929 | PAH factions removed (soft); zbfFactionGagAllowTalk added (ZaZ, soft); `AddToFaction(BardAudienceExcludedFaction)`; `AddToFaction(WINeverFillAliasesFaction (Skyrim.esm|0ABDAE))`; PAHECanNotBeCaptured rank 1 (soft) |
| 932 | `AddToFaction(DOMActorFaction)` |
| 957-969 | `SetFactionRank(DOMPlayerSlaveFaction (56C505), 1)` (2 when `is_trainer`); remove DOMPlayerSlaverFaction (1E368B), DOMNotPlayerSlaveFaction (D6A419), DOMNotPlayerSlaverFaction (EEB1A9); `AddToFaction(dunPrisonerFaction)`; `PO3_SKSEFunctions.AddKeywordToRef(akRef, NoModestyKeyword)` (Modesty_Keyword.esp, soft) |
| 982-983 | location cache; default SexLab voice |

Not player-owned slave: DOMNotPlayerSlaveFaction rank 1 or 2 instead. Slaver: `AddToFaction(DOMPlayerSlaverFaction)`.

### 2.7 `DOM_Mind.AfterAssign` (603-683) and `SetPersonality` (1072-1182) — what they write

| Code | Writes |
|---|---|
| `SetSlaveOwner(PlayerRef):9401` | script state: owner and owner strings |
| 640 `HandleArousalAfterAssign` | SexLab Aroused "locked" faction rank 1 (soft) |
| `SetProperties:823` | removes DOMActorFamilyHistory if rank == 5 |
| SetPersonality 1074-1080 | saves `GetBaseActorValue` of aggression / confidence / assistance / morality as "defaults"; `SetActorValue("aggression", 0)` |
| 1083-1090 | `DOMGenerator.GetNPCTraits`: `SetFactionRank(DOMHasPersonality (D5B117), ...)` and trait / facet faction ranks (formlist DOMListHEXACOFactions, 1FBFD8); may read `NPC\*.json`; may set DOMPotentialSlaverFaction (1E368C) |
| 1094-1097 | training stats and counters read from, or initialised into, the faction lists DOMListTrainingFactions (1FBFD9) and DOMListCounterFactions (1F6ED6) |
| 1101-1111 | reads the lifestyle factions DOMShouldBeRespectful (BB1B43), DOMShouldWalkOnFour (0EF973), DOMShouldFightForPlayer (BB1B45), DOMShouldHoldWeapons (88C6D9), DOMShouldBeNaked (543CF7), DOMShouldBeSilent (110FB1), DOMShouldBeNoOrgasm (4CF223). Not in DOMShouldHoldWeapons: `UnequipHandheld` unequips shield, both hand weapons and ammo |
| 1150 `SetAllowGearFaction` | slave: stays in DOMShouldNotWearGear unless `allowSlavesGearToggle` (default false) |
| 1158-1164 | virginity faction ranks (DOMListVirginFactions, 1F6ED7); SexLab statistics for a new actor |
| 1169 `CheckAndSetOutfit:14624` | unless already in DOMNoOutfitFaction (636DB4): with `cleanUniqueOutfit` / `cleanSpawnOutfit` (both default true) saves the worn outfit items, `SetOutfit(DOMNothingOutfit (BB1B46))`, re-adds and re-equips the saved items, DOMNoOutfitFaction rank 1 (outfit removed), 2 (was already DOMNothingOutfit) or 3 (base has no outfit). The original Outfit is kept in script state as `old_outfit` |
| 1172 `EquipOutfit:14636` | equips the parts of the current base outfit (nothing after the swap) |
| 1175-1180 | punishment / praise reasons and kinks from factions; `CheckFactions:1046` writes DOMIsLoveInterest (BD0234), DOMShouldBeRespectful, DOMShouldFightForPlayer, DOMIsRespectful (BB1B4A), DOMShouldWalkOnFour as 0/1 memberships and DOMDrunkLevel; `DOMGenerator.SetMemories` |
| 653 `DOMPAH.ClearTrainingFactions` | PAHSlaveFaction rank 1 and PAH training factions removed (soft) |
| 660-662 | new slave: mood = "just_captured" -> `SetFactionRank(DOMMoodJustCaptured (BACA2F), 1)`, `SetFactionRank(DOMMoodShock (BACA33), 1)`, notification "<name> was just captured", facial expression by mood (just_captured `StartMood`, ~line 1640) |
| 668 `RegisterModEvents:10013` | `DOM<hexid>_Added` and SexLab `TrackActor` |
| 670 `SetMindReady` -> `DOM_Actor.SetMindReady:725` | slave: `AddToFaction(DLC1ThrallFaction (Dawnguard.esm|0162F7))` when `VampireCattleToggle` (default true); zbfFactionSlave removed for a player slave (soft) |
| 677 `DOM01.NPCCheckForceGreet:8676` | family-witness scan when `familyToggle` (default true) |
| 679-680 | `ActorUtil.RemovePackageOverride` for DOMFollowPlayerAndWait (C02C95) and DOMFamilyForceGreet (C263A1) |

No `StorageUtil` value is written anywhere in this flow. Persistent state is faction ranks, script variables
and, on release / transfer only, a per-actor JSON file (`DOM_Generator.WriteJSON`, behind the
`writeJSONRelease` / `writeJSONTransfer` toggles).

### 2.8 `DOM_Actor.SetInitialBehaviour(last_anim)` (1461-1478)

`last_anim != ""` (every capture path): `quietPose = last_anim`,
`strugglePose = DOM_Anim.GetTieupStrugglePose(quietPose)`, then `behaviour = "flee_and_cower"`. With an empty
`last_anim`, `SetBehaviourByFaction:1522` rebuilds the behaviour from the DOMAction* factions (3.4).

The `behaviour` setter (3.2) then gives, for flee_and_cower (state at 19476):

| Order | Effect |
|---|---|
| 1 | previous state `do_nothing.EndBehaviour`: remove DOMActionWaiting (2253BB) |
| 2 | remove DOMActionFleeing (58AB4A); `GoToState("flee_and_cower")` |
| 3 | `canIdle = false` -> `SetFactionRank(DOMIdleNotAllowed (2D5D0D), 1)` |
| 4 | `canMove = false` -> `SetRestrained(true)`, `SetDontMove(true)` |
| 5 | `ClearLookAt()`; `SetFactionRank(DOMActionFleeing, 1)` |
| 6 | `is_restrained = true` -> `SetFactionRank(DOMHasRestrains (E71848), 1)` (skipped only when the pose is the literal string "Anim_BleedOutStart", which is what an empty pose is replaced by) |
| 7 | `Anim_LocalByString(quietPose)`: `CalmActorFast` + `Debug.SendAnimationEvent(akRef, quietPose)` |
| 8 | `SetCombatStatus`: `SetPlayerTeammate(false)`, `CalmActorFast` |
| 9 | `EvaluatePackage()`; `TryWearClothes(true)` (queues an equip-inventory order); diary note |

While in flee_and_cower, every actor update (`actorUpdateTimer`, 3.0 s) re-sends the pose animation event
(`OnBehaviourUpdate:19493`), and `CanResetBehaviour` is false. `CalmActorFast` (`DOM_Util:216`) is
`StopCombatAlarm()`, `StopCombat()` if in combat, `SheatheWeapon()` + 1 s wait if drawn, `StartSneaking()` if
sneaking.

### 2.9 State of a freshly captured NPC (unique actor, defaults, no soft mods)

| Item | Value |
|---|---|
| Alias | first free `slaveNNN` of DOM02Topic; `slave_targetNNN` empty |
| DOMActorFaction (58FC50) | member (rank 1 set at A3, then `AddToFaction` again in SetProperties; conditions only test membership) |
| DOMPlayerSlaveFaction (56C505) | rank 1 |
| DOMSlaveManagerFaction (A72998) | rank 0 |
| DOMActorIndexFaction (CE18EA) / DOMAliasIndexFaction (CE69EB) | array index / alias index |
| DOMActorGender (BACA34) | 0 male, 1 female (+2 creature / animal) |
| DOMActionFleeing (58AB4A) | rank 1 |
| DOMIdleNotAllowed (2D5D0D), DOMHasRestrains (E71848) | rank 1 |
| DOMMoodJustCaptured (BACA2F), DOMMoodShock (BACA33) | rank 1 |
| DOMShouldNotWearGear (E53242) | member |
| DOMNoOutfitFaction (636DB4) | 1, 2 or 3 |
| DOMNoCleanCrimeFaction (3DBF1B) | rank 1 if the actor had a crime faction |
| DOMHasPersonality (D5B117), trait / training / virgin / counter / origin factions | set by the generator |
| Vanilla factions added | DunPlayerAllyFaction, dunPrisonerFaction, BardAudienceExcludedFaction, WINeverFillAliasesFaction, DLC1ThrallFaction |
| Factions removed | DOMBeingCaptured, DOMActionFighting, DOMActionWaiting, DOMActorExcluded*, DOMActorInTransfer, follower / hireling / marriage-excluded factions, enemy factions, guard factions, the original crime faction |
| Actor values | aggression 0, confidence 0, assistance 0, morality 0 |
| Flags | `SetRestrained(true)`, `SetDontMove(true)`, `IgnoreFriendlyHits(true)`, `SetNotShowOnStealthMeter(true)`, `SetPlayerTeammate(false)`, PC dialogue allowed, look-at cleared |
| Ownership / crime | `SetFactionOwner(PlayerFaction)`; crime faction None; relationship rank to player >= 0 |
| Outfit | DOMNothingOutfit (BB1B46), previously worn outfit items re-equipped; hand-held items unequipped |
| Items added | none by default (cuffs are only equipped if already in the inventory) |
| Packages | alias package only; ActorUtil overrides cleared |
| Animation | capture pose re-sent every 3 s |

### 2.10 The post-capture dialogue

The blocking branch DOM01SlaveNewArrival (5EAE7B), start topic DOM01SlaveNewArrivalTopic (5EAE7C, "You're a
slave now!"), is valid while the actor is in DOMPlayerSlaveFaction and DOMMoodJustCaptured. Its follow-up
topics call:

| Topic | INFO script | DOM_Actor call | Effect |
|---|---|---|---|
| DOM01SlaveNewInformTopic (5EAE7F) | DOMSlaveInform | `InformIsASlave:1480` | difficulty notification only |
| DOM01SlaveNewTieUp (5EAE87) | DOMSlaveInformTieUp | `InformIsCapturedAndTieUp:1506` | `InformIsCaptured`, `EnterTieUp(owner)`, `EnterGagged(owner)` |
| DOM01SlaveNewFollow (5EAE82) | DOMSlaveInformFollow | `InformIsCapturedAndFollow:1517` | `InformIsCaptured`, `EnterFollowPlayer` |
| DOM01SlaveNewWait (5EAE81) | DOMSlaveInformWait | `InformIsCapturedAndWait:1512` | `InformIsCaptured`, `EnterWait` |
| DOM01SlaveNewKeepTied (868FB7), needs DOMActionTied | DOMSlaveInformKeepTied | `InformIsCaptured:1484` | keeps the current behaviour |

`InformIsCaptured`: `mind.SetObedientTimer(3)`; if still in flee_and_cower, `Anim_BleedOutStop:8850`
(`PlayIdle(BleedoutStop (Skyrim.esm|013ECE))`); `mind.ResetMood()` (leaves just_captured, so DOMMoodJustCaptured
is removed and the blocking branch stops applying); predator bonus (Submission, Fear, Resignation) unless
DOMHistoryFaction (73413C) rank is 1 or 3; DOMHistoryFaction set to 0 if it was below 0; diary entry; external
event "Captured".

---

## 3. Behaviour model

### 3.1 Mechanism in one paragraph

Each DOM_Actor has a string `behaviour` and a Papyrus state of the same name. Entering a state writes one
`DOMAction*` faction rank (plus mode factions) and sets three script switches (`canMove`, `canIdle`,
`canFight`). The engine side is a single alias package per alias, all instances of one template
(DOM0ActorAliasPackageTemplate, 21B1B6), whose procedure tree is selected by conditions on those faction ranks.
No behaviour is implemented with `ActorUtil.AddPackageOverride` for DoM actors; the script only calls
`EvaluatePackage()` after changing factions. Tied and posed states are not package procedures at all: they are
`SetRestrained` + `SetDontMove` + `SetVehicle(marker)` + a looping animation event, and the package falls
through to its default `Wait`.

### 3.2 The `behaviour` setter (`DOM_Actor:18171-18230`)

Ignored when: `behaviour_is_busy`; the actor is the player; `mind.IsPassedOut()` and not dead; a SexLab scene is
running; `is_on_duty` and the new value is not "do_nothing" or "wait_in_bag". Applied when the value differs, or
the current state's `CanResetBehaviour()` is true. Order:

1. `prev_behaviour = old`; store new; `EndBehaviour()` of the OLD state.
2. `SetPrevPoseState(prev, new):18308` — deletes the pose marker; when leaving a tied state or wearing cuffs:
   `Anim_IdleReset()` if the new behaviour is a moving one (keeps the cuffs and goes to the bound "offset"
   animation), else `Anim_BoundStop()` (removes cuffs).
3. `Anim_IdleReset()` if `reset_on_behaviour_change` or the new behaviour is follow_player.
4. Remove DOMActionFleeing. `GoToState(new)`. `StartBehaviour()` of the NEW state.
5. `SetCombatStatus:18400`: `SetPlayerTeammate(true)` if `canFight` and `mind.should_fight_for_player`, else
   `SetPlayerTeammate(false)` and `CalmActorFast`.
6. `EvaluatePackage()`; `TryWearClothes(true)`; diary `NotifyChangeBehaviour`; external event
   `BehaviourChange`; `CheckLeashed()`.

Other switch functions: the `Enter*` functions (6078-7096, 18804-18840, 22207-22272) are thin wrappers that
test `is_on_duty` and assign `behaviour`; `SetBehaviourByFaction:1522` rebuilds the string from factions (used
at assignment and on re-check); `RestartBehaviour:12036` removes all DOMAction* factions, re-enters the current
state and runs `StartBehaviour()`; `CorrectBehaviour:13470` is the punishment path.

### 3.3 The three switches

| Switch | Setter effect |
|---|---|
| `canMove = true` (174) | `SetRestrained(false)`, `SetDontMove(false)`, `SetVehicle(None)` |
| `canMove = false` | `SetRestrained()`, `SetDontMove()` |
| `canIdle = x` (245) | DOMIdleNotAllowed (2D5D0D) rank 1 when false, removed when true |
| `canFight` | plain variable; used by `SetCombatStatus` |
| `is_restrained = x` (4554) | DOMHasRestrains (E71848) rank 1 / removed |
| `has_cuffs_back/front/boxtied/crossed` (4061-4131) | DOMHasCuffsBack (E43F3F), DOMHasCuffsFront (E58343), DOMHasCuffsBoxTied (E7BA4B), DOMHasCuffsCrossed (E7BA4A) 0/1, and DOMIdleBoundedArms (2E5036) through `CheckBoundedArms:4035` |
| `is_naked` (4004) | DOMIsNaked (BB1B48) |
| `is_leashed` (4603) | DOMIsLeashed (BB1B4B); adds / removes spell DOMLeashSpell (BB1B4D) |

The dead state writes `__canMove` directly: the comment at 18703 says calling the `canMove` setter after death
revives the actor.

### 3.4 Behaviours

Faction FormIDs: DOMActionWaiting 2253BB, DOMActionFollowing 2202B8, DOMActionFleeing 58AB4A, DOMActionTied
58AB49, DOMActionPosing 58AB48, DOMActionMasturbating 1B0C56, DOMActionOnDuty D65318, DOMActionSweeping 58AB4B,
DOMActionWorking 7BCC52, DOMActionGuard 2202BA, DOMActionTravel 243635, DOMActionJailed A6D897,
DOMActionPunishing 259ABC, DOMActionTraining 729F13, DOMActionFighting 58AB47, DOMActionInContainer 103D96,
DOMActionKneeling 8D35A4; mode factions DOMFollowMode AF133B, DOMWaitMode B28E57, DOMJailMode CD76E8,
DOMWorkMode B5171F, DOMBathingMode 2DAE18.

"Procedure" is the branch of the template that becomes active (3.5). M / I / F = canMove / canIdle / canFight.

| Behaviour (state line) | Faction ranks set on start | M I F | Procedure | Extra calls on start |
|---|---|---|---|---|
| do_nothing (18554) | Waiting = 4 | 1 0 0 | default Wait | — |
| do_nothing_tied (18582) | Tied = 1 | 0 0 0 | default Wait | `is_restrained`; anim-event registration |
| dead (18699) | none | 0 0 0 | — | internal flags only |
| wait (19314) | Waiting = 1 | 1 1 1 | default Wait | — |
| wait_sandbox (19251) | Waiting = 2; WaitMode = `defaultWaitMode` (3) if absent | 1 1 1 | Sandbox near self, radius by WaitMode | drops the inventory bag; random "activity" pose |
| wait_at_leash_point (18718) | Waiting = 6 | 1 1 1 | default Wait | `target.ForceRefTo(leash_point)` |
| wait_in_bag (18747) | Waiting = 5; InContainer = 1 | 0 0 0 | default Wait | event "InBag" |
| bathing (21856) | Waiting = 7 (BathingMode read) | 0 0 0 | default Wait | — |
| follow_player (19356) | Following = 1; FollowMode = `defaultFollowMode` (2) if absent | 1 1 1 | Follow target, distance by FollowMode | `target.ForceRefTo(PlayerRef)`; `SetLookAt(PlayerRef)`; follower counters |
| follow_trainer (19405) | Following = 2 (+FollowMode) | 1 1 0 | Follow target | target = trainer |
| follow_target (19445) | Following = 3 (+FollowMode) | 1 1 0 | Follow target | target must already be set |
| flee_and_cower (19476) | Fleeing = 1 | 0 0 0 | default Wait | 2.8 |
| running_away (19511) | Fleeing = 3 | 1 0 0 | Flee from target | `target.ForceRefTo(owner)`; event "Runaway" |
| pose (19584) | Posing = poseId | 1 0 1 | default Wait | `SetVehicle(PoseMarker)`; pose animation event |
| masturbate (19694) | Masturbating = 1 | 1 0 1 | default Wait | pose animation |
| tied (19778) | Tied = 1 | 0 0 0 | default Wait | section 4 |
| chained (19959) | Tied = 2 | 0 0 0 | default Wait | as tied; no escape |
| restrained (20102) | Tied = 3 | 0 0 0 | default Wait | as tied |
| restrained_in_furniture (20246) | Tied = 4 | 0 0 0 | Sit(target) + Wait | `target.ForceRefTo(furniture)`; `furniture.Activate(akRef, true)` |
| pose_in_furniture (20397) | Posing = 2 | 0 0 0 | Sit(target) + Wait | same, without `is_restrained` |
| on_duty (18855) | OnDuty = 1 | 1 1 1 | default Wait | AygasIgnore rank 1 (soft) |
| on_duty_clean (18893) | OnDuty = 2; Sweeping = 2; WaitMode | 1 1 1 | default Wait (rank 2 has no branch) | broom equipped |
| on_duty_work (19012) | OnDuty = 3; Working = 1; WaitMode | 1 1 1 | Travel to target | pick equipped if WorkMode == 1 |
| on_duty_restrained (19102) | OnDuty = 4; Tied = 5 | 0 0 0 | default Wait | `is_restrained` |
| on_duty_overseer (19178) | OnDuty = 5 | 1 1 1 | default Wait | — |
| clean_house (21356) | Sweeping = 2; WaitMode | 1 1 1 | default Wait; rank 3 (set during the update loop) = Sandbox | broom equipped |
| work (21956) | Working = 1; WorkMode = 1 if absent | 1 1 1 | Travel to target; ranks 2 / 3 = Sandbox variants | workplace search |
| guard (21456) | Guard (member) | 1 1 1 | Wander near self | — |
| travel (21484) | Travel (member) | 1 1 0 | Travel to target | `target.ForceRefTo(CampMarker)` |
| jail_stand (21535) | Jailed = 1; JailMode = 1 | 1 1 0 | default Wait | — |
| jail_sandbox (21567) | Jailed = 2; JailMode = 2 | 1 1 0 | Sandbox near self | — |
| jail_restrained (21627) | Jailed = 3; Tied = 3; JailMode = 3 | 0 0 0 | default Wait | as tied |
| jail_travel (21776) | Jailed = 0 | 1 1 0 | default Wait until Travel is added by the update loop | — |
| punishing (20733) | Punishing = 1 | 1 1 1 | default Wait | whip equipped |
| fetch_trainee (20664) | Punishing = 2 | 1 1 1 | Follow target (train radius) + Wait | target = trainee |
| punish_trainee (20566) | Punishing = 3 | 1 0 1 | UseWeapon(whip) + Wait | `KeepOffsetFromActor`, `SetHeadTracking(false)` |
| sextraining (20986) | Training = 1 | 1 1 1 | default Wait | — |
| fetch_sextrainee (20906) | Training = 2 | 1 1 1 | Follow target + Wait | — |
| train_trainee (20817) | Training = 3 | 1 1 0 | default Wait | — |
| orgytraining / fetch_orgytrainees / orgy_trainees | Training = 11 / 12 / 13 | 1 1 x | default Wait | — |

There is no separate "sleep" or "cage" behaviour: sleep is `mind.IsPassedOut()` blocking behaviour changes, and
cages are the jail states or a furniture pose. "Fighting" is not a behaviour either, see 3.7. `EndBehaviour` of
each state removes exactly the DOMAction* factions it set (WaitMode / FollowMode / JailMode stay).

### 3.5 The package template (read from the ESM)

DOM0ActorAliasPackageTemplate (21B1B6): owner quest DOM01, 36 data inputs. Instances
`DOM1ActorAliasPackage001..032` (owner DOM01) and `DOM2ActorAliasPackage001..128` (owner DOM02Topic) only
override data input 10 ("target") with a Reference Alias target = the alias' own `thug_targetNNN` /
`slave_targetNNN`. Example: DOM2ActorAliasPackage001 (57B807) -> alias 5 = slave_target001.

Named data inputs used below: target (10), current_loc (31, "near self", radius 300), radius1m = 80 (63),
radius2m = 160 (11), radius4m = 256 (59), radius5m = 320 (12), radius8m = 512 (64), radius16m = 1024 (62),
radius32m = 2048 (61), radius64m = 4096 (60), radius128m = 8192 (66), flee_radius = 6000 (23),
train_min_radius = 80 (51), sandbox_energy = 50 (26), whip = object DOMWhip (31678F).

The root is a Stacked node with 15 children, tested top to bottom. "cuffed" below means in any of
DOMHasCuffsBack / Front / BoxTied / Crossed (the Flee branches test only Back and Front).

| # | Condition on the subject | Procedure(s) |
|---|---|---|
| 1 | `GetFactionRank(DOMActionFleeing) > 1` and not cuffed | Flee(target, target, radius2m, radius2m, flee_radius) |
| 2 | `GetFactionRank(DOMActionFleeing) > 1` and cuffed | Flee, same inputs |
| 3 | `GetFactionRank(DOMActionFollowing) == 1` and not cuffed | 7 Follow(target, min, max) children, below |
| 4 | `GetFactionRank(DOMActionFollowing) > 1` and not cuffed | same 7 Follow children |
| 5 | `GetFactionRank(DOMActionFollowing) == 1` and cuffed | same, with a different bool input set |
| 6 | `GetFactionRank(DOMActionFollowing) > 1` and cuffed | same |
| 7 | `GetFactionRank(DOMActionJailed) == 2` | Sandbox(current_loc, ..., radius5m) |
| 8 | `GetFactionRank(DOMActionWorking) == 2` | Sandbox(target, ..., radius8m) |
| 9 | `GetFactionRank(DOMActionWaiting) == 2` OR `DOMActionSweeping == 3` OR `DOMActionWorking == 3` | 6 Sandbox(current_loc) children by DOMWaitMode, below |
| 10 | `GetInFaction(DOMActionGuard) == 1` | Wander(current_loc, radius2m) |
| 11 | `GetInFaction(DOMActionTravel) == 1` OR `GetFactionRank(DOMActionWorking) == 1` | Travel(target) |
| 12 | `GetFactionRank(DOMActionPunishing) == 3` | UseWeapon(self, whip, target, ...) then Wait |
| 13 | `GetFactionRank(DOMActionPunishing) == 2` OR `GetFactionRank(DOMActionTraining) == 2` | Follow(target, 80, 80) then Wait(1 s) |
| 14 | `DOMActionTied == 4` OR `DOMActionPosing == 2` OR `DOMActionWaiting == 100` OR `DOMActionJailed == 100` | Simultaneous: Sit(target) + Wait |
| 15 | none (default) | Wait(sandbox_energy, TRUE) |

Follow children (branches 3-6), each with its own conditions:

| Condition | Min / max radius |
|---|---|
| `IsInCombat == 1` OR `IsSneaking == 1` OR `GetInFaction(DOMFollowMode) == 0` | 256 / 512 |
| not in combat, not sneaking, `GetFactionRank(DOMFollowMode) <= 0` | 80 / 160 |
| ... `== 1` | 160 / 320 |
| ... `== 2` | 256 / 512 |
| ... `== 3` | 512 / 1024 |
| ... `== 4` | 1024 / 2048 |
| ... `>= 5` | 2048 / 4096 |

`DOM_Actor.SetFollowMode:6304` clamps the rank to 0..3 ("tightly", "closely", "from a short distance", "from
afar").

Sandbox children (branch 9) by DOMWaitMode rank: not in faction or <= 0 -> last input 256; 1 -> 512; 2 -> 1024;
3 -> 2048; 4 -> 4096; >= 5 -> 8192. `SetWaitMode:6322` clamps to 0..5. The semantic name of that last Sandbox
input was not decoded (it is the only input that varies; it is taken from the `radiusNNm` inputs).

### 3.6 Combat and the override lists

Every thug and slave alias also has the four alias override package lists — Combat Override (ECOR), Guard Warn
Override (GWOR), Observe Dead Body Override (OCOR), Spectator Override (SPOR) — all pointing at its own formlist
`DOM{1,2}ActorAliasPackageOverrideListNNN`, which contains one package `DOM{1,2}ActorAliasPackageNNNOverride`.
That package is another instance of the same template with one package condition:
`GetInFaction(DOMActionFighting (58AB47)) == 0`.

Meaning: while the actor is NOT in DOMActionFighting, the normal behaviour tree also replaces its combat,
warn, corpse and spectator reactions; adding DOMActionFighting lets normal combat AI run.

- `SetCombatPackageOverride:755`: remove DOMActionFighting, `EvaluatePackage()`, slave -> add dunPrisonerFaction;
  if teammate: `SetPlayerTeammate(false)` + `CalmActorFast`.
- `UnSetCombatPackageOverride:770`: `SetFactionRank(DOMActionFighting, 1)`, `EvaluatePackage()`, remove
  dunPrisonerFaction; `SetPlayerTeammate()` if following the player.
- They are driven by the `DOM_Mind.should_fight_for_player` setter (16346), which also keeps
  DOMShouldFightForPlayer (BB1B45) in step and registers combat events.

### 3.7 PACK records

`DiaryOfMine.esm` has 327 PACK records but only eleven distinct kinds:

| EditorID | FormID | Used by | Package conditions / content |
|---|---|---|---|
| DOM0ActorAliasPackageTemplate | 21B1B6 | template | tree of 3.5 |
| DOM1ActorAliasPackage001..032 | 21B1B7 (001) ... | alias package of thugNNN | none; target = thug_targetNNN |
| DOM1ActorAliasPackage001..032Override | 7D1142 (001) ... | override lists of thugNNN | `GetInFaction(DOMActionFighting) == 0` |
| DOM2ActorAliasPackage001..128 | 57B807 (001) ... | alias package of slaveNNN | none; target = slave_targetNNN |
| DOM2ActorAliasPackage001..128Override | 6FC596 (001) ... | override lists of slaveNNN | `GetInFaction(DOMActionFighting) == 0` |
| DOMFollowPlayerAndWait | C02C95 | `ActorUtil.AddPackageOverride(npc, pkg, 100, 1)` in `DOM_Core.NPCStartFollowMe / WaitHere / WaitSandbox:6334-6365` for NPCs that are NOT DoM actors | condition `DOMActionWaiting` OR `DOMActionFollowing` member; Sequence: Follow player (100 / 300) if Following; Wait if Waiting; else Sandbox |
| DOMBeTiedOrWait | F4B551 | `DOM_Interactor.TieupActor:792` (non-DoM NPC tied up) | Wait if in DOMActionTied, else Sandbox |
| DOMFamilyForceGreet | C263A1 | `DOM_Core.NPCStartForceGreet:8663`, priority 127 | vanilla ForceGreet template; its three package conditions still point at Dawnguard forms (`GetStageDone` on Dawnguard.esm|01909F stages 20 / 30, global DLC1HarkonTutorialForcegreet1 == 0) |
| DOMSitFollowWait | 39510A | template of the two Kimli packages | Sit if DOMActionTied, Follow by DOMFollowMode if Following, Sandbox if Waiting |
| DOMKimliSitCross | 36C902 | alias `Kimli` of DOM03Quest | — |
| DOMKimliSitCrossOverride | 85ED8B | override list DOMKimliSitCrossOverrideList (85ED8C) | 3 conditions |

The full per-number FormIDs are in `esm-forms.json`. The vanilla DoNothing package (Skyrim.esm|0654E2) is pushed
with `ActorUtil.AddPackageOverride(actor, DoNothing, 100, 1)` only while `DOM_Animator.LockActor(s):753-792`
holds actors for a paired animation, and removed at 915.

---

## 4. Tie up / untie

### 4.1 Items

| Use | Getter (`DOM_ZAZ`) | Form |
|---|---|---|
| default tie-up cuffs | `GetCuffsRope:841` | DOMCuffsRope (EB3554) |
| wrist rope for the walking "bound" offset | `GetWristRope:845` | DOMWristRope (EB8659) |
| gag | `GetGagCloth:907` | zbfGagCloth (ZaZAnimationPack.esm|002004) if ZaZ is loaded, else ArmorGag (Skyrim.esm|0F9670) |
| iron cuffs (forced for one pose) | `GetCuffsIron:860` | zbfCuffsIronBlack (ZaZAnimationPack.esm|003007), else PrisonerCuffs (Skyrim.esm|103941) |
| blindfold | `GetBlindfold0:935` | zbfBlindEyeMask03 (ZaZAnimationPack.esm|005010), else DLC1ClothesMothPriestBlindfold (Dawnguard.esm|0047DA) |
| yoke / armbinder | `GetYoke`, `GetArmbinder` | DOMYokeWood (08A50D), DOMWristArmbinder (08F60F) |

Cuff type is detected from worn keywords: DOMWornCuffsBack (EF02AC), DOMWornCuffsFront (EF02AA),
DOMWornCuffsBoxtied (EF02AD), DOMWornCuffsCrossed (EF02AB), DOMWornYoke (0760FD), DOMWornArmbinder (0853FE),
DOMWornWrist (D2D7F4). "Existing cuffs" are found by `FindCuffs:1542` / `GetEquippedCuffs:1565`: the armour in
slot 59 (mask 0x20000000) if it is a restraint, else the first restraint in the inventory.

### 4.2 Poses (Animations.json, section `animationsList`)

| Menu choice (`DOM_Keys.GetDOMTieupChoiceMenu:7712`) | JSON key | `animations1` | Script fallback |
|---|---|---|---|
| 0 kneeling (also the default when no pose is given) | DOMTiedUpKneeling | DOMZapWriPose06, 07, 08, 09, 10, DOMZapWriBleedoutIdle, DOMZazboundknees_Loop, DOMZazBitchLessonsKneeling_Loop | DOMZapWriPose06 |
| 1 standing | DOMTiedUpStanding | DOMZapWriPose01..05, DOMZapWriTurn01, IdleHandsBehindBack | IdleHandsBehindBack |
| 2 laying | DOMTiedUpLaying | DOMZapWriPose14, 15, DOMZazAPCAO310, DOMZazGirlStrugglingOnTheGround_Loop | DOMZapWriPose14 |
| 3 hogtied | DOMTiedUpHogtied | DOMZapWriPose11, 12, 13, DOMZazAPCAO051, 052, 055 | ZapWriPose11 |
| 4 hanging | DOMTiedUpHanging | DOMZazStruggleRope_Loop | DOMZazStruggleRope_Loop |
| 5 hands behind back | DOMTiedUpHandsBehindBack | IdleHandsBehindBack | — |
| 6 head down | DOMTiedUpHeadDown | (see JSON) | — |
| in bed (NPC asleep) | DOMTiedUpInBed | DOMZapBedTied, DOMZazAPBedBound01_Loop | DOMZapBedTied |

Selection inside an array (`DOM_Animator.GetPoseFromArray`): one entry -> that entry; `alwaysRandomizeAnimations`
or no mind -> random; otherwise `index = int(count / 20.0 * mind.GetPersonalityIndex())`, clamped. The value
"GS" is replaced by a random `GS<1..489>`.

Derived poses: `GetTieupStrugglePose:2109`, `GetTieupEnterPose:2140` ("DOMTieUpEnter" for the ZapWriPose family,
"IdleHandsBehindBack" for Pose03/04/05), `GetTieupExitPose:2175` ("DOMTieUpExit"), `GetTieupExteriorPose:2066`
(outdoors, `checkInteriorPosesToggle` default true: StruggleRope -> DOMZazGirlStrugglingOnTheGround_Loop, chain
poses -> DOMZazAPCAO312 / 313 / 314).

### 4.3 Tying a DoM actor

Entry: `DOM_Keys.DOMTiedUpByIndex:7759` or the capture dialogue -> `DOM_Actor.EnterTieUp:6824` ->
`EnterRestrainedBehaviour(akAbuser, "tied", cuffs, pose, "", "", "", need_cuff = true, do_anim_abuser):6719`.
`EnterChained` / `EnterRestrained` / `EnterJailRestrained` use the same function with behaviour "chained" /
"restrained" / "jail_restrained", `need_cuff` as passed and no abuser animation.

| Step | Effect |
|---|---|
| T1 | return if `is_on_duty` |
| T2 | `is_bounded = true`; `CalmActorFast`; `SetRestrained()`; `SetDontMove()` |
| T3 | cuffs: pose equal to "ZazAPCAO310" forces iron cuffs; else existing cuffs (`FindCuffs`) or DOMCuffsRope |
| T4 | different cuffs already equipped: `RemoveCuffs(akAbuser):6044` (unequip, remove all copies, hand them to the player when the abuser is the player) |
| T5 | `EquipCuffs:6006`: `AddItem(cuffs, 1, true)` if not owned; `EquipItem(cuffs, abPreventRemoval = true, abSilent = true)` |
| T6 | pose defaults (4.2); `SetPoseTied` stores quiet / struggle / enter / exit pose, pose id 1 |
| T7 | abuser: `akRef.SetLookAt(akAbuser)`; if not a group order and (abuser is an NPC or `doAnimPlayerTieup`, default true): abuser plays "IdleLockpick" (`Debug.SendAnimationEvent`; an NPC abuser is also `SetRestrained` / `SetDontMove`; the player only when `doPlayerIdle`, default true) |
| T8 | `SetBoundStatus:4790`: sets the `has_cuffs_*` flag matching the worn keyword (cuff factions of 3.3), then `Anim_IdleReset` |
| T9 | `mind.number_of_bondage += 1`; abuser Enforcer skill +0.5 |
| T10 | `behaviour = "tied"` -> state tied `StartBehaviour:19779` |
| T11 | abuser reset: NPC `SetRestrained(false)`, `SetDontMove(false)`, "IdleForceDefaultState" |
| T12 | `EquipInventoryNow(false)` |

State tied, `StartBehaviour`:

| Order | Effect |
|---|---|
| 1 | `canMove = false` (`SetRestrained`, `SetDontMove`); `canIdle = false` (DOMIdleNotAllowed); `is_restrained = true` (DOMHasRestrains) |
| 2 | `SetLookAtTarget:7116` (trainer, trainee, target alias, else `ClearLookAt`); `CalmActorFast`; `SetRestrained()` |
| 3 | pose id 1; `SetPoseStatus` -> `Anim_PoseByString(quietPose)` = `CalmActorFast` + `Debug.SendAnimationEvent(akRef, pose)` |
| 4 | `SetPoseMarkerAtPosition:18778`: `PoseMarker = akRef.PlaceAtMe(XMarker (Skyrim.esm|00003B), 1)`, `Enable()`, `akRef.SetVehicle(PoseMarker)` |
| 5 | `SetFactionRank(DOMActionTied, 1)` (chained 2, restrained 3) |
| 6 | arousal +15; `RegisterForAnimationEvent(akRef, "staggerStop")` and `"GetUpEnd"` |
| 7 | first `OnBehaviourUpdateGameTime` |

While tied: the pose is re-sent on OnLoad, OnCellLoad, location change and on the two animation events. The
game-time update (19814) switches between quiet and struggle pose and can break free (`RemoveCuffs`,
`EnterWait`, `mind.MakeRunAway`). If the cuffs are gone and none are found, the slave goes to follow or wait.
With `poseMoveToggle` (default false) each real-time update also does `akRef.MoveTo(PoseMarker)`.

Gag (`EnterGagged:6537` -> `EquipGag:5786`): `AddItem(gag, 1, true)`, `EquipItem(gag, true, true)`,
`has_mouth_gag = true` (DOMHasMouthGag, 69C237); diary note when there is no abuser.

Cuffed but walking (`EnterCuffed(akAbuser, type):6587`, only when `canMove`): type 0 back, 1 front, 2 crossed,
3 boxtied, 4 yoke, 5 armbinder. Back: equip DOMWristRope if the current cuffs have no wrist keyword,
`Debug.SendAnimationEvent(akRef, "offsetBoundStandingStartBack")`, `has_cuffs_back = true`. Boxtied uses
"offsetBoundStandingStartBoxtied". `Anim_BoundStop:8617` removes the cuffs and plays
`PlayIdle(OffsetStop (Skyrim.esm|08C0A0))`.

### 4.4 Untying a DoM actor

`DOM_Keys.DOMDoUntie:4530` -> `ExitTieUpIfTied(PlayerRef):6420` -> `ExitTieUp(akAbuser):6845` (needs
`is_restrained`):

| Step | Effect |
|---|---|
| U1 | `CalmActorFast(akRef)` |
| U2 | abuser present and behaviour is "tied": abuser plays "IdleLockpick" if `cuffs_material > 2` (iron / steel) else "BoundStandingCutNPC"; if DOMActionTied rank == 1 the slave gets the internal order Animate(exitPose) |
| U3 | `SetRestrained(false)`; `SetDontMove(false)` |
| U4 | gag, blindfold, cuffs are removed only when `removeGagToggle`, `removeBlindfoldToggle`, `removeCuffsToggle` are on — all default false |
| U5 | new behaviour: "follow_player" if the abuser is the player, "follow_trainer" if it is the trainer, else "wait" |

The setter then runs `tied.EndBehaviour:19949`: `ExitTieUpSoft` (unrestrain again), remove DOMActionTied,
`is_restrained = false` (DOMHasRestrains removed), unregister animation events and LOS. `SetPrevPoseState`
deletes the pose marker and, because cuffs are still worn, calls `Anim_IdleReset` for a moving behaviour, so the
slave follows with the bound-hands offset animation. The new state's `canMove = true` does
`SetVehicle(None)`.

### 4.5 Tying an NPC that is not a DoM actor

`DOM_Interactor.TieupActor:750`: witness check; unequip boots, shield, weapons, ammo, gloves; send the pose
animation event; `SetFactionRank(DOMActionTied, type)` (1 kneeling, 2 in bed, 3 laying);
`ActorUtil.AddPackageOverride(npc, DOMBeTiedOrWait, 100, 1)`; `EvaluatePackage()`; add and equip gag (optional)
and DOMCuffsRope; `SetRestrained(true)`; `SetDontMove(true)`. `UnTieActor:705` reverses it (unequips gag and
cuffs without removing them, removes the faction and the override, `SetVehicle(None)`, "IdleForceDefaultState")
and may make the NPC hostile.

---

## 5. Release / death

### 5.1 Call chain

- Freed or sold: `DOM_Actor.ReleaseOrDelete(is_freed):1296` -> `ExitCuffed(None)` (`Anim_BoundStop`) ->
  `behaviour = "do_nothing"` -> `CalmActorFast` -> mood, diary and external event -> for a devoted or content
  slave `SetPlayerPotentialFollower:1286` (add DunPlayerAllyFaction and PotentialFollowerFaction,
  CurrentFollowerFaction rank -1) and optionally a hug animation -> `DOM_Core.ReleaseAlias(self)`.
- Death: `DOM_Actor.OnDeath:1892` -> notification "<name> is dead" -> `DOM_Core.ReleaseAlias(self)`.
- Dead or disabled found by `ReCheck:586-593` -> same, only with `releaseDeadActors` / `releaseDisabledActors`
  (default false).

`DOM_Core.ReleaseAlias:3032` dispatches on factions that must still be present: DOMPlayerSlaveFaction ->
`ReleaseSlaveAlias:3047` -> (DOMSlaveManagerFaction rank <= 0) `DOM_SlaveManager.ReleaseAlias:485`;
DOMPlayerSlaverFaction -> slaver manager. The manager removes the actor from the slave cart (soft), resets the
"join" pointers, calls `DOM_Actor.DoClear()` and rebuilds the actor array (index factions of the remaining
slaves change).

After `ReleaseOrDelete`, a reluctant non-unique slave with DOMTrainSubmission rank >= `deleteActorThreshold` is
deleted: `RemoveFromAllFactions()`, `Disable()`, `SetCriticalStage(4)` (`DoDeleteActor:1363`).

### 5.2 `DOM_Actor.DoClear` (1275) — ordered

1. `DOM_Mind.BeforeClear:1234`
   - `should_fight_for_player = false` -> `SetCombatPackageOverride` (removes DOMActionFighting, re-adds
     dunPrisonerFaction for a slave);
   - unregister updates, combat events, mod events;
   - optional JSON export; `MakeSober`; arousal unlock (soft);
   - DOMHistoryFaction (73413C): freed slave -> 2 and DOMActorFamilyHistory (C1C19F) rank 5; slave -> 1; slaver
     that was a slave -> 3; slaver -> 4; player -> removed; PAH "has been slave" (soft);
   - training factions copied to PAH (soft);
   - actor values: confidence, assistance, morality <- the values saved in `SetPersonality`; aggression <- 1 if
     the saved value was >= 1, else 0;
   - `ClearExpression`.
2. `DOM_Actor.BeforeClear:1198`
   - unregister updates and mod events; clear friends, rivals, trainees, trainer;
   - alive: `behaviour = "do_nothing"`; dead: `behaviour = "dead"`;
   - drunk animation reset; leash removed; `target.Clear()`;
   - `ClearFactions:1161` — removes DOMActorFaction, DOMPlayerSlaveFaction, DOMPlayerSlaverFaction,
     DOMNotPlayerSlaveFaction, DOMNotPlayerSlaverFaction, DOMSlaveManagerFaction, DOMActorExcludedFaction,
     DOMActorExcludedDialogue, DOMBeingCaptured, DOMTobeComfortedFaction (2863A8), DOMFailedToFight (594D51),
     DOMFailedToPose (594D52), DOMActionWaiting, DOMIsNaked, DOMIsLeashed, DOMHasArmor (30C584),
     DOMHasBodyArmor (E39D3D), DOMHasShield (E39D3E), DOMHasWeapon (30C583), DOMHasJewelry (3BD90C), the ZaZ
     slave / slaver / gag-talk factions and PAH factions (soft);
   - diary closed; inventory bag emptied; tears, blush, drool, choke, spank, slap, brand and mark overlays
     removed;
   - `DOMEquip.RestoreOutfit:2853` (5.3); remove BardAudienceExcludedFaction;
   - `DOM_Core.ClearAliases:1548`: clears the actor from fSlave, the force-greet aliases, both EssentialRef
     aliases, rSlave / rFamily and the eight slave_select aliases;
   - alive: `canMove = true` (`SetRestrained(false)`, `SetDontMove(false)`, `SetVehicle(None)`),
     `canIdle = true` (DOMIdleNotAllowed removed). Dead: internal flags only.
3. `Clear()` on the alias — alias package, override lists and the Protected flag end here.

### 5.3 `RestoreOutfit`

Skipped when: the toggles forbid it (`restore_outfit_on_release` per actor, `restoreOutfitUnique` /
`restoreOutfitSpawn`, both default true), the actor is not an NPC, or another DoM actor shares the same
ActorBase. Outfit chosen: the saved `old_outfit`; if none, the base outfit; if still none or DOMNothingOutfit,
a vanilla outfit picked by DOMLoveDesire (5622FE) rank (FineClothesOutfit01 / 02VariantWithHat / JarlClothes) or
by DOMTrainResignation (BACA3F) rank (PrisonerOutfit, FarmClothesRandom, BanditArmorMeleeNoShieldOutfit,
HunterClothesRND). Then `SetOutfit(outfit)` and remove DOMNoOutfitFaction.

### 5.4 Not found in the release path (stays as changed by capture)

- Crime faction: never set back (`origCrimeFaction` is only used for alarms; the restoring call at 9450 is
  commented out). DOMNoCleanCrimeFaction stays.
- `IgnoreFriendlyHits(true)`, `SetNotShowOnStealthMeter(true)`, `SetFactionOwner(PlayerFaction)`.
- dunPrisonerFaction, DunPlayerAllyFaction, WINeverFillAliasesFaction, DLC1ThrallFaction, DOMShouldNotWearGear.
- DOMActorIndexFaction, DOMAliasIndexFaction, DOMActorGender, mood, trait, training, origin and lifestyle
  factions (kept on purpose so a re-capture reads them back).
- Removed enemy / guard / follower factions.
- Items: cuffs, gag and blindfold stay unless the remove toggles are on.

---

## 6. Dialogue gating facts

### 6.1 Quest-level dialogue conditions

| Quest | Conditions (QUST dialogue conditions) |
|---|---|
| DOM01 (000D61) — all player-facing branches | one OR block: in DOMActorFaction (58FC50) OR `IsUnique` OR in DOMTrainSubmission (BACA37) OR function 535 == 1 (`GetInfamyNonViolent` in the tool's table) OR in DOMPotentialSlaverFaction (1E368C) OR in DOMSlaveManagerFaction (A72998) |
| DOM02Topic (0ED87C) — the slave's spoken answers | `IsChild == 0` AND in DOMPlayerSlaveFaction (56C505) |

### 6.2 DOM01 branches (DLBR flags: 1 = top-level, 2 = blocking)

| Branch | Flags | Start topic / player line | Conditions shared by every response |
|---|---|---|---|
| DOM01SlaveNewArrival (5EAE7B) | 2 | "You're a slave now!" | in DOMPlayerSlaveFaction AND in DOMMoodJustCaptured (BACA2F) |
| DOM01SlaveIsFleeing (5F508B) | 2 | "It seems we got a runner!" | in DOMPlayerSlaveFaction AND `GetFactionRank(DOMActionFleeing) == 3` |
| DOM01DialogueSlaveInfoBranch (08FED2) | 1 | "Let's have a serious chat! [Info]" | in DOMPlayerSlaveFaction AND global DOM_DeactivateDialogueForDOM (C959E0) == 0; each response also needs one mood faction |
| DOM01DialogueSlaveOrder (EFA4AE) | 1 | "You'll do exactly what I tell you. [Orders]" | slave response: `IsChild == 0` AND in DOMPlayerSlaveFaction |
| DOM01DialogueSlavePraiseBranch (0A6C1A) | 1 | "Listen to me, slave. [Abuse]" | slave response: `IsChild == 0` AND in DOMPlayerSlaveFaction |
| DOM01SlaveOrderBranch (195166) | 1 | "Come here, slave! [Training]" | slave response: in DOMPlayerSlaveFaction AND `IsChild == 0` |
| DOM01DialogueSlaveJoinThug (24D4AC) | 1 | "Report to your new trainer!" | in DOMPlayerSlaveFaction, DOMSlaveHasTrainer (2523E7), not DOMActionTied, DOM_SlaverLoadSlave global |
| DOM01SlaveFollowTrainer (7F4871) | 1 | "Go with your trainer, now!" | DOMSlaveHasTrainer, not DOMActionTied, `DOMActionFollowing != 2` |
| DOM01SlaveSacrifice (AE201F) | 1 | "The time of your sacrifice has come!" | `GetFactionRank(DOMPromised) == 6` |
| DOM01SlaveSitOnMe (46EEDB) | 1 | "Best chair ever!" | `GetFactionRank(DOMActionPosing) == 30` |
| DOM01DialogueThugDataBranch (240E8B), DOM01DialogueThugOrderBranch (206DAA) | 1 | "[Manage]", "[Order]" | `GetFactionRank(DOMPlayerSlaveFaction) == 2` OR in DOMPlayerSlaverFaction |
| DOM01DialogueInfoBranch (0012C7) | 1 | "Let's have a serious chat. [Info]" (free NPCs) | NOT in DOMPlayerSlaveFaction, not in DOMActorExcludedDialogue, DOM_DeactivateDialogueForNPC == 0 |

The Orders / Abuse / Training topics also have responses for non-slaves (NOT in DOMPlayerSlaveFaction, not in
DOMActorExcludedFaction, relationship rank >= DOM_RelationShipClosenessValue (F78E5D, 2) or
DOM_RelationShipIntimacyValue (F78E5E, 3), sometimes a training faction >= DOM_TrainingThresholdLow).

### 6.3 Minimal sets

- **Slave topics appear at all:** DOMPlayerSlaveFaction (56C505) is sufficient for the [Orders], [Abuse] and
  [Training] top-level topics on a non-child actor. DOMActorFaction (58FC50) is what satisfies the DOM01 quest
  condition for a non-unique NPC (a unique NPC already passes through `IsUnique`); keep it, the scripts and 58
  conditions test it.
- **[Info] topic:** additionally one mood faction: DOMMoodAfraid (BACA29), Angry (BACA2A), Ashamed (BACA2B),
  Broken (BACA2C), Happy (BACA2D, rank 1 or 2), Inlove (BACA2E), JustCaptured (BACA2F), Loyal (BACA30), Neutral
  (BACA31), Sad (BACA32) or Shock (BACA33).
- **Freshly captured:** DOMPlayerSlaveFaction + DOMMoodJustCaptured selects the blocking "You're a slave now!"
  branch; the normal topics are reachable after `InformIsCaptured` removed DOMMoodJustCaptured.
- **The engine must allow dialogue:** `AllowPCDialogue(true)`, which `ResetDialogue` restores at the end of
  `AddActor`.
- **Spoken answers of the slave** (DOM02Topic): DOMPlayerSlaveFaction and not a child.

Tied versus not tied — no top-level branch tests DOMActionTied; it only switches sub-topics and answers:

| State | Faction state | Topics that need it |
|---|---|---|
| tied | in DOMActionTied (58AB49), any rank | DOM01SlaveNewKeepTied; one response of DOM01SlaveFollowTopic ("Follow me slave!"); the tied variants of the DOM02 mood and friend answers |
| not tied | NOT in DOMActionTied | DOM01SlaveFollowTopic (2 responses), DOM01SlaveStrip, DOM01DialogueSlaveSexWith, DOM01DialogueSlaveRapeOn, DOM01DialogueSex3 / Sex4, DOM01DialogueSlaveJoinThugTopic, DOM01SlaveFollowMasterTopic, the collide answers |

Other action factions in dialogue: DOMActionFollowing and DOMActionWaiting membership switches the
"Follow me" / "Wait here" / "back to your duties" lines; DOMAnimatingFaction (2E1E79) is tested by 68 INFOs.
DOMIdleNotAllowed, DOMIdleBoundedArms, DOMHasRestrains, DOMActionOnDuty, DOMActionInContainer and
DOMShouldNotWearGear are tested by no condition in the four DoM plugins.

---

## 7. Open questions / not determined

1. **Saved actor values are probably zero.** `LockActor` zeroes aggression / confidence / assistance / morality
   with `SetAV` in Capture, and only afterwards `DOM_Mind.SetPersonality:1074` saves `GetBaseActorValue` as the
   value to restore on release. If `SetAV` writes the base value, every actor captured through `Capture` is
   released with all four at 0. Not verified in game.
2. **Rank of DOMActorFaction.** It is set to 1 in `AddActor`, then `AddToFaction` is called again in
   `SetProperties`. Whether that resets the rank to 0 depends on the engine; only membership is ever tested.
3. **Spell types.** Whether the seven added spells are spells or lesser powers, and what their effects do, was
   not read (SPEL / MGEF data are not in the dumps).
4. **Alias and quest flag names** are decoded from memory of the xEdit tables; the raw values are exact.
5. **Function 535 in the DOM01 quest condition** is named `GetInfamyNonViolent` by `conditions_table.py`; the
   intent of that condition is unclear.
6. **Sandbox input** that varies with DOMWaitMode is a radius-typed value, but which Sandbox parameter it feeds
   was not decoded. Package and procedure flag words were not decoded either.
7. **DOMFamilyForceGreet** carries three conditions on Dawnguard forms (copied from a vanilla package). Whether
   it can ever run as intended was not checked.
8. **Paired capture animation.** `StartJSONAnimation` / `PlayJSONAnimations` / `EndJSONAnimation`
   (`DOM_Actor:7312-7560`) were not traced: marker placement, player control locking, camera and timers are
   still to be documented if NG keeps the animation.
9. **Dead-code looking conditions, reported as written:**
   - `EnterRestrainedBehaviour:6790` sends the enter pose only when it is an empty string, so it never plays.
   - The forced-iron-cuffs test compares with "ZazAPCAO310" while the JSON name is "DOMZazAPCAO310".
   - `GetTieupStrugglePose` builds "ZapWriStruggle" + the pose name from character 10, which for
     "DOMZapWriPose06" gives "ZapWriStruggleose06".
   - An empty pose in flee_and_cower is replaced by the literal "Anim_BleedOutStart" and sent as an animation
     event.
10. **DOMActorAlreadyCleaned (BB1B42)** is added only in `DOM_Actor.ReCheck:559`, not during capture, so a
    freshly captured actor is not in it until a re-check runs.
11. **Renaming of spawned NPCs** happens only inside the clone path. Without cloning, NG needs its own decision
    on names and on what happens to respawning leveled references.
12. **`DOMBootstrap`**: handlers exist on every actor and mind, but no DoM script calls `SendBootstrapEvents`.
13. **Mood after capture.** `mind.ResetMood` -> `ChooseMoodSpontaneous` decides the mood faction after the
    dialogue; the formula was not analysed (out of scope).
14. **Update loops.** The per-state `OnBehaviourUpdate` / `OnBehaviourUpdateGameTime` bodies were read only for
    flee_and_cower, running_away and tied.
