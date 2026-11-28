# Slave panel port - notes

Port of the slave panel (SKSE Menu Framework / ImGui) from the old plugin (`DoM_Framework\src`, namespace `DOMFW`)
into Chains of Dominion. Builds (`tools\build.ps1` -> `BUILD OK`). **Nothing was run in game.**

## Files

New:

| File | What |
|---|---|
| `src\PanelModule.h/.cpp` | `CoD::PanelModule::{Define, Install, Tick, OnGame}`: owns the settings, calls the legacy modules |
| `src\legacy\Panel.h/.cpp` | the three plates, the folded HUD line, the knocked-out menu (drawing code unchanged) |
| `src\legacy\Actions.h/.cpp` | action table, request queue, the native router |
| `src\legacy\Slave.h/.cpp` | `Slave::View` snapshot, read from the registry |
| `src\legacy\LoreGuard.h/.cpp` | ported as is (no Papyrus dependency); one log string reworded |
| `PORT-NOTES.md` | this file |

Changed: `src\main.cpp` only (five lines, below). No other existing file of `src\` was touched and no function was
added to an existing module.

## Lines to merge into `src\main.cpp`

```cpp
#include "PanelModule.h"                 // with the other includes

// StartTicker(), in the tick lambda, after SceneGuard::Tick(seconds);
						CoD::PanelModule::Tick();

// OnGame(bool a_loaded), after Babo::Recover(true);
		CoD::PanelModule::OnGame();

// OnMessage, kDataLoaded, after CoD::Status::InstallMenu();
			CoD::PanelModule::Install();

// SKSEPluginLoad, after CoD::Captivity::Define(); (before the Papyrus registration)
	CoD::PanelModule::Define();
