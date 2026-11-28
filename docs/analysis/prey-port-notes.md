# Predator's eye - port notes

Port of `DoM_Framework\src\Prey.cpp/.h` (namespace `DOMFW::Prey`, log prefix `prey:`) into Chains of Dominion.
Compiled only (`tools\build.ps1` -> `BUILD OK`). Nothing was run in game.

## Files

New:

- `src\legacy\Prey.h`, `src\legacy\Prey.cpp` - the eye itself
- `src\PreyModule.h`, `src\PreyModule.cpp` - `CoD::PreyModule::{Define, Install, Tick, OnGame}`, thin wiring
- `PORT-NOTES.md` - this file

Changed:

- `src\main.cpp` - five added lines (below). No other existing file was touched; no function was added to any of them.

## Lines to merge into `src\main.cpp`

1. Include, after `#include "legacy/Forms.h"`:

   ```cpp
   #include "PreyModule.h"
   ```

2. `StartTicker()`, after `CoD::Captivity::Tick();`:

   ```cpp
   CoD::PreyModule::Tick();
   ```

3. `OnGame()`, after `CoD::Struggle::OnGame();`:

   ```cpp
   CoD::PreyModule::OnGame();
   ```

4. `OnMessage()` / `kDataLoaded`, after `CoD::Capture::Install();`
   (must stay after `CoD::Settings::Load()` and `DOMFW::Forms::Load()`):

   ```cpp
   CoD::PreyModule::Install();
   ```

5. `SKSEPluginLoad`, after `CoD::Captivity::Define();` (before `Register(CoD::Shim::Register)`, and before `Settings::Load`):

   ```cpp
   CoD::PreyModule::Define();
   ```

## Assets

The eye loads nothing from `Data/Interface/...` (the old one did not either). It needs two fonts by name through
SKSE Menu Framework:

