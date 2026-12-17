# Chains of Dominion

Diary of Mine 8.5.6f running on one SKSE plugin. `DiaryOfMine.esm` stays the master (dialogue, voice, packages,
items), with one fix: Kimli's sit package no longer ends once she sits, so she stays on the cross until her quest; the core of Diary of Mine - its quest, alias and library scripts - is replaced by stubs whose every
function is a native of this plugin, and the dialogue fragments keep their original bodies, compiled against those
stubs. The settings live in SKSE Menu Framework. Skyrim AE 1.6.1170.

Mod page: https://dwemermods.com/mods/6510 (DOM Chains of Dominion). This repository holds the source code. Assets
and a ready build (Diary of Mine 8.5.6f included) are in the mod archive on the mod page; each GitHub release carries
the exact `ChainsOfDominion.dll` of that archive.

## Layout

- `src/` - the SKSE plugin `ChainsOfDominion.dll` (C++23, CommonLibSSE-NG, xmake). `Shim.cpp` binds every native of
  `data/shim-table.json` at runtime; each module registers its handlers with `Shim::On("Script", "Function", ...)`.
  `src/legacy/` holds the modules carried over from Diary Of Mine Framework (slave panel, knocked-out menu, bridges).
- `data/` - the tables the plugin reads: `shim-table.json` (natives), `forms.json` (EditorID bindings),
  `settings-schema.json` (the settings).
- `shims/src/` - the Papyrus sources: generated native stubs of the Diary of Mine core scripts and the Diary of Mine
  fragment scripts compiled against them; `shims/passthrough.json` lists the scripts that pass through unchanged.
- `tools/` - generators and checks (Python 3): `gen_shims.py` / `build_shims.py` (stubs and compiled scripts),
  `gen_forms.py`, `gen_settings.py`, `gen_mind_shims.py`, `check_shims.py`, `check_handlers.py` (every native has
  exactly one handler), `unhandled.py`, `upstream_diff.py` (what changed in a new Diary of Mine version),
  `build.ps1` and `deploy.py` (build and install into a Mod Organizer 2 mod folder). The MCM inventory generator
  that `gen_settings.py` and `upstream_diff.py` read from is not published; `data/settings-schema.json` is its
  result for 8.5.6f.
- `docs/analysis/` - the behaviour contracts and port notes of each part, read against the Diary of Mine sources.
- `port-map.json` - the ledger of the Diary of Mine functions and where each one lives now.
- `release/` - the repack builder (`build_repack.py`: Diary of Mine 8.5.6f + this plugin into one FOMOD) and its
  FOMOD config.

## Building

Requires [xmake](https://xmake.io) 3.x, Visual Studio 2022 and two libraries in `lib/` (not included):

- [CommonLibSSE-NG](https://github.com/alandtse/CommonLibVR/tree/ng) (alandtse's `ng` branch, 4.39.2) at
  `lib/CommonLibSSE-NG`, with `commonlib-unk8c.patch` applied inside it (`git apply ../../commonlib-unk8c.patch`:
  older `ng` revisions declare an extra `TESObjectREFR` virtual that SE/AE do not have, which shifts every later
  virtual by one slot).
- [SKSE-Menu-Framework-3-API](https://github.com/QTR-Modding/SKSE-Menu-Framework-3-API) at
  `lib/SKSE-Menu-Framework-3-API`.

```
xmake f -m releasedbg --skyrim_vr=n
xmake build ChainsOfDominion
```

The tools expect the project folder inside a Mod Organizer 2 instance (`<MO2>/work/<project>`), with Diary of Mine
8.5.6f in `<MO2>/mods/PAH Diary Of Mine` and the game's Papyrus Compiler in `<MO2>/basegame`. `deploy.py` and
`build_shims.py` refuse to ship files that contain any line of an optional `tools/leak_patterns.txt`.

## Credits

- **Diary of Mine** - its author: the mod this plugin runs; the fragment scripts in `shims/src` are Diary of Mine's,
  and the stubs are generated from its script declarations.
- **CommonLibSSE-NG** and its contributors, the **SKSE** team, **SKSE Menu Framework** (QTR-Modding),
  **nlohmann/json**.

## License

The plugin's own code (`src/`, `tools/`, the generated stubs) is MIT - see [LICENSE](LICENSE). The Diary of Mine
scripts in `shims/src` and the data derived from Diary of Mine belong to their authors.