```

## Settings (page "Chains of Dominion", section "Slave panel")

The setting keys are global in `CoD::Settings`, so they carry a `Panel` prefix like the other modules' keys
(`CaptureX`, `StruggleX`); the labels are the old INI names.

| Key | Label | Type, default | Live? |
|---|---|---|---|
| `PanelEnabled` | Enabled | bool, 1 | yes |
| `PanelScale` | Scale | float 0.6..2.0, 1.0 | yes |
| `PanelHideDialogue` | Hide the game's dialogue window | bool, 1 | off: at once; on: after a restart (the `DialogueMenu::PostDisplay` hook is installed at kDataLoaded only when Enabled and HideDialogue are both on) |
| `PanelToggleKey` | Fold / unfold key | key, 0x3E (F4); -1 = not bound | yes |
| `PanelPauseGame` | Pause the game (not used) | bool, 0 | ignored, exactly as in the old plugin: the windows are blocking SMF windows, the pause is SMF's own FreezeTimeOnMenu |
| `PanelKnockoutMenu` | Knocked-out menu | bool, 1 | yes |

The values are read on the main thread every tick (`PanelModule::Tick` -> `Panel::Configure`) and kept as atomics,
because the render and input callbacks read scale, key and the knocked-out switch.

## What changed against the old sources

**Slave** - `behaviour` is `CoD::Registry::Find(actor)->behaviour` spelled as DoM's strings (None `do_nothing`,
Tied `tied`, Chained `chained`, Restrained `restrained`, Follow `follow_player`, Wait `wait`, Sandbox `wait_sandbox`,
Fleeing `flee_and_cower`; Pose / Work / Caged / Bagged fall back to `Registry::Name`). `IsPlayerSlave` = alive and
`CoD::Registry::IsCaptive`. `NeedsEscapeDialogue` = in `DOMActionFleeing` or registry behaviour Fleeing.
`gag` / `blindfold` are worn keyword OR the sheet's `DOMHasMouthGag` / `DOMHasBlindfold`. `LogUntieState` removed
(it only read Papyrus variables). No `FindBoundObject` / `GetVariable` / `GetProperty` left.

**Actions** - removed: the wheel-choice queue and every Papyrus native (`BeginPanelAction`, `HasMenuChoice`,
`TakeMenuChoice`, `GagRemovalAllowed`, `HasClothesToWear`, `IsGettingUp`, `WakeKnockedOut`, `Begin/EndCaptureControls`,
`IsReady`, `RegisterPapyrus`), `CallKnockedOut`, `WakeKnockedOutNow`, the calls into `Bag`, and **all** movement-control
helpers (`HoldMovementNow`, `ReleaseNativeHold`, `ResumeControls`, `Save/Load/Revert` of the `CTRL` co-save record):
nothing in the new tree calls them, `Capture.cpp` holds the player's movement itself. Kept: the table, `Request` ->
main-thread queue -> run after the dialogue closed (3 s limit), the Amputator actions and their "one call in flight"
state (new: given up after 20 s if Amputator never answers, so the panel cannot stay hidden for good).
`Dispatch` is now a route table `(function name, first choice) -> lambda` (`FindRoute` in `Actions.cpp`).
New field `Action::ported`, set from the router when the table is built; `Actions::Blocked()` answers
"Not ported yet" for an action without a route.

**Panel** - drawing code as it was. Changed: settings (above); icon path
`Data/Interface/ChainsOfDominion/icons/{}.png`; `Run`, `Button`, `Toggle` and the option chips ask `Actions::Blocked`
(a not-ported action is greyed whatever its state, its tooltip says "Not ported yet", a click shows that as the toast);
the tooltip line about Diary of Mine's wheel is gone; the knocked-out menu calls `Actions::RunKnockedOut` (router ->
`CoD::Knockout::Choose`); `Render` closes a panel whose snapshot belongs to a world that is being unloaded; the
registry is no longer read in the input callback (the menu's "own slave / tied" facts are filled in by the `Refresh`
queued on the main thread); UI texts no longer name Diary of Mine. Both SMF windows are always registered so that
Enabled / KnockoutMenu work without a restart.

## Router: what runs natively

Meaning of each wheel index was read from `DoM_Framework\papyrus\src\DOM_Keys.psc`.

### Panel table - 22 actions routed

| Action id(s) | Old path in DOM_Keys | Native call |
|---|---|---|
| `dist_follow_tight/close/near/long` | `DOMDoFollowMenu`, wheel 0..3 -> `DOM_Actor.SetFollowMode(i)` | `Captivity::SetFollowMode(actor, i)` |
| `dist_wait_tight/close/near/long/far/veryfar` | `DOMDoWaitMenu`, wheel 0..5 -> `DOM_Actor.SetWaitMode(i)` | `Captivity::SetWaitMode(actor, i)` |
| `inventory` | `DOMDoOpenInventory` | `Captivity::OpenInventory` |
| `tie_up` | `DOMDoTieUpMenu` 0 -> `DOMTieUp` -> pose wheel -> `DOMTiedUpByIndex` | `Captivity::TieUp` (kneeling, or the pose already on the sheet) |
| `chains` | `DOMDoTieUpMenu` 1 -> `DOMChains` -> pose wheel | `Captivity::Restrain(actor, "DOMTiedUpChained", 0, true)` |
| `post` | `DOMDoTieUpMenu` 2 -> `DOMPost` -> pose wheel | `Restrain(.., "DOMTiedUpPost", 0, false)` |
| `cage` | `DOMDoTieUpMenu` 3 -> `DOMCage` -> pose wheel | `Restrain(.., "DOMTiedUpCaged", 0, false)` |
| `cross` | `DOMDoRestrainMenu` 4 -> `DOMCross` -> pose wheel | `Restrain(.., "DOMTiedUpCross", 0, false)` |
| `pillory` | `DOMDoRestrainMenu` 5 -> `DOMPillory` -> pose wheel | `Restrain(.., "DOMTiedUpPillory", 0, false)` |
| `wheel` | `DOMDoRestrainMenu` 6 -> `DOMWheel` -> pose wheel | `Restrain(.., "DOMTiedUpWheel", 0, false)` |
| `gag` | `DOMDoTieUpMenu` 5 -> `DOMDoPlugsMenu` 0 -> `DOMDoGag` (on, or off when one is worn) | `Captivity::SetGag(actor, !view.gag)` |
| `blindfold` | `DOMDoTieUpMenu` 6 -> `DOMDoBlindfoldMenu` (0..5 a blindfold or hood, 6 remove) | `Captivity::SetBlindfold(actor, !view.blindfold)` |
| `untie` | `DOMDoUntie` -> `DOM_Actor.ExitTieUpIfTied` | `Captivity::Untie` |
| `release` (**new button**, Restrain tab, "Set free", asks for confirmation) | none in the old panel (DoM: dialogue -> `DOM_Actor.ReleaseOrDelete`) | `Captivity::Release` |

Command bar (5 routed): `cmd_follow` (`DOMDoFollowMe` -> `SetBehaviour(Follow)`), `cmd_wait` (`DOMDoWaitSandbox` ->
`SetBehaviour(Sandbox)`), `cmd_stand` (`DOMDoStandStill` -> `SetBehaviour(Wait)`), `cmd_tie` (`DOMDoTieUpMenu` 0 ->
`TieUp`), `cmd_untie` (`DOMDoUntie` -> `Untie`).

Knocked-out menu (router function `"KO"`, 4 routed): 0 Enslave -> `Knockout::Choose(Enslave)`, 1 Tie up ->
`Knockout::Choose(TieUp)`, 4 Wake up -> `Knockout::Choose(WakeUp)`, 5 Untie (**new**: shown in place of "Tie up" when
the NPC is in `DOMActionTied` and is not a captive) -> `Captivity::UntieStranger(actor, false)`. Search, Finish off
and Leave are done by the panel itself, as before.

Body tab (14 actions, unchanged): `AMP:cut:<limb>:<rank>` x12, `AMP:fit`, `AMP:heal` -> Papyrus `AmputatorNG.*` by name.

### Deliberate differences of the routed actions (Diary of Mine asked one more wheel; that wheel does not exist)

- `tie_up`, `cmd_tie`, `chains`, `post`, `cage`, `cross`, `pillory`, `wheel` were "More" buttons (last choice = the pose,
  from DoM's wheel). They are plain buttons now. Rope: `Captivity::TieUp` has no pose parameter. Furniture: pose index
  0 of the list. The tooltips say that the pose cannot be chosen yet. The router already passes a second choice of the
  table through as the pose index (`Action::choices[1]`), so pose buttons can be added to the table without new code
  for the furniture; the rope needs a pose parameter on `Captivity::TieUp` (or the private `PoseByIndex`).
- `gag` ("Gag and plugs" before) and `blindfold` are switches now: default gag / default blindfold on or off. Ball gag,
  ring gag, bit, both plugs, the choice of blindfold / hood and "random" are not ported.
- The distance chips do not show the current mode (they never did), and `SetFollowMode` / `SetWaitMode` print no HUD
  line (the DOM_Actor shims do); the panel's own toast names the choice.

### Not ported yet - 58 panel actions (greyed, tooltip "Not ported yet")

| Tab | Action ids | Old path |
|---|---|---|
| Orders (8) | `come_here`, `look_at_me`, `turn_around`, `follow_actor` | `DOMDoUpkeeping` 3 / 1 / 2 / 4 (`Interact_ComeHere`, `Interact_LookAtMe`, `Interact_TurnAround`, `DOMDoFollowTarget`) |
| | `order_to` | `DOMDoFavor` |
| | `pose`, `sexy_pose` | `DOMDoPoseMenu`, `DOMSexyPoseMenu` |
| | `walk_on_four` | `DOMDoWalkOnFour` |
| Nature (7) | `respectful`, `silent`, `fight_for_me` | `DOMDoBeRespectful`, `DOMDoBeSilent`, `DOMDoFightForMe` |
| | `read_personality`, `read_feelings`, `read_mood`, `read_status` | `DOMDoStatusMenu` 0 / 1 / 2 / 3 |
| Clothes (8) | `naked`, `wear_armor`, `hold_weapons` | `DOMDoClothesMenu` 4 / 7 / 6 |
| | `rip_off`, `rip_off_all`, `order_strip`, `strip_all`, `re_equip` | `DOMDoClothesMenu` 0 / 1 / 2 / 3 / 5 |
| Restrain (2) | `cuffs` | `DOMDoTieUpMenu` 7 -> `DOMDoCuffsMenu` |
| | `bag` | `DOMDoPutInBag` |
| Treat (11) | `punish`, `threaten`, `insult`, `praise`, `comfort`, `flatter`, `promise` | `DOMDoAbuseMenu` 0 / 3 / 2 / 4 / 5 / 6 / 7 |
| | `bathing`, `drink`, `mark`, `brand` | `DOMDoAbuseMenu` 1 -> `DOMDoUpkeeping` 0 / 5 / 6 / 7 |
| Labour (8) | `work_sweep`, `work_mine`, `work_wood`, `work_cook`, `work_forage`, `work_harvest`, `work_create`, `jail` | `DOMDoStatusMenu` 7 -> task menu 0..7 |
| Train (5) | `attention`, `kiss`, `inspect`, `masturbate`, `climax` | `DOMDoTrainingMenu` 4 / 5 / 6 / 7 / 3 |
| Intimacy (2) | `sex`, `rape` | `DOMDoTrainingMenu` 2 / 1 |
| Group (7) | `all_orders`, `all_status`, `all_treat`, `all_train`, `all_clothes`, `all_upkeep`, `all_attention` | `DOMAll*Menu` |

Command bar, not ported (2): `cmd_strip` / `cmd_dress` (`DOMDoClothesMenu` 4), `cmd_bag` (`DOMDoPutInBag`).

Knocked-out menu, not ported (2): "Put in a sack" (2), "Hire" (3) - greyed in the menu. `CoD::Knockout::Choose` itself
answers both with "not part of this build yet"; when it gets real code, add the two rows to the `"KO"` routes in
`Actions.cpp` and they light up.

If an action without a route is requested all the same: `CoD::Notify("<label>: not ported yet")` and one log line
`actions: <id> (<function>) was requested and is not ported yet - nothing done`.

### Totals

| | routed natively | Amputator (as before) | not ported yet |
|---|---|---|---|
| Panel tabs (94 actions) | 22 | 14 | 58 |
| Command bar (7 distinct) | 5 | - | 2 |
| Knocked-out menu (9 rows incl. Untie) | 4 (+3 done by the panel: Search, Finish off, Leave) | - | 2 |

`PanelModule::Install` logs the tab numbers once at start-up (`actions: N panel action(s) run natively ...`).

## Open points / not sure about

1. **Setting keys** have the `Panel` prefix (`PanelEnabled` ...) instead of the bare INI names, to stay unique in the
   global key table. Rename in `PanelModule.cpp` (`Define` and `Read`) if bare names are wanted.
2. **"Set free"** and the knocked-out **"Untie"** are additions to the old UI (the task named release and untie as
   routes; the old table had neither). `release` has no icon file yet (FontAwesome glyph f3c1 as a stand-in).
3. **Furniture pose 0 / rope default pose**: see above. Whether "first pose of the list" is what is wanted until a pose
   picker exists is the owner's call; the alternative is to grey these seven buttons too.
4. **Icons** are now looked up in `Data\Interface\ChainsOfDominion\icons\`; the PNG files of the old mod have to be
   shipped under that folder (not part of this source tree).
5. **Thread of the SMF input callback**: the old code called it the main thread and read factions there. The port
   keeps engine-only reads there (crosshair, life state, IsEssential) and moved the registry reads to a queued
   `Refresh`. For one frame after the menu opens "Finish off" may be offered on one of your own slaves; `FinishOff`
   re-checks on the main thread and refuses.
6. **No Reset at kPreLoadGame** (only the four hooks were allowed): the ticker stops while the world is not ready, so
   `Render` itself drops a panel whose snapshot is from the old world, and `OnGame` resets the rest. A request queued
   in the old world is dropped by its epoch.
7. `Knockout::Choose(TieUp)` ties with a gag (`TieStranger(target, true)`) and does not wake the NPC first, unlike the
   old Papyrus path (`WakeKnockedOutActor` before the tie-up). That is the new API's behaviour, not changed here.
8. `LoreGuard::Tick` runs on the 100 ms ticker as before (four form lookups per tick until every line is guarded
   or known to be absent; a guarded line is re-checked each tick).
