"""Anchor table for the paired scenes of Diary of Mine: which bones of the two actors touch in each paired clip.

A paired clip is made for two actors of the reference height, without heels. At run time the DLL measures the same
bones on the real actors and moves them so the touching points meet again (see src/Align.cpp). This script finds those
touching points offline, from the clips themselves: forward kinematics of both clips on the animation skeleton,
sampled over the clip, and the closest pairs "partner effector -> slave target" that come within reach.

Usage: python -I tools/anchor_table.py            -> data/anchors.json (+ a readable report on stdout)
Inputs: Diary of Mine's Animations.json and FNIS list (the PAH Diary Of Mine mod folder), tools/data/skeleton_anim.xml.
Converted clips are cached in build/hkx_xml (rerun is cheap and gives the same file).
"""
import json
import os
import re
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from hkx_pose import Clip, skeleton, world, dist  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))   # <MO2>/work/<project>
WORK = os.path.dirname(ROOT)
DOM = os.path.join(os.path.dirname(WORK), "mods", "PAH Diary Of Mine")
ANIMS_JSON = os.path.join(DOM, r"SKSE\Plugins\StorageUtilData\Diary Of Mine\Animations.json")
ANIM_DIR = os.path.join(DOM, r"meshes\actors\character\animations\DiaryOfMine")
FNIS_LIST = os.path.join(ANIM_DIR, "FNIS_DiaryOfMine_List.txt")
HKXC = os.path.join(WORK, "tools", "serde-hkx", "hkxc.exe")
SKEL = os.path.join(ROOT, "tools", "data", "skeleton_anim.xml")
CACHE = os.path.join(ROOT, "build", "hkx_xml")
OUT = os.path.join(ROOT, "data", "anchors.json")

SAMPLES = 24
MOUTH = "NPC Head MagicNode [Hmag]"  # sits in front of the mouth


def mid(a, b, t=0.5):
    return tuple(x + (y - x) * t for x, y in zip(a, b))


def along(a, b, length):
    d = [y - x for x, y in zip(a, b)]
    n = sum(v * v for v in d) ** 0.5 or 1.0
    return tuple(y + v / n * length for y, v in zip(b, d))


# The touching points, built from bones. src/Align.cpp builds the very same points from the live skeleton: keep the
# two in step. Effectors are the partner's, targets the slave's.
def points(w):
    g = w.__getitem__
    anus = w.get("NPC Anus Deep1", g("NPC Pelvis [Pelv]"))
    return {
        "LPalm": mid(g("NPC L Hand [LHnd]"), g("NPC L Finger20 [LF20]")),
        "RPalm": mid(g("NPC R Hand [RHnd]"), g("NPC R Finger20 [RF20]")),
        "LForearm": mid(g("NPC L Forearm [LLar]"), g("NPC L Hand [LHnd]")),
        "RForearm": mid(g("NPC R Forearm [RLar]"), g("NPC R Hand [RHnd]")),
        "Mouth": g(MOUTH),
        "HeadTop": along(g("NPC Neck [Neck]"), g("NPC Head [Head]"), 13.0),
        "Neck": mid(g("NPC Neck [Neck]"), g("NPC Head [Head]")),
        "Chest": g("NPC Spine2 [Spn2]"),
        "Belly": g("NPC Spine1 [Spn1]"),
        "Pelvis": g("NPC Pelvis [Pelv]"),
        "LButt": mid(g("NPC L Thigh [LThg]"), anus),
        "RButt": mid(g("NPC R Thigh [RThg]"), anus),
        "LThigh": g("NPC L Thigh [LThg]"),
        "RThigh": g("NPC R Thigh [RThg]"),
    }


EFFECTORS = ["LPalm", "RPalm", "LForearm", "RForearm", "Mouth"]
BODY = ["HeadTop", "Mouth", "Neck", "Chest", "Belly", "Pelvis", "LButt", "RButt", "LThigh", "RThigh"]
TARGETS = BODY + ["LPalm", "RPalm"]
REACH = {"Mouth": 8.0, "LForearm": 9.0, "RForearm": 9.0, "LPalm": 10.0, "RPalm": 10.0}


def allowed(e, t):
    if e == "Mouth":
        return t in ("Mouth", "Neck", "HeadTop", "Chest")
    if e.endswith("Forearm"):
        return t in ("Neck", "Chest", "Mouth")  # an arm round the neck or the chest
    return True


def rank(e, t):
    """0 = the mouths meet, 1 = the partner's hand / arm on her body, 2 = his mouth on her body, 3 = hand in hand"""
    if e == "Mouth" and t == "Mouth":
        return 0
    if e != "Mouth" and t in BODY:
        return 1
    if e == "Mouth":
        return 2
    return 3


