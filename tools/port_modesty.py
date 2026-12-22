"""Chains of Dominion's own modesty animations: a naked slave covers herself while she stands, walks and runs.

The clips are Kahvipannu84's Dynamic Feminine Female Modesty Animations (Nexus 104374, based on Gunslicer's
animations), carried over with the author's permission (owner, 05.12). Diary of Mine's own cover poses are still
full-body idles: a slave who moved in one slid along with her legs frozen. Here the locomotion and idles themselves are
replaced (Open Animation Replacer), so she covers in every move - with or without Dynamic Modesty installed.

Only two of its sets are needed - a slave carries no weapon or shield and does not sneak:
  naked   <- npc_both_fre  (nothing on the body slot and nothing on the bottom slots)
  topless <- npc_top_fre   (nothing on the body slot, something on a bottom slot)
Dynamic Modesty's own conditions read its own keywords (Modesty_Keyword.esp + KID) and its detection plugin; ours read
the vanilla clothing / armour keywords and Diary of Mine's factions:
  a woman, one of the player's slaves (DOMPlayerSlaveFaction), not in a scene of ours (DOMAnimatingFaction), not in
  combat, and not loyal, in love, happy or broken (her mood faction: those do not hide any more), and her arms not
  bound by any device or cuffs (18.12).
Priorities sit under every restraint set (DD to OAR, Bound Hands, Walk On Four) and so under Dynamic Modesty's too:
where it is installed and its own conditions pass, its version (with the player's own tweaks) plays.

Usage: python -I tools/port_modesty.py   (rerunnable: copies what changed, removes files of ours that are gone)
"""
import filecmp
import json
import os
import shutil

MODS = os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))),
                    "mods")                                          # <MO2>/mods
SRC = os.path.join(MODS, "Dynamic Feminine Female Modesty Animations OAR",
                   r"Meshes\actors\character\animations\OpenAnimationReplacer\KP_nudeNPC")
DST = os.path.join(MODS, "Chains of Dominion",
                   r"meshes\actors\character\animations\OpenAnimationReplacer\ChainsOfDominion_Modesty")

DOM = "DiaryOfMine.esm"
SKYRIM = "Skyrim.esm"
CLOTHING = ["6BBE8", "6BBD3", "6BBD2"]  # ArmorClothing, ArmorLight, ArmorHeavy
BODY, BOTTOM_PRIMARY, BOTTOM_SECONDARY = 2.0, 19.0, 22.0  # slots 32, 49, 52 (OAR counts from slot 30)


def cond(name, negated=False, **params):
    c = {"condition": name, "requiredVersion": "1.0.0.0"}
    if negated:
        c["negated"] = True
    c.update(params)
    return c


def faction(form_id, negated=False):
    return cond("IsInFaction", negated, Faction={"pluginName": DOM, "formID": form_id})


def worn(slot, negated):
    """a piece of clothing or armour in the slot (negated: none)"""
    terms = [cond("IsWornInSlotHasKeyword", False, Slot={"value": slot}, Keyword={"form": {"pluginName": SKYRIM, "formID": k}})
             for k in CLOTHING]
    return cond("OR", negated, Conditions=terms)


WHO = [
    cond("IsFemale"),
    faction("56C505"),           # DOMPlayerSlaveFaction
    faction("2E1E79", True),     # DOMAnimatingFaction: a paired scene or pose of ours
    cond("IsInCombat", True),
    faction("BACA30", True),     # DOMMoodLoyal
    faction("BACA2E", True),     # DOMMoodInlove
    faction("BACA2D", True),     # DOMMoodHappy
    faction("BACA2C", True),     # DOMMoodBroken
    # Bound arms cannot cover anything (owner, 18.12: an armbinder bandit covered herself with the hands the binder
    # hides). The DLL keeps these flags on the actor: DOMHasArmsDevice = any worn device that binds the arms (Devices::
    # ArmsBound - DD, ZaZ, HSH, SBC, PAH and the plugin's own), the four cuff flags = the cuffs our orders put on.
    # Only Diary of Mine's own forms: a keyword of DD or ZaZ here would be an invalid condition (an OAR error popup)
    # for a player without that mod.
    faction("E71849", True),     # DOMHasArmsDevice
    faction("E43F3F", True),     # DOMHasCuffsBack
    faction("E58343", True),     # DOMHasCuffsFront
    faction("E7BA4A", True),     # DOMHasCuffsCrossed
    faction("E7BA4B", True),     # DOMHasCuffsBoxTied
]
BOTTOM_COVERED = cond("OR", Conditions=[worn(BOTTOM_PRIMARY, False), worn(BOTTOM_SECONDARY, False)])

