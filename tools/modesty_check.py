"""Offline check of the male modesty clips on the real body mesh, before anything goes to the game.

For every clip and several frames: forward kinematics of the hkx clip on the 3rd person skeleton, then (in Blender,
modesty_render.py) the male body, hands and TNG genitals are skinned with that pose and rendered from the front, the side
and 3/4 (contact sheet per clip), and measured: how deep hand / forearm vertices go into the torso and legs, how much of
the genitals the hands hide from the front, the gap between palms and genitals. Bone numbers come from here: palm
position in the pelvis frame, wrist bend, torso lean.

Usage: python -I tools/modesty_check.py <clip folder> <out folder> [clip names...] [--frames N]
  clip folder: e.g. the deployed ...\\naked_male\\male, a backup, or the vanilla animations\\male
"""
import json
import math
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import hkx_pose as hp  # noqa: E402
from male_modesty import to_xml, SKELETON, inv  # noqa: E402
from splinehkx import Clip  # noqa: E402

BLENDER = r"C:\Program Files\Blender Foundation\Blender 5.0\blender.exe"
DEFAULT_CLIPS = ["mt_idle", "mt_walkforward", "mt_runforward", "mt_runforwardleft", "mt_runleft", "mt_sprintforward",
                 "mt_runbackward", "mt_walkbackward"]
PELVIS = "NPC Pelvis [Pelv]"
HANDS = ("NPC L Hand [LHnd]", "NPC R Hand [RHnd]")
FOREARMS = ("NPC L Forearm [LLar]", "NPC R Forearm [RLar]")
PALM = (0.0, 0.0, 5.0)  # palm centre in the hand bone frame (the hand bone's axis runs along the fingers: local +Z?)


def fk(clip, tracks, bones, par, ref, frame):
    out = [None] * len(bones)
    for bi, name in enumerate(bones):
        lp, lq = hp.local_at(clip, tracks[name], frame) if name in tracks else ref[bi]
        p = par[bi]
        if p < 0:
            out[bi] = (lp, lq)
        else:
            pp, pq = out[p]
            v = hp.qrot(pq, lp)
            out[bi] = ((pp[0] + v[0], pp[1] + v[1], pp[2] + v[2]), hp.qmul(pq, lq))
    return out


def local(world, base, pt):
    bp, bq = world[base]
    return hp.qrot(inv(bq), tuple(a - b for a, b in zip(pt, bp)))


def qangle(a, b):
    d = abs(sum(x * y for x, y in zip(a, b)))
    return 2 * math.degrees(math.acos(min(1.0, d)))


FEET = (("NPC L Foot [Lft ]", "NPC L Toe0 [LToe]"), ("NPC R Foot [Rft ]", "NPC R Toe0 [RToe]"))
GROUND, AIR = 4.0, 12.0  # vanilla foot height: on the ground below GROUND; "swing" above AIR (male_modesty.AIR_*)


def foot_check(clip, tracks, vpath, bones, par, ref, n):
    """(max stance-foot drift vs vanilla, lowest toe height in swing, the same for vanilla) over every frame;
    heights are above the clip's lowest vanilla foot"""
    vclip = Clip(to_xml(vpath), bones)
    vtracks = {t: i for i, t in enumerate(vclip.names)}
    idx = {b: i for i, b in enumerate(bones)}
    rows = []
    for fr in range(n):
        a = fk(clip, tracks, bones, par, ref, fr)
        v = fk(vclip, vtracks, bones, par, ref, fr)
        rows.append([(a[idx[f]][0], a[idx[t]][0], v[idx[f]][0], v[idx[t]][0]) for f, t in FEET])
    floor = min(min(r[2][2], r[3][2]) for row in rows for r in row)
    drift, low_new, low_van = 0.0, 99.0, 99.0
    for row in rows:
        for fa, ta, fv, tv in row:
            hv = fv[2] - floor
            if hv < GROUND:
                drift = max(drift, math.dist(fa, fv))
            if hv > AIR:
                low_new = min(low_new, ta[2] - floor)
                low_van = min(low_van, tv[2] - floor)
    return drift, low_new, low_van


# --lean: Leash Framework's procedural lean (src/Animation/PullPoseController.cpp, neck leash: attachment height 1)
# is redone on top of the clip - each spine bone's subtree turned about the bone, forward, by its share of the angle
LEAN_BONES = (("NPC Spine [Spn0]", 0.20), ("NPC Spine1 [Spn1]", 0.35), ("NPC Spine2 [Spn2]", 0.45), ("NPC Neck [Neck]", -0.20))
ARMS = (("NPC L UpperArm [LUar]", "NPC L Forearm [LLar]", "NPC L Hand [LHnd]"),
        ("NPC R UpperArm [RUar]", "NPC R Forearm [RLar]", "NPC R Hand [RHnd]"))


