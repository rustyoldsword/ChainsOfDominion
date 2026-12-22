"""Give the slap tool's equip / unequip clips (Smackdown, OAR submod ChainsOfDominion_Slap) the weapon annotations the
behaviour graph needs. The Smackdown clips carry no annotations at all: without "weaponSheathe" the engine never
counts the weapon as put away, so SexLab P+ waited 17 s for the player to sheathe the slap and dropped the scene
(owner 19.12, Papyrus "Player weapon sheathing timed out"). Times follow the vanilla clips, scaled to each clip:
1hm_equip   BeginWeaponDraw 0.000 / 1.467, weaponDraw 0.567 / 1.467 (0.39)
1hm_unequip BeginWeaponSheathe 0.067 / 2.033 (0.03), weaponSheathe 1.033 / 2.033 (0.51)
Re-runnable: a clip that already has annotations is left alone. Originals are backed up once; files are written through
a new file + os.replace (the mod folders may be hard links of backups).
Usage: python -I tools\\slap_weapon_annotations.py [--check]"""
import os
import re
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", "..", ".."))
HKXC = os.path.join(ROOT, "work", "tools", "serde-hkx", "hkxc.exe")
MOD = os.path.join(ROOT, "mods", "Chains of Dominion", "meshes", "actors", "character")
SUB = os.path.join("animations", "OpenAnimationReplacer", "ChainsOfDominion_Slap", "SlapEquipped")
BACKUP = os.path.join(ROOT, "work", "backups", "CoD_slap_annotations_2026-12-19")
FRAME = 1.0 / 30.0
# (begin event, begin share, main event, main share)
KINDS = {
    "equip": ("BeginWeaponDraw", 0.0, "weaponDraw", 0.39),
    "unequip": ("BeginWeaponSheathe", 0.03, "weaponSheathe", 0.51),
}
EMPTY = '<hkparam name="annotations" numelements="0"></hkparam>'


def snap(t, duration):
    return min(round(t / FRAME) * FRAME, duration)


def run(*args):
    out = subprocess.run([HKXC, *args], capture_output=True, text=True)
    if out.returncode != 0:
        raise SystemExit("hkxc failed: %s\n%s%s" % (" ".join(args), out.stdout, out.stderr))


def main():
    check = "--check" in sys.argv
    changed = 0
    for view in ("", "_1stperson"):
        folder = os.path.join(MOD, view, SUB)
        for clip in ("1hm", "h2h"):
            for kind, (begin, bshare, main_ev, mshare) in KINDS.items():
                path = os.path.join(folder, "%s_%s.hkx" % (clip, kind))
                if not os.path.isfile(path):
                    print("missing", path)
                    continue
                with tempfile.TemporaryDirectory() as tmp:
                    xml = os.path.join(tmp, "a.xml")
                    run("convert", "-i", path, "-o", xml, "-v", "xml")
                    text = open(xml, encoding="utf-8").read()
                    if '<hkparam name="text">' in text:
                        print("ok      ", os.path.relpath(path, MOD), "(annotations present)")
                        continue
                    duration = float(re.search(r'<hkparam name="duration">([0-9.]+)<', text).group(1))
                    tb, tm = snap(duration * bshare, duration), snap(duration * mshare, duration)
                    print("%s %s  %s %.6f, %s %.6f (duration %.6f)" % ("todo    " if check else "annotate", os.path.relpath(path, MOD),
                          begin, tb, main_ev, tm, duration))
                    if check:
                        changed += 1
                        continue
                    first = text.find(EMPTY)
                    if first < 0:
                        raise SystemExit("no empty annotation track in " + path)
                    filled = ('<hkparam name="annotations" numelements="2">\n'
                              '\t\t\t\t\t\t<hkobject>\n\t\t\t\t\t\t\t<hkparam name="time">%.6f</hkparam>\n'
                              '\t\t\t\t\t\t\t<hkparam name="text">%s</hkparam>\n\t\t\t\t\t\t</hkobject>\n'
                              '\t\t\t\t\t\t<hkobject>\n\t\t\t\t\t\t\t<hkparam name="time">%.6f</hkparam>\n'
                              '\t\t\t\t\t\t\t<hkparam name="text">%s</hkparam>\n\t\t\t\t\t\t</hkobject>\n'
                              '\t\t\t\t\t</hkparam>') % (tb, begin, tm, main_ev)
                    text = text[:first] + filled + text[first + len(EMPTY):]
                    open(xml, "w", encoding="utf-8").write(text)
                    out = os.path.join(tmp, "out.hkx")
                    run("convert", "-i", xml, "-o", out, "-v", "amd64")
                    back = os.path.join(BACKUP, view or "_3rdperson", "%s_%s.hkx" % (clip, kind))
                    if not os.path.isfile(back):
                        os.makedirs(os.path.dirname(back), exist_ok=True)
                        shutil.copy2(path, back)
                    new = path + ".new"
                    shutil.copyfile(out, new)
                    os.replace(new, path)
                    changed += 1
    print(("%d clip(s) to annotate" if check else "%d clip(s) annotated") % changed)


if __name__ == "__main__":
    main()