def fnis_files():
    files = {}
    for line in open(FNIS_LIST, encoding="utf-8", errors="replace"):
        t = line.split()
        if len(t) < 3 or t[0].startswith("'") or t[0] in ("Version", "AnimVar"):
            continue
        i = 2 if t[1].startswith("-") else 1
        if i + 1 < len(t) and t[i + 1].lower().endswith(".hkx"):
            files[t[i].lower()] = t[i + 1]
    return files


# DoM bug: Animations.json sends DOMBaboStripMotionS03Idle_A02, the FNIS list registers that clip as ..._A03
# (src/Animator.cpp sends the registered name; the table is keyed by what is really sent)
EVENT_FIX = {"dombabostripmotions03idle_a02": "DoMBaboStripMotionS03Idle_A03"}


def xml_of(hkx_name):
    src = os.path.join(ANIM_DIR, hkx_name)
    dst = os.path.join(CACHE, os.path.splitext(hkx_name)[0] + ".xml")
    if not os.path.exists(dst) or os.path.getmtime(dst) < os.path.getmtime(src):
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        subprocess.run([HKXC, "convert", "-i", src, "-o", dst, "-v", "xml"], check=True, capture_output=True)
    return open(dst, encoding="utf-8").read()


def frames(clip):
    return int(re.search(r'numFrames">(\d+)', clip.xml).group(1))


def contacts(c1, c2, skel):
    n1, n2 = frames(c1), frames(c2)
    best = {}
    for s in range(SAMPLES):
        frac = s / (SAMPLES - 1)
        w1 = points(world(c1, skel, (n1 - 1) * frac))
        w2 = points(world(c2, skel, (n2 - 1) * frac))
        for e in EFFECTORS:
            for t in TARGETS:
                if not allowed(e, t):
                    continue
                d = dist(w2[e], w1[t])
                reach = REACH[e]
                rec = best.setdefault((e, t), {"min": 1e9, "hits": 0})
                rec["min"] = min(rec["min"], d)
                if d < reach:
                    rec["hits"] += 1
    out = []
    for (e, t), rec in best.items():
        if rec["hits"] == 0:
            continue
        out.append({"partner": e, "slave": t, "min": round(rec["min"], 1), "share": round(rec["hits"] / SAMPLES, 2),
                    "reach": REACH[e], "rank": rank(e, t)})
    # one target per effector (the one it comes closest to), then by kind, the longest contacts, the closest
    per = {}
    for c in sorted(out, key=lambda c: c["min"]):
        per.setdefault(c["partner"], c)
    return sorted(per.values(), key=lambda c: (c["rank"], -c["share"], c["min"]))[:3]


def main():
    anims = json.load(open(ANIMS_JSON, encoding="utf-8-sig"))["animationsList"]
    files = fnis_files()
    skel = skeleton(SKEL)
    pairs, scenes, missing = {}, {}, []
    for key, v in anims.items():
        a1s, a2s = v.get("animations1") or [], v.get("animations2") or []
        if not a2s:
            continue
        scenes[key] = []
        for a1, a2 in zip(a1s, a2s):
            a1, a2 = a1.strip(), a2.strip()
            a1, a2 = EVENT_FIX.get(a1.lower(), a1), EVENT_FIX.get(a2.lower(), a2)
            pk = f"{a1}|{a2}"
            scenes[key].append(pk)
            if pk in pairs:
                continue
            f1, f2 = files.get(a1.lower()), files.get(a2.lower())
            if not f1 or not f2 or not os.path.exists(os.path.join(ANIM_DIR, f1)) or not os.path.exists(os.path.join(ANIM_DIR, f2)):
                missing.append(pk)
                pairs[pk] = None
                continue
            c1, c2 = Clip(xml_of(f1), skel[0]), Clip(xml_of(f2), skel[0])
            pairs[pk] = contacts(c1, c2, skel)
    table = {"version": 2, "note": "generated by tools/anchor_table.py from the Diary of Mine paired clips; do not edit",
             "pairs": {k: v for k, v in sorted(pairs.items()) if v}}
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, "w", encoding="utf-8", newline="\n") as fh:
        json.dump(table, fh, indent=1, sort_keys=True)
        fh.write("\n")
    for key, pks in scenes.items():
        print(f"== {key}")
        for pk in pks:
            c = pairs[pk]
            what = "clip missing" if c is None else ("no contact" if not c else
                   "; ".join(f"{x['partner']}->{x['slave']} {x['min']} ({x['share']:.0%})" for x in c))
            print(f"   {pk}: {what}")
    print(f"{len(table['pairs'])} pair(s) with contacts, {sum(1 for v in pairs.values() if v == [])} without, {len(missing)} missing -> {OUT}")


if __name__ == "__main__":
    main()