def axis_q(axis, deg):
    s = math.sin(math.radians(deg) / 2)
    return (axis[0] * s, axis[1] * s, axis[2] * s, math.cos(math.radians(deg) / 2))


def subtree(bones, par, root):
    out = []
    for i in range(len(bones)):
        j = i
        while j >= 0:
            if j == root:
                out.append(i)
                break
            j = par[j]
    return out


def apply_lean(w, bones, par, deg):
    """w: [(pos, quat)] world; the spine turned forward by deg as Leash Framework does on a taut neck leash"""
    w = list(w)
    idx = {b: i for i, b in enumerate(bones)}
    pelvis = w[idx[PELVIS]][1]
    fwd = hp.qrot(pelvis, (0.0, 1.0, 0.0))
    fwd = tuple(x / math.hypot(fwd[0], fwd[1]) for x in (fwd[0], fwd[1], 0.0))
    lateral = (-fwd[1], fwd[0], 0.0)  # up x forward (the body's left): turning about it by + tips the chest forward
    for name, share in LEAN_BONES:
        b = idx[name]
        pivot = w[b][0]
        q = axis_q(lateral, deg * share)
        for i in subtree(bones, par, b):
            p, r = w[i]
            v = hp.qrot(q, tuple(a - c for a, c in zip(p, pivot)))
            w[i] = (tuple(c + a for a, c in zip(v, pivot)), hp.qmul(q, r))
    return w


def unit3(v):
    n = math.sqrt(sum(x * x for x in v))
    return tuple(x / n for x in v)


def between(a, b):
    a, b = unit3(a), unit3(b)
    c = (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])
    q = (c[0], c[1], c[2], 1.0 + sum(x * y for x, y in zip(a, b)))
    return unit3(q)