# Priorities sit just under every restraint set of the build: DD to OAR (2099999999..2100000800: hobble skirt, pony
# gear, blindfold walk, armbinder, yoke ...), Diary of Mine's Bound Hands / Walk On Four (2100000001 / 2100008000),
# Practical Defeat (2100000001..2). A device's own walk and idle always win over covering; where no device set
# replaces a clip, ours still plays (a hobbled slave covers herself while she talks). They were at 2123100980..82
# until 18.12 and overrode the hobble walk. Dynamic Modesty (2123100990+) stays above, as before.
PRIORITY_NAKED, PRIORITY_MALE, PRIORITY_TOPLESS = 2099999990, 2099999989, 2099999988

SUBMODS = [
    ("naked", "npc_both_fre", "Naked slave covers herself", PRIORITY_NAKED,
     WHO + [worn(BODY, True), cond("OR", True, Conditions=[worn(BOTTOM_PRIMARY, False), worn(BOTTOM_SECONDARY, False)])]),
    ("topless", "npc_top_fre", "Topless slave covers her breasts", PRIORITY_TOPLESS,
     WHO + [worn(BODY, True), BOTTOM_COVERED]),
]

MOD_CONFIG = {
    "name": "Chains of Dominion - Modesty",
    "author": "Animations: Kahvipannu84 (Dynamic Feminine Female Modesty Animations), based on Gunslicer's animations; "
              "used with permission",
    "description": "A naked or topless slave of Chains of Dominion covers herself while she stands, walks and runs. "
                   "Only the player's slaves, out of combat and out of a scene, and not when loyal, in love, happy or broken.",
}


def write_json(path, data):
    text = json.dumps(data, indent=4, ensure_ascii=False) + "\n"
    if not os.path.exists(path) or open(path, encoding="utf-8").read() != text:
        # a new file, not a write into the old one: mods\ files may be hard-linked from snapshot backups
        with open(path + ".tmp", "w", encoding="utf-8", newline="\n") as fh:
            fh.write(text)
        os.replace(path + ".tmp", path)
        return 1
    return 0


def sync_tree(src, dst):
    """copy every animation file of src into dst; remove animation files of dst that src no longer has"""
    copied = removed = 0
    wanted = set()
    for root, _, files in os.walk(src):
        rel = os.path.relpath(root, src)
        for f in files:
            if not f.lower().endswith(".hkx"):
                continue
            wanted.add(os.path.normcase(os.path.join(rel, f)))
            s, d = os.path.join(root, f), os.path.join(dst, rel, f)
            if not os.path.exists(d) or not filecmp.cmp(s, d, shallow=False):
                os.makedirs(os.path.dirname(d), exist_ok=True)
                shutil.copy2(s, d)
                copied += 1
    for root, _, files in os.walk(dst):
        rel = os.path.relpath(root, dst)
        for f in files:
            if f.lower().endswith(".hkx") and os.path.normcase(os.path.join(rel, f)) not in wanted:
                os.remove(os.path.join(root, f))
                removed += 1
    return copied, removed, len(wanted)


def main():
    os.makedirs(DST, exist_ok=True)
    changed = write_json(os.path.join(DST, "config.json"), MOD_CONFIG)
    for folder, source, name, priority, conditions in SUBMODS:
        src = os.path.join(SRC, source)
        dst = os.path.join(DST, folder)
        theirs = json.load(open(os.path.join(src, "config.json"), encoding="utf-8"))
        config = {"name": name,
                  "description": f"From Dynamic Modesty's '{theirs['name']}' ({source}); our own conditions (tools/port_modesty.py).",
                  "priority": priority, "conditions": conditions}
        for key in ("requiredBehaviorProjectName", "hasCustomBlendTimeOnLoop", "blendTimeOnLoop", "replacementAnimDatas"):
            if key in theirs:
                config[key] = theirs[key]
        os.makedirs(dst, exist_ok=True)
        changed += write_json(os.path.join(dst, "config.json"), config)
        copied, removed, total = sync_tree(src, dst)
        print(f"{folder}: {total} clip(s) from {source}, {copied} copied, {removed} removed, priority {priority}")
    print(f"configs written: {changed} -> {DST}")


if __name__ == "__main__":
    main()