- `Data/SKSE/Plugins/Fonts/Cinzel-SemiBold.ttf` (+ `Cinzel-OFL.txt`, its licence) - the inner voice. The old mod
  "Diary Of Mine Framework" shipped both in `SKSE\Plugins\Fonts\`; Chains of Dominion has to ship them too.
- `fa-solid-900` - the eye / eye-slash / moon glyphs; part of SKSE Menu Framework itself.

Without the Cinzel font SKSE Menu Framework leaves its default font in place; without SKSE Menu Framework there is no
mark at all (the witness check still works).

## Settings (page "Chains of Dominion", section "Predator's eye")

| Key | Old INI key | Default | Range |
|---|---|---|---|
| `PreyEnabled` | `[Prey] Enabled` | on | |
| `PreyAlways` | `[Prey] Always` | off | |
| `PreyMaxDistance` | `[Prey] MaxDistance` | 600 | 100..3000 |
| `PreyScale` | `[Prey] Scale` | 1.0 | 0.5..3 |
| `PreyVoiceSeconds` | `[Prey] VoiceSeconds` | 4 | 0..30 |
| `PreyPosX` | `[Prey] PosX` | 0.5 | 0..1 |
| `PreyPosY` | `[Prey] PosY` | 0.115 | -0.05..1 (below 0 = under the crosshair) |

They are read on every tick, so a change in the menu shows at once. Settings of other modules that the eye reads:
`AlarmToggleWitness`, `AlarmToggleAbduction` (the same ones `Capture.cpp` reads).

`[PreyVoice]` texts are constants in `Prey.cpp` (`BandLine`, `kOutcomeLine`) with the old English defaults.

## How the outlook is drawn

`CoD::Capture::Peek(target)` -> the old picture (the drawing code in `Render` is unchanged apart from taking scale and
position from the snapshot):

| Outlook | Ring | Icon | Voice line (old band) |
|---|---|---|---|
| not possible | empty | eye by detection | `reason`, first letter upper-cased, in the "bad" colour |
| certain, Unconscious | full, pulsing | moon | Unconscious / Defeated (Acheron or bleedout) |
| certain, Wounded | full, pulsing | moon | Defeated |
| certain, Asleep | full, pulsing | moon | Asleep |
| certain, FromBehind | full, pulsing | eye-slash / eye | Unseen (AlarmOff when the alarm setting is off) |
| certain, Trusting | full, pulsing | eye | Lover |
| by force, weak enough (chance 1, no reason) | full | eye | Opening ("Capture!"); pulsing when there is no struggle mod |
| by force, the target sees the player | filled by the chance | eye (red in combat) | Combat / High / Mid / Low |
| a witness would see it | empty | as above | Watched |
| attempt in progress (`InProgress()`) | full, pulsing | red eye | none until the outcome |

Chance of the "sees the player" row: `Outlook.chance`. Only when the target already has the personality faction
(`DOMHasPersonality` rank >= 1) the old refinement is applied: `s + (1 - s) * Overwhelm(...)` with `s = Outlook.chance`
(that is the Predator skill share, as before). Nothing asks for a personality to be generated.

Outcome listener: `captured` -> the ring bursts, "Got you, {name}."; a failure -> the links scatter and the line for
`sees you coming` / `a witness saw it` / `broke free of the struggle` / `the victim died`, anything else (today:
`could not be enslaved`) -> "It went wrong. {name} slipped away.". The strings are matched literally against
`Capture.cpp` - if they are reworded there, `OutcomeOf` in `Prey.cpp` has to follow (an unknown string only falls
back to the generic line).

## Witness check

`CoD::Capture::SetWitnessCheck` gets the old one-frame cell walk (`Witnesses` in `Prey.cpp`): NPCs of the player's
cell with the victim's crime faction or a relationship record with the victim, that have line of sight to the player.
Excluded: dead, ghost, unconscious, asleep, paralysed, DoM actors, followers (`PlayerFollowerFaction`), the player's
lover unless family of the victim; a tied-up member ends the search with nobody; a victim that is the player's lover
with submission >= 84 has no witnesses. The eye uses the same function (at most twice a second, only while the mark
is wanted, and only when Capture would ask: `AlarmToggleWitness` on and the outlook is not Trusting).

Added on top of the old native list, because `DOM_Keys.isRescuedByWitness` used to run them itself after the native
call and that script is gone: `DOMActorExcludedFaction`, `DOMActorInTransfer`, a registry captive.

## Dropped, and why

- `RegisterPapyrus` and all natives (`PreyRoll`, `PreyReport`, `PreyOutcome`, `WitnessCandidates`, `PlayerWeaponAway`,
  `CaptureOpening`), `DOMFWReadPrey` dispatches, `FindBoundObject` / `GetProperty` reads of DOM_Keys - no Papyrus.
- The kept rolls (`RollFor`, `[Prey] RollSeconds`) - Capture keeps its own roll per target.
- Reports from Papyrus (relationship rank, Predator skill, detection, alarm toggle) - all inside `Peek`; the
  relationship rank for the personality math and the lover exemption is read natively.
- Reading the abduction / favor / modifier keys, `HandlePress`, `[Prey] Instant`, the prediction at the key press,
  `Actions::HoldMovementNow` / `ReleaseNativeHold` - Capture binds the key and holds the controls.
- `TargetLock::Hold` / `Release` and the `Capture::BlockedBy` (SceneGuard) test - Capture does both itself; "another
  scene holds you" arrives as `Outlook.reason`. `Prey.cpp` therefore includes neither `TargetLock.h` nor `SceneGuard.h`.
- The opening (`[Prey] OpeningHealth / OpeningSeconds / OpeningStagger`, stagger tracking) - `CaptureOpeningHealth`
  in Capture; the eye only shows it.
- `CertainPrey`, `NoteCaptureBegan` - their callers (old Struggle, old Actions) do not exist; Capture logs its timing.
- Band "Unknown" ("I can't read {name} yet.") - nothing reads a personality any more, the chance is always known.
- Outcome lines Busy / Follower / Slave / Excluded / Forbidden / Invalid / StillDown - these were refusals; a refusal
  now is `Outlook.reason` on the mark, and a refused key press never reaches the outcome listener.

## Decisions worth a second look

1. **Menus.** The old `UI::GameIsPaused()` test is replaced by `CoD::Input::GameAcceptsKeys()` (named menus) plus the
   old DialogueMenu / CursorMenu test, because `Input.cpp` says GameIsPaused is always true in this load order.
2. **Attempt in progress.** The old eye had no such state (it predicted at the key press). It is drawn with the old
   parameters only: full pulsing ring, red eye. The struggle QTE is a `CustomMenu`, for which `GameAcceptsKeys()` is
   false, so while an attempt runs only dialogue and a cursor hide the mark.
3. **Who gets a mark.** As before: NPCs only (`ActorTypeNPC`), no children, no dead, none of the player's slaves
   (plus: no registry captive). Capture can also take animals / creatures / undead - they get no mark.
4. **Tied-up witness.** "A tied-up member ends the search" is the old HUD rule and is now also the capture's rule.
   DoM's Papyrus walked the list from the end and could find a seeing witness before it reached the tied one.
5. **Witness alarm.** DoM made the witness itself send the assault alarm; `Capture.cpp` lets the victim do it. Not
   changed here.
6. **Peek vs Try with the abduction alarm off.** `Peek` reports `certain` for a target taken from the front with
   `AlarmToggleAbduction` off, while `Try` classifies it `ByForce` and starts a struggle when the QTE mod is there.
   The eye then shows certain prey and logs `prey: the eye showed certain prey ... but the attempt ended ...` if the
   struggle is lost. That is in `Capture.cpp`, not changed here.
7. **Loading screens.** `Render` returns while `WorldSession::ready` is false (the ticker does not run then, so the
   last picture would otherwise stay on screen).