def keep_hands(w, anim, bones, par):
    """ModestyHands.cpp on the hkx skeleton: each hand back on its animated world transform, the elbow solved from
    the (bent) shoulder in the plane it bends in, the forearm's children and the hand's children follow"""
    w = list(w)
    idx = {b: i for i, b in enumerate(bones)}
    sub = lambda a, b: tuple(x - y for x, y in zip(a, b))  # noqa: E731
    add = lambda a, b: tuple(x + y for x, y in zip(a, b))  # noqa: E731
    mul = lambda a, s: tuple(x * s for x in a)  # noqa: E731
    dotp = lambda a, b: sum(x * y for x, y in zip(a, b))  # noqa: E731
    for ua, fa, hd in ARMS:
        iu, i_f, ih = idx[ua], idx[fa], idx[hd]
        S, E0, W0 = w[iu][0], w[i_f][0], w[ih][0]
        P, Rh = anim[ih]
        L1, L2 = math.dist(S, E0), math.dist(E0, W0)
        a = sub(P, S)
        d = math.sqrt(dotp(a, a))
        a = mul(a, 1 / d)
        d = min(max(d, abs(L1 - L2) + 0.01), L1 + L2 - 0.01)
        e0 = sub(E0, S)
        pole = unit3(sub(e0, mul(a, dotp(e0, a))))
        along = (L1 * L1 - L2 * L2 + d * d) / (2 * d)
        h = math.sqrt(max(0.0, L1 * L1 - along * along))
        E = add(S, add(mul(a, along), mul(pole, h)))
        R1 = between(e0, sub(E, S))
        R2 = between(hp.qrot(R1, sub(W0, E0)), sub(P, E))
        # rigid moves of the subtrees: upper arm subtree by R1 about S, then forearm subtree by R2 about E, then the
        # hand subtree set to the animated orientation at P
        for i in subtree(bones, par, iu):
            p, r = w[i]
            w[i] = (add(S, hp.qrot(R1, sub(p, S))), hp.qmul(R1, r))
        for i in subtree(bones, par, i_f):
            p, r = w[i]
            w[i] = (add(E, hp.qrot(R2, sub(p, E))), hp.qmul(R2, r))
        hp_, hq = w[ih]
        delta = hp.qmul(Rh, inv(hq))
        for i in subtree(bones, par, ih):
            p, r = w[i]
            w[i] = (add(P, hp.qrot(delta, sub(p, hp_))), hp.qmul(delta, r))
    return w


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    lean_deg = 0.0
    if "--lean" in sys.argv:
        lean_deg = float(sys.argv[sys.argv.index("--lean") + 1])
        args.remove(sys.argv[sys.argv.index("--lean") + 1])
    hands = "--keep-hands" in sys.argv
    frames_n = 6
    if "--frames" in sys.argv:
        frames_n = int(sys.argv[sys.argv.index("--frames") + 1])
        args.remove(str(frames_n))
    vanilla = None
    if "--vanilla" in sys.argv:  # the vanilla clips: report stance foot drift and swing foot height against them
        vanilla = sys.argv[sys.argv.index("--vanilla") + 1]
        args.remove(vanilla)
    feet = []
    if len(args) < 2:
        sys.exit(__doc__)
    src, out = args[0], args[1]
    clips = args[2:] or DEFAULT_CLIPS
    os.makedirs(out, exist_ok=True)
    bones, par, ref = hp.skeleton(SKELETON)
    bind = fk(None, {}, bones, par, ref, 0)
    data = {"bones": bones, "bind": [list(p) + list(q) for p, q in bind], "clips": {}}
    rows = []
    for name in clips:
        path = os.path.join(src, name + ".hkx")
        if not os.path.exists(path):
            print(f"{name}: not in {src}, skipped")
            continue
        xml = to_xml(path)
        clip = Clip(xml, bones)
        tracks = {n: i for i, n in enumerate(clip.names)}
        n = int(re.search(r'numFrames">(\d+)', xml).group(1))
        picks = sorted({round(k * (n - 1) / frames_n) for k in range(frames_n)}) if n > 1 else [0]
        frames = {}
        for fr in picks:
            w = fk(clip, tracks, bones, par, ref, fr)
            if lean_deg:
                anim = w
                w = apply_lean(w, bones, par, lean_deg)
                if hands:
                    w = keep_hands(w, anim, bones, par)
            frames[str(fr)] = [list(p) + list(q) for p, q in w]
            wd = {bones[i]: w[i] for i in range(len(bones))}
            up = hp.qrot(wd["NPC Spine2 [Spn2]"][1], (0.0, 0.0, 1.0))
            pel_fwd = hp.qrot(wd[PELVIS][1], (0.0, 1.0, 0.0))
            lean = math.degrees(math.atan2(up[0] * pel_fwd[0] + up[1] * pel_fwd[1], up[2]))
            palms = [local(wd, PELVIS, tuple(a + b for a, b in zip(wd[h][0], hp.qrot(wd[h][1], PALM))))
                     for h in HANDS]
            wrist = [qangle(hp.qmul(inv(wd[f][1]), wd[h][1]), (0, 0, 0, 1)) for f, h in zip(FOREARMS, HANDS)]
            # how far forward of the chest the head hangs: Spine2 -> Head direction against vertical, degrees
            sh = tuple(a - b for a, b in zip(wd["NPC Head [Head]"][0], wd["NPC Spine2 [Spn2]"][0]))
            head = math.degrees(math.atan2(math.hypot(sh[0], sh[1]), sh[2]))
            rows.append((name, fr, lean, palms, wrist, head))
        data["clips"][name] = frames
        if vanilla:
            feet.append((name,) + foot_check(clip, tracks, os.path.join(vanilla, name + ".hkx"), bones, par, ref, n))
    jpath = os.path.join(out, "poses.json")
    json.dump(data, open(jpath, "w"))
    print(f"{'clip':20} {'frame':>5} {'lean':>6}   palm L (pelvis frame x,y,z)   palm R               "
          f"wrist L/R deg  head deg")
    for name, fr, lean, palms, wrist, head in rows:
        f = lambda v: "(" + " ".join(f"{x:6.1f}" for x in v) + ")"  # noqa: E731
        print(f"{name:20} {fr:5} {lean:6.1f}   {f(palms[0])} {f(palms[1])}   {wrist[0]:5.1f} {wrist[1]:5.1f}  "
              f"{head:5.1f}")
    for name, drift, low_new, low_van in feet:
        print(f"{name:20} feet: stance drift vs vanilla {drift:.2f}, lowest swing toe {low_new:.1f} "
              f"(vanilla {low_van:.1f})")
    render = os.path.join(HERE, "modesty_render.py")
    r = subprocess.run([BLENDER, "-b", "--factory-startup", "--python", render, "--", jpath, out],
                       capture_output=True, text=True)
    log = r.stdout + r.stderr
    open(os.path.join(out, "blender.log"), "w", encoding="utf-8").write(log)
    for line in log.splitlines():
        if line.startswith("MC "):
            print(line[3:])
    if r.returncode:
        print(log[-3000:])
        sys.exit("blender failed")


if __name__ == "__main__":
    main()
