# DOM Chains of Dominion 0.9.0 (beta)

Diary of Mine 8.5.6f on one native SKSE plugin. All of Diary of Mine's content - dialogue, voice, AI packages,
items, animations - is kept as it is; the work its Papyrus scripts did (4931 functions: capture, slaves, minds and
traits, training, punishment and praise, the diary, sex scenes, slavers, bathing and the rest) is done inside one
SKSE plugin. This archive includes Diary of Mine 8.5.6f itself, so it is a single install.

This is a beta: everything is ported, and it has been played, but expect rough edges and report them.

## What is different from Diary of Mine

- No Papyrus load: no script lag, no frozen stacks, captures take seconds, not 10-20 s.
- A captured NPC stays the same NPC: no clone is made, nothing is written to a base record shared with other NPCs
  (no more bandits losing their clothes), and a cell reset does not replace the captive.
- Over 200 bugs of the original scripts are fixed along the way.
- All of Diary of Mine's settings are in SKSE Menu Framework (section Chains of Dominion), with search.
- The slave panel: talk to one of your slaves and a panel of orders opens beside the dialogue (F4 folds it).
- The predator's eye: a small mark on the NPC under the crosshair shows how an abduction would go - certain prey,
  the chance when the target sees you, a witness nearby, or why it is not possible.
- Witnesses (the victim's faction and family who see you) stop an abduction.
- Captives are kept in the SKSE co-save.

Keys (changeable in the settings): abduction H, slave inventory O.

## Requirements

- Skyrim Special Edition **1.6.1170** (no other game version is supported), SKSE 2.2.8, Address Library
- PapyrusUtil SE
- powerofthree's Papyrus Extender
- powerofthree's Tweaks (without it followers and running SexLab scenes are not recognised - see Known issues)
- SKSE Menu Framework 3
- Open Animation Replacer 3
- Pandora, Nemesis or FNIS - **run it after installing**, or none of Diary of Mine's animations will play
- Microsoft Visual C++ 2015-2022 Redistributable (x64), usually already installed

## Recommended

- SkyUI and UIExtensions (order wheels; without UIExtensions they fall back to message boxes)
- Flash Games - Struggling QTE (a conscious victim struggles)
- Baka Motion Data Pack (a victim taken from behind or asleep falls to the ground)
- Diary of Mine High-Res VoicePack with its additional file "Voice Gaps" (dwemermods.com/mods/5445) - in Diary
  of Mine itself almost every line is silent
- SexLab P+ or OStim Standalone (sex scenes), ZaZ Animation Pack and Devious Devices (gags, restraints),
  Leash Framework, Lacrima (tears), Amputator Framework Reborn, Acheron, Knockout Extensions,
  True Directional Movement, BaboDialogue, SexLab Hentai Harassment, Vitals HUD 1.4+, bathing mods.
  Each of them only switches on the matching part of Diary of Mine; nothing breaks without them.

## Installation

1. Remove the original Diary of Mine, Diary Of Mine Framework and Diary Of Mine - Patches if you have them.
2. Install this archive with your mod manager. Options:
   - **Farmhands** - hire farmhands and a steward for the Creation Club "Farming" farm (needs
     `ccvsvsse004-beafarmer.esl`);
   - **Sexy Bandit Captives** - needs Sexy Bandit Captives, SexLab and SexLab Aroused;
   - **Farengar's Study** - a few objects in Dragonsreach and a short dialogue with Farengar.
3. Run Pandora / Nemesis / FNIS.
4. **Start a new game.** Saves made with the original Diary of Mine are not supported.

Not included from the original archive: Diary of Mine's script sources (they do not match this mod's scripts),
the Paradise Halls and Fellglow camp plugins, and Diary of Mine's copy of the SlaveTats menu script.

## Known issues (0.9.0)

- Without powerofthree's Tweaks the plugin cannot find three factions and the voice types by name: followers are
  not recognised, the "in a SexLab scene" check does not work, and struggle sounds use the common set. Install Tweaks.
- Leash Framework: putting a slave on a leash logs a Papyrus error (wrong number of arguments); following on the
  leash may not work.
- Without Baka Motion Data Pack a victim taken from behind or asleep stays standing.
- In the back-choke punishment the two actors can stand too far apart.

## Files

- `SKSE\Plugins\ChainsOfDominion.dll`, `SKSE\Plugins\ChainsOfDominion\*.json`
- `Scripts\*.pex` - replace Diary of Mine's scripts with the same names
- `Interface\ChainsOfDominion\icons\*.png`, `SKSE\Plugins\Fonts\Cinzel-SemiBold.ttf` (SIL Open Font License)
- `meshes\actors\character\animations\OpenAnimationReplacer\ChainsOfDominion_Modesty\` - modesty animations
- Your settings: `SKSE\Plugins\ChainsOfDominion\Settings.user.json` (written by the game)
- Log: `Documents\My Games\Skyrim Special Edition\SKSE\ChainsOfDominion.log` - attach it to bug reports

## Credits

Diary of Mine by TAK and contributors - all dialogue, voice and content this mod runs on.
CommonLibSSE-NG, SKSE Menu Framework, PapyrusUtil, powerofthree's plugins, Struggling QTE - by their authors.

Modesty animations (a naked or topless slave covers herself while standing, walking and running):
Kahvipannu84's Dynamic Feminine Female Modesty Animations, based on Gunslicer's animations - used with permission.
The conditions are this mod's own: they work with or without Dynamic Modesty installed, and need Open Animation
Replacer.
