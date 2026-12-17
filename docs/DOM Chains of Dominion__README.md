# DOM Chains of Dominion 0.9.1 (beta)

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
  Leash Framework, Lacrima (tears; with SlaveTats also red eyes), Amputator Framework Reborn, Acheron,
  Knockout Extensions, True Directional Movement 2.2.7+, BaboDialogue, SexLab Hentai Harassment, Vitals HUD 1.4+, bathing mods.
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

## Changes

0.9.1
- Crash fix: abduction with True Directional Movement older than 2.2.7 crashed the game. The target lock is now
  released only by TDM 2.2.7 or newer; older versions are left alone.
- SexLab P+: when no animation matches all the tags of a scene, the tags are relaxed step by step (first the ones
  the mod adds itself, such as Lesbian and femdom, then the chosen act, then all) instead of running the scene
  without animations. An aggressive scene stays aggressive while an aggressive animation exists for the actors.
  Fixes scenes started from the slave panel between a female player and a female slave.
- Kinky choices (Doggy, Cowgirl, Standing, Holding, Rough, Bound, Handjob, Boobjob, Creampie, Facial, In Mouth,
  Footjob, Fisting) now reach the scene; before, the scene ignored them. Each kink is one tag now (Diary of Mine
  asked for all its synonyms at once, so most kinks matched nothing).
- The act picked on the rape wheel (vaginal, oral, anal) now reaches the scene, also when a slave punishes another one.
- Settings menu redesigned: one page per topic in the side list, two columns of framed sections, search and
  "reset this page" (now with a confirmation) on every page. Hotkeys are grouped with icons, shown by key name
  and set by pressing the key; keys used twice are marked. Settings are saved in the background, not on every click.
- Spell, power, perk and slap tool checkboxes apply at once instead of after a reload.
- The NPC dialogue checkboxes ("Dialogue for NPC", "Follow dialogue for NPC", "Dialogue for DOM actors") work now.
  "Dialogue for NPC" and "Get player's ledger" are off by default.
- Diary of Mine's "Listen to me. [Abuse]" lines, offered to every friendly NPC, are hidden by default (setting
  General > Dialogue > Show "Listen to me" lines).
- Intimate and undressing actions from the hotkey wheels work only on your slaves, not on free NPCs.
- A caught runaway is no longer hostile: leashing her back, hitting her, or giving her a drink, a wash or sex
  calms her and she follows again.
- Captives no longer react (poses, idles) in the middle of another mod's SexLab or OStim scene, and do not start
  running away during one.
- The New Gentleman: the mod no longer puts TNG's genital cover back on a slave, and removes it once nothing worn
  covers the slave after undressing.
- A naked male slave covers himself too: vanilla male walk, run and idle animations with the arms on the groin.
- With Lacrima and SlaveTats, crying slaves also get red, cried eyes (three levels, UBE version included).
- Acheron: the Hunter's Pride options (Enslave, Tie Up, Prosthetics, Regrow, Cut) have icons. On a new game only.
- Diary of Mine fix: Kimli stays on her X-cross in Drelas' Cottage instead of walking to Whiterun
  (DiaryOfMine.esm, one flag in her sit package).
- The abduction key with the modifier works (Diary of Mine's "do a favour" action).
- A C API for other SKSE plugins (Diary of Mine faction ranks), for add-ons.
- The plugin reports its real version in the SKSE log.

## Known issues (0.9.1)

- Without powerofthree's Tweaks the plugin cannot find three factions and the voice types by name: followers are
  not recognised, the "in a SexLab scene" check does not work, and struggle sounds use the common set. Install Tweaks.
- Leash Framework: putting a slave on a leash logs a Papyrus error (wrong number of arguments); following on the
  leash may not work.
- Without Baka Motion Data Pack a victim taken from behind or asleep stays standing.
- In the back-choke punishment the two actors can stand too far apart.
- A harmless Papyrus error from SkyUI's load-game alias on Diary of Mine's quest appears on every load.

## Files

- `SKSE\Plugins\ChainsOfDominion.dll`, `SKSE\Plugins\ChainsOfDominion\*.json`
- `Scripts\*.pex` - replace Diary of Mine's scripts with the same names
- `Interface\ChainsOfDominion\icons\*.png`, `SKSE\Plugins\Fonts\Cinzel-SemiBold.ttf` (SIL Open Font License)
- `meshes\actors\character\animations\OpenAnimationReplacer\ChainsOfDominion_Modesty\` - modesty animations
- `textures\actors\character\slavetats\` (`ChainsOfDominion.json`, `CoDRedEyes`) - red eyes for SlaveTats
- `Interface\Acheron\cod_*.dds` - icons of the Acheron options
- Your settings: `SKSE\Plugins\ChainsOfDominion\Settings.user.json` (written by the game)
- Log: `Documents\My Games\Skyrim Special Edition\SKSE\ChainsOfDominion.log` - attach it to bug reports

## Credits

Diary of Mine by TAK and contributors - all dialogue, voice and content this mod runs on.
CommonLibSSE-NG, SKSE Menu Framework, PapyrusUtil, powerofthree's plugins, Struggling QTE - by their authors.

Modesty animations (a naked or topless slave covers herself while standing, walking and running):
Kahvipannu84's Dynamic Feminine Female Modesty Animations, based on Gunslicer's animations - used with permission.
The conditions are this mod's own: they work with or without Dynamic Modesty installed, and need Open Animation
Replacer.
