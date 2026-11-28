# Chains of Dominion 0.1.0 (early development build)

A native captivity framework for Skyrim SE/AE 1.6.1170. It runs the content of **Diary of Mine 8.5.6f** -
its dialogue, voice, packages, items and animations - on one SKSE plugin instead of the original Papyrus scripts.

This is a development build for testing. Most of Diary of Mine's features are **not ported yet**; the list of what
works is below, and the in-game menu shows exactly which original functions were called and are still missing.

## Requirements

- Skyrim Special Edition 1.6.1170, SKSE 2.2.8, Address Library
- **Diary of Mine 8.5.6f** (`DiaryOfMine.esm` with its meshes, textures, sounds and animations) - load this mod AFTER
  it, so these scripts and this plugin replace the original scripts
- PapyrusUtil SE
- SKSE Menu Framework (settings; without it the mod runs with defaults)
- Optional: Flash Games - Struggling QTE (conscious victims resist), ZaZ Animation Pack (gag), True Directional
  Movement, BaboDialogue, SexLab Hentai Harassment (scene interlock), Acheron (Hunter's Pride options), Knockout
  Extensions (knocked-out menu), Amputator Framework (Body tab of the panel, crawling amputees), Lacrima (tears)

Do not run it together with the original Diary of Mine scripts, Diary Of Mine Framework or its patches.
Start a new game: saves made with the original Diary of Mine are not supported.

## What works in 0.1.0

- Capture with the abduction key (default H) on the NPC under the crosshair: unconscious, sleeping, unaware,
  trusting, wounded, or weak enough to be taken by force (a struggle decides, when Struggling QTE is installed).
- The captured NPC stays the same NPC: no clone is made, nothing is written to a base shared with other NPCs, and
  a cell reset does not replace the captive.
- The first dialogue with a new slave ("You're a slave now!"), and the orders follow, stand still, wait and keep
  busy, follow / wait distance, tie up (several poses), chains / post / cross / wheel / pillory / cage poses, untie,
  gag and blindfold on / off, open inventory (also with the inventory key, default O), release.
- Capture from dialogue ("[Enslave]", "I want you to be my slave!").
- The interaction perk (activate a sleeping, sitting, unconscious or tied NPC: wake up, tie up, untie, enslave). The
  "Abduct" choice on a wounded NPC is off by default (setting Combat abduction); the burlap sack choice does nothing
  yet.
- Free NPCs: "follow me", "wait here", "go back to your duties", tie up and untie a stranger.
- The slave panel: talk to one of your slaves and a panel of orders is drawn beside the dialogue (F4 folds it).
  Working buttons: follow and wait distances, inventory, tie up, chains, post, cage, cross, pillory, wheel, gag,
  blindfold, untie, set free, and the command bar (follow, wait, stand, tie, untie). The Body tab drives Amputator
  Framework. Buttons of features that are not ported yet are greyed with the tooltip "Not ported yet".
- The knocked-out menu (Knockout Extensions): enslave, tie up, wake up, untie, search, finish off.
- The predator's eye: a small HUD mark on the NPC under the crosshair shows how an abduction would go - certain
  prey, the chance when the target sees you, a witness nearby, or why it is not possible - with a short inner-voice
  line. Witnesses (the victim's faction and family who see you) now stop an abduction.
- Acheron: Hunter's Pride menu options (enslave, tie up, prosthetics, regrow, cut off a limb). Calm death of tied and
  posed NPCs. Crawling amputees are not stood up by poses.
- Personality: on first contact an NPC gets Diary of Mine's twelve traits, origin, virginity and kinks, made by the
  same seeded generator as the original (a unique NPC gets the same numbers), or read from Diary of Mine's
  per-NPC files. Dialogue that depends on traits appears; an aware target can be overwhelmed by its traits, as in
  Diary of Mine.
- The Captives page of the menu has Follow / Wait / Tie up / Untie / Release buttons as a fallback.
- Captives are kept in the SKSE co-save; the Captives page of the menu lists them.
- All of Diary of Mine's settings are in SKSE Menu Framework (section Chains of Dominion > Settings), with search.
  Only the settings of ported features have an effect yet.

## Not ported yet

Training, moods, obedience checks, changes of traits, punishments and praise, the diary, sex scenes (SexLab, OStim),
slavers and thugs, family and ransom, clothes and outfits, the capture animations, the wheel menus and their hot
keys, spells and perks, bathing, the burlap sack, the public events for other mods. Tears (Lacrima) are wired but
nothing makes a slave cry until moods are ported. Dialogue lines that depend on them either do not
appear or do nothing; each one that is reached is written to `ChainsOfDominion.log` as "not ported yet" and counted on
the menu page Porting status.

## Files

- `SKSE\Plugins\ChainsOfDominion.dll`, `SKSE\Plugins\ChainsOfDominion\*.json`
- `Scripts\*.pex` - replacements for Diary of Mine's scripts with the same names
- `Interface\ChainsOfDominion\icons\*.png`, `SKSE\Plugins\Fonts\Cinzel-SemiBold.ttf` (SIL Open Font License)
- Log: `Documents\My Games\Skyrim Special Edition\SKSE\ChainsOfDominion.log`

## Credits

Diary of Mine by TAK and contributors - all dialogue, voice and content this mod runs on. CommonLibSSE-NG,
SKSE Menu Framework, Struggling QTE by their authors.
