"""Chains of Dominion's modesty set for men: a naked male slave covers himself while he stands, walks and runs.

Diary of Mine's male cover poses (DOMIdleMaleCovering / DOMIdleMaleShamed = ZaZAPCSHMA1/A2, PAHEZaZCoverSelfM) are
still full-body idles: a man who moved in one slid along with his legs frozen (owner, 08.12, Jervar). Women are covered
by tools/port_modesty.py (Dynamic Feminine Female Modesty's clips, female-only). There is no male set to carry over, so
this builds one: every vanilla male locomotion / standing / talking clip (Skyrim - Animations.bsa, animations\\male\\)
keeps its legs, pelvis and root, and every bone from the spine up (spine, neck, head, clavicles, arms, hands, fingers)
holds the cover pose of ZaZAPCSHMA1 (Diary of Mine / ZaZ Animation Pack, the pose DoM itself plays on men).

How: the vanilla clip is hkaSplineCompressedAnimation; only the rotation control points of the upper-body tracks are
overwritten with the cover rotation (re-quantized in the clip's own format), so the clip's byte layout, length, root
motion and annotations stay the vanilla ones. Positions (bone lengths) stay the male skeleton's own. Upper arm,
forearm and hand are then solved per control point (ik_pass, 15.12): the palms stay at one place on the pelvis and
the wrists take up the spine's lean.

Usage: python -I tools/male_modesty.py <folder with the vanilla clips of animations\\male\\> [--out <folder>]
  (the vanilla clips are kept in work\\DiaryOfMineNG\\vanilla_male_anims, from Skyrim - Animations.bsa)
  --out: build into another folder instead of the mod, for tools/modesty_check.py before deploying
  --config-only (alone): rewrite only config.json (conditions / priority), the clips stay as they are
Check every build on the body mesh before it goes to the game: tools/modesty_check.py (renders + numbers).
Rerunnable: rewrites a clip only when its bytes change; removes clips of ours that are no longer built.
"""
import hashlib
import json
import math
import os
import re
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
WORK = os.path.dirname(os.path.dirname(HERE))                       # <MO2>/work
MODS = os.path.join(os.path.dirname(WORK), "mods")
sys.path.insert(0, os.path.join(WORK, "CameraSwayFix", "tools"))
from splinehkx import Clip, decode_quat, ROT_SIZE  # noqa: E402
sys.path.insert(0, HERE)
from port_modesty import WHO, worn, cond, BODY, BOTTOM_PRIMARY, BOTTOM_SECONDARY, PRIORITY_MALE, write_json  # noqa: E402
import hkx_pose as hp  # noqa: E402

HKXC = os.path.join(WORK, "tools", "serde-hkx", "hkxc.exe")
SKELETON = os.path.join(WORK, "AmputatorNG", "anims", "skeleton.xml")  # 3rd person character skeleton, hkxc XML
COVER = os.path.join(MODS, "PAH Diary Of Mine", r"meshes\actors\character\animations\DiaryOfMine\ZaZAPCSHMA1.hkx")
DST = os.path.join(MODS, "Chains of Dominion",
                   r"meshes\actors\character\animations\OpenAnimationReplacer\ChainsOfDominion_Modesty\naked_male")
UPPER_ROOT = "NPC Spine [Spn0]"
WANTED = re.compile(r"^(mt_idle.*|mt_run.*|mt_walk.*|mt_sprintforward|npc_turn.*|dialogue.*)\.hkx$", re.I)

# Running cover (owner, 15.12): in the vanilla run and sprint the thigh swings up to 57-62 degrees from vertical,
# and with the standing cover pose the fingers came within 2-3 units of the thigh axis: the hands sank into the
# thighs and groin behind the penis. Standing is 11, the walk 6.7 (fine in game). For these clips the arms are
# flexed forward at the shoulders and the spine hunched a bit more, so the hands sit further in front of the
# crotch at the same height: thigh clearance 7.8 (run), 7.0 (sprint). Backward runs already clear (6.5+).
# In game (owner's screenshots, 15.12) the knee of the leg in the air still swept through the hands, so the swing
# is cut too: a man covering himself does not run knees-high. Only while that vanilla foot is off the ground (see
# thigh_limiter): stance, strike and push-off stay vanilla, the feet do not slide. Swing 62 -> 36 deg (run),
# 57 -> 40 (sprint); clearance 11.4 / ~11, as standing (11).
# Third step (owner, 15.12 evening): the run still read as "torso bends, hands sink into the groin and the torso",
# standing hands sat too far forward, and the wrists must bend so the palms stay over the groin whatever the spine
# does. Measured on the skinned body (tools/modesty_check.py): the cover pose is fixed to the spine, so in the run
# (spine 31 deg from vertical against 14 standing) the palms swung 8 units further out than standing and the knee came
# up into them; standing, the palms hovered ~4 units in front of the penis. Now the arm flexion and the extra spine
# pitch of the first step are gone, and every clip goes through ik_pass: at each control point of the upper arm,
# forearm and hand tracks the palms are put at one fixed place and orientation in the PELVIS frame (HAND_SHIFT from
# the standing cover pose), shoulder and elbow are solved as a two-bone chain (elbow kept in the cover pose's plane),
# and what orientation is left goes to the hand bone - the wrist bends, the palms do not follow the spine.
# Per clip group: (clip regex, thigh swing (cut start deg, share kept beyond it) or None, palm shift or None).
# The palm shift (pelvis frame, added to HAND_SHIFT) lifts the palms where a forward thigh at the foot strike - not
# cut, the stance stays vanilla - would push into the fingertips.
CLIP_PLAN = [
    (re.compile(r"^mt_sprintforward\.hkx$", re.I), (28.0, 0.2), (0.0, 0.0, 1.0)),
    (re.compile(r"^mt_run(forward|forwardleft|forwardright|left|right)\.hkx$", re.I), (30.0, 0.25), None),
]
IK_SIDES = (("NPC L UpperArm [LUar]", "NPC L Forearm [LLar]", "NPC L Hand [LHnd]"),
            ("NPC R UpperArm [RUar]", "NPC R Forearm [RLar]", "NPC R Hand [RHnd]"))
IK_BONES = {b for side in IK_SIDES for b in side}
HAND_REF_CLIP = "mt_idle.hkx"  # the palms' place: this clip at frame 0 with the cover pose, then HAND_SHIFT
# pelvis frame (x right, y forward, z up), units; from modesty_check.py runs: both palms 3 closer to the body than
# the cover pose (owner: standing, the hands sat too far forward); the right hand lies under the left one and its
# fingertips reach the left thigh, so it stays 1.5 further out (else 2.7 into the thigh on the weight-shift idles)
HAND_SHIFT = {"NPC L Hand [LHnd]": (0.0, -3.0, 0.0), "NPC R Hand [RHnd]": (0.0, -1.5, 0.0)}
FIT_ITER = 8
# Owner (15.12, 21:08 screenshots of a standing, leashed slave): the body bends far too much. The cover pose itself
# barely leans the spine (Spine0 / Spine2 within 2 deg of the vanilla male idle, Spine1 11) but drops the neck by 41
# deg and rolls the shoulders forward (clavicles 40 / 27 deg): hunched, head hanging. Of each of these bones' turn
# away from the vanilla idle (mt_idle frame 0) only this share is kept; the arms then follow the IK as before.
# With the shoulders back the forearms came to lie on the hips (1.6 units in, modesty_check.py) - and HipGuard, a
# procedural arm layer installed here, opens any arm that touches the body. The elbow plane is tipped outward by
# this weight (added to the cover pose's own elbow direction).
ELBOW_OUT = 0.5
LEAN_MAX = 16.0  # most forward lean of the chest from vertical (standing cover pose: 13.5), see spine_pass
POSTURE_KEEP = {"NPC Spine1 [Spn1]": 0.4, "NPC Neck [Neck]": 0.35,
                "NPC L Clavicle [LClv]": 0.3, "NPC R Clavicle [RClv]": 0.3}
# The sprint lands with the thigh 50-60 deg up and the foot on the ground: that thigh cannot be lowered without
# moving the foot, and it pushes through the fingertips (modesty_check.py: 3-4 units, ~350 vertices). While any
# thigh is raised more than PUSH_FROM degrees (in the pelvis frame) the palms give way along PUSH_DIR, PUSH_PER_DEG
# units per degree - the thigh pushes the hands, and they come back as it drops.
PUSH_FROM, PUSH_PER_DEG, PUSH_DIR = 22.0, 0.2, (0.0, 0.85, 0.53)
COM = "NPC COM [COM ]"
PELVIS = "NPC Pelvis [Pelv]"
LEGS = (("NPC L Thigh [LThg]", "NPC L Calf [LClf]"), ("NPC R Thigh [RThg]", "NPC R Calf [RClf]"))
FEET = ("NPC L Foot [Lft ]", "NPC R Foot [Rft ]")
AIR_FROM, AIR_FULL = 4.0, 12.0  # vanilla foot height (units) where the thigh cut starts / is full
TOES = {"NPC L Foot [Lft ]": "NPC L Toe0 [LToe]", "NPC R Foot [Rft ]": "NPC R Toe0 [RToe]"}
KNEE_MAX = 60.0  # the most extra knee bend knee_fold may add
PRIORITY = PRIORITY_MALE  # between the women's naked and topless (port_modesty.py): no overlap, they are IsFemale
CONFIG = {
    "name": "Naked male slave covers himself",
    "description": "Vanilla male locomotion and idles with the upper body in Diary of Mine's male cover pose "
                   "(ZaZAPCSHMA1); our own conditions (tools/male_modesty.py).",
    "priority": PRIORITY,
    "conditions": [cond("IsFemale", True)] + WHO[1:] + [
        worn(BODY, True), cond("OR", True, Conditions=[worn(BOTTOM_PRIMARY, False), worn(BOTTOM_SECONDARY, False)])],
    "requiredBehaviorProjectName": "DefaultMale",
    "hasCustomBlendTimeOnLoop": True,
    "blendTimeOnLoop": 1.0,
}


def skeleton():
    s = open(SKELETON, encoding="utf-8").read()
    part = s[s.index('name="parentIndices"'):]
    parents = [int(x) for x in re.search(r'numelements="\d+">([^<]*)<', part).group(1).split()]
    names = re.findall(r'<hkparam name="name">([^<]*)</hkparam>', s[s.index('name="bones"'):s.index('name="referencePose"')])
    assert len(parents) == len(names), (len(parents), len(names))
    return names, parents


def upper_body(names, parents):
    root = names.index(UPPER_ROOT)
    out = set()
    for i in range(len(names)):
        j = i
        while j >= 0:
            if j == root:
                out.add(i)
                break
            j = parents[j]
    return out


def to_xml(hkx):
    fd, out = tempfile.mkstemp(suffix=".xml")
    os.close(fd)
    r = subprocess.run([HKXC, "convert", "-i", hkx, "-o", out, "-v", "xml"], capture_output=True, text=True)
    if r.returncode or not os.path.getsize(out):
        raise RuntimeError(f"hkxc failed on {hkx}: {r.stderr.strip()[:300]}")
    xml = open(out, encoding="utf-8").read()
    os.remove(out)
    return xml


def encode_quat(q, quant):
    """inverse of splinehkx.decode_quat: the largest component is dropped (stored by index), the sign of q is
    chosen so it is positive"""
    if quant == 5:
        return struct.pack("<4f", *q)
    q = list(q)
    n = math.sqrt(sum(v * v for v in q))
    q = [v / n for v in q]
    # the sign of q is kept (the dropped largest component's sign has its own bit), so a track whose points are in
    # one hemisphere stays so, as in every vanilla clip
    shift = max(range(4), key=lambda i: abs(q[i]))
    neg = 1 if q[shift] < 0 else 0
    rest = [q[i] for i in range(4) if i != shift]
    if quant == 1:  # THREECOMP40: 3 x 12 bit, shift 2 bit, sign 1 bit
        frac, half, mask = 0.000345436, 2047, 4095
        codes = [max(0, min(mask, round(v / frac) + half)) for v in rest]
        c = codes[0] | codes[1] << 12 | codes[2] << 24 | shift << 36 | neg << 38
        return c.to_bytes(5, "little")
    if quant == 2:  # THREECOMP48: 3 x 15 bit; x bit15 = shift bit0, y bit15 = shift bit1, z bit15 = sign
        frac, half, mask = 0.000043161, 0x7FFF >> 1, 0x7FFF
        codes = [max(0, min(mask, round(v / frac) + half)) for v in rest]
        x = codes[0] | ((shift & 1) << 15)
        y = codes[1] | (((shift >> 1) & 1) << 15)
        z = codes[2] | (neg << 15)
        return struct.pack("<HHH", x, y, z)
    raise ValueError(f"rotation quantization {quant} not supported")


def angle(a, b):
    d = abs(sum(x * y for x, y in zip(a, b)))
    return 2 * math.degrees(math.acos(min(1.0, d)))


def cover_pose(names):
    clip = Clip(to_xml(COVER), names)
    pose = {}
    for i, name in enumerate(clip.names):
        t = clip.blocks[0][i]
        pose[name] = t.rot.value(clip.data, 0)  # first control point = the value at t = 0
    return pose


def softened(pose, vanilla_idle, names):
    """the cover pose with POSTURE_KEEP of each listed bone's turn away from the vanilla idle (normalized lerp)"""
    clip = Clip(to_xml(vanilla_idle), names)
    tracks = {n: i for i, n in enumerate(clip.names)}
    out = dict(pose)
    for b, keep in POSTURE_KEEP.items():
        v = hp.local_at(clip, tracks[b], 0.0)[1]
        c = pose[b]
        if dot(v, c) < 0:
            c = tuple(-x for x in c)
        out[b] = unit(tuple(x + (y - x) * keep for x, y in zip(v, c)))
    return out


def axis_angle(u, deg):
    s = math.sin(math.radians(deg) / 2)
    return (u[0] * s, u[1] * s, u[2] * s, math.cos(math.radians(deg) / 2))


def inv(q):
    return (-q[0], -q[1], -q[2], q[3])


def add(a, b):
    return tuple(x + y for x, y in zip(a, b))


def sub(a, b):
    return tuple(x - y for x, y in zip(a, b))


def scale(a, s):
    return tuple(x * s for x in a)


def norm(v):
    return math.sqrt(sum(x * x for x in v))


def between(a, b):
    """shortest rotation taking direction a to direction b"""
    a, b = unit(a), unit(b)
    c = cross(a, b)
    d = dot(a, b)
    if d < -0.999999:  # opposite: any perpendicular axis
        axis = unit(cross(a, (1.0, 0.0, 0.0) if abs(a[0]) < 0.9 else (0.0, 1.0, 0.0)))
        return axis_angle(axis, 180.0)
    q = (c[0], c[1], c[2], 1.0 + d)
    n = math.sqrt(sum(x * x for x in q))
    return tuple(x / n for x in q)


class Pose:
    """world transforms of a clip's bones at time t, from the clip data as it stands (so the cover pose and the leg
    cut already written are what the IK sees, as the game will)"""

    def __init__(self, clip, names, parents, ref, t):
        self.clip, self.names, self.parents, self.ref, self.t = clip, names, parents, ref, t
        self.tracks = {n: i for i, n in enumerate(clip.names)}
        self.memo = {}

    def local(self, b):
        if b in self.tracks:
            return hp.local_at(self.clip, self.tracks[b], self.t)
        return self.ref[self.names.index(b)]

    def world(self, b):
        if b not in self.memo:
            lp, lq = self.local(b)
            p = self.parents[self.names.index(b)]
            if p < 0:
                self.memo[b] = (lp, lq)
            else:
                pp, pq = self.world(self.names[p])
                self.memo[b] = (add(pp, hp.qrot(pq, lp)), hp.qmul(pq, lq))
        return self.memo[b]


def hand_targets(clip, names, parents, ref):
    """{hand bone: (position, rotation) in the pelvis frame} - the cover pose's palms in this clip at frame 0,
    moved by HAND_SHIFT"""
    pose = Pose(clip, names, parents, ref, 0.0)
    pp, pq = pose.world(PELVIS)
    out = {}
    for _, _, hand in IK_SIDES:
        hp_, hq = pose.world(hand)
        out[hand] = (add(hp.qrot(inv(pq), sub(hp_, pp)), HAND_SHIFT[hand]), hp.qmul(inv(pq), hq))
    return out


def shifted(targets, shift):
    return {h: (add(p, shift), q) for h, (p, q) in targets.items()}


def solve_arms(pose, targets):
    """{bone: local rotation} for upper arm, forearm and hand of both sides: the hand bone lands on its target
    (pelvis frame), the elbow stays in the plane the cover pose's elbow makes with shoulder and target"""
    pp, pq = pose.world(PELVIS)
    lift = 0.0
    for thigh, calf in LEGS:
        bone = pose.ref[pose.names.index(calf)][0]
        d0 = unit(hp.qrot(pose.ref[pose.names.index(thigh)][1], bone))
        d = unit(hp.qrot(pose.local(thigh)[1], bone))
        if d[1] > d0[1]:  # forward of standing
            lift = max(lift, math.degrees(math.acos(max(-1.0, min(1.0, dot(d, d0))))))
    push = scale(PUSH_DIR, PUSH_PER_DEG * max(0.0, lift - PUSH_FROM))
    out = {}
    for ua, fa, hand in IK_SIDES:
        tpos, trot = targets[hand]
        P = add(pp, hp.qrot(pq, add(tpos, push)))
        Qh = hp.qmul(pq, trot)
        S, Qu0 = pose.world(ua)
        E0, Qf0 = pose.world(fa)
        _, Qc = pose.world(pose.names[pose.parents[pose.names.index(ua)]])
        L1 = norm(pose.local(fa)[0])
        hand_off = pose.local(hand)[0]
        L2 = norm(hand_off)
        a = sub(P, S)
        d = min(norm(a), L1 + L2 - 0.01)
        d = max(d, abs(L1 - L2) + 0.01)
        ah = unit(a)
        e0 = sub(E0, S)
        pole = unit(sub(e0, scale(ah, dot(e0, ah))))
        side = hp.qrot(pq, (-1.0 if ua.startswith("NPC L") else 1.0, 0.0, 0.0))  # away from the body's midline
        outward = sub(side, scale(ah, dot(side, ah)))
        nh = unit(add(pole, scale(unit(outward), ELBOW_OUT)))
        along = (L1 * L1 - L2 * L2 + d * d) / (2 * d)
        h = math.sqrt(max(0.0, L1 * L1 - along * along))
        E = add(S, add(scale(ah, along), scale(nh, h)))
        R1 = between(e0, sub(E, S))
        Qu = hp.qmul(R1, Qu0)
        Qf1 = hp.qmul(R1, Qf0)
        R2 = between(hp.qrot(Qf1, hand_off), sub(P, E))
        Qf = hp.qmul(R2, Qf1)
        out[ua] = hp.qmul(inv(Qc), Qu)
        out[fa] = hp.qmul(inv(Qu), Qf)
        out[hand] = hp.qmul(inv(Qf), Qh)
    return out


def hemisphere(qs):
    out = [tuple(qs[0])]
    for q in qs[1:]:
        out.append(tuple(-x for x in q) if dot(q, out[-1]) < 0 else tuple(q))
    return out


def spline_q(knots, deg, pts, u):
    q = hp.deboor(knots, [list(p) for p in pts], deg, u)
    n = math.sqrt(sum(x * x for x in q))
    return tuple(x / n for x in q)


def fit_track(knots, deg, us, ys):
    """control points whose spline passes through rotations ys at abscissae us (collocation by fixed-point
    iteration, starting from ys themselves; the spline is evaluated as the game does: hemisphere-aligned,
    componentwise B-spline, normalized)"""
    ys = hemisphere(ys)
    c = [list(y) for y in ys]
    for _ in range(FIT_ITER):
        for k, u in enumerate(us):
            s = spline_q(knots, deg, c, u)
            if dot(s, ys[k]) < 0:
                s = tuple(-x for x in s)
            c[k] = list(unit([c[k][j] + ys[k][j] - s[j] for j in range(4)]))
    return [tuple(x) for x in c]


def spine_pass(clip, names, parents, ref, expect):
    """turn Spine0 back, per control point, wherever the chest (Spine2's up axis) leans forward more than LEAN_MAX
    degrees from vertical toward the pelvis' facing: the vanilla run (23 deg with the cover pose) and sprint (31)
    lean the body forward, a man covering himself runs upright"""
    i = clip.names.index(UPPER_ROOT)
    m = int(re.search(r'maxFramesPerBlock">(\d+)', clip.xml).group(1))
    frames = int(re.search(r'numFrames">(\d+)', clip.xml).group(1))

    def solved(t):
        pose = Pose(clip, names, parents, ref, t)
        _, qs = pose.world(UPPER_ROOT)
        _, qc = pose.world(COM)
        _, pq = pose.world(PELVIS)
        up = hp.qrot(pose.world("NPC Spine2 [Spn2]")[1], (0.0, 0.0, 1.0))
        fwd = hp.qrot(pq, (0.0, 1.0, 0.0))
        fwd = unit((fwd[0], fwd[1], 0.0))
        lean = math.degrees(math.atan2(dot(up, fwd), up[2]))
        q = pose.local(UPPER_ROOT)[1]
        if lean <= LEAN_MAX:
            return q
        lateral = cross(fwd, (0.0, 0.0, 1.0))  # the body's right: a turn about it by +deg tips the chest back
        return hp.qmul(axis_angle(hp.qrot(inv(qc), lateral), lean - LEAN_MAX), q)

    plan = []
    at = point_frames(clip, i)
    for b, tracks in enumerate(clip.blocks):
        rot = tracks[i].rot
        if not rot.offsets:
            continue
        if not rot.knots or rot.degree == 0:
            first, last = b * (m - 1), min((b + 1) * (m - 1), frames - 1)
            vals = [solved((first + last) / 2.0)] * len(rot.offsets)
        else:
            vals = fit_track(rot.knots, rot.degree, [g - b * (m - 1) for g in at[b]], [solved(g) for g in at[b]])
        plan.append((b, rot, vals))
    for b, rot, vals in plan:
        for k, (off, q) in enumerate(zip(rot.offsets, vals)):
            enc = encode_quat(q, rot.quant)
            clip.data[off:off + len(enc)] = enc
            expect[(i, b, k)] = q


def ik_pass(clip, names, parents, ref, targets, expect):
    """overwrite the arm chain's rotation control points of clip.data with the IK solution"""
    m = int(re.search(r'maxFramesPerBlock">(\d+)', clip.xml).group(1))
    frames = int(re.search(r'numFrames">(\d+)', clip.xml).group(1))
    cache = {}

    def solved(t):
        key = round(t, 4)
        if key not in cache:
            cache[key] = solve_arms(Pose(clip, names, parents, ref, t), targets)
        return cache[key]

    # solve everything against the cover-pose data first, then write (a written forearm must not move the
    # shoulder or elbow the other tracks were solved for)
    plan = []
    for i, name in enumerate(clip.names):
        if name not in IK_BONES:
            continue
        at = point_frames(clip, i)
        for b, tracks in enumerate(clip.blocks):
            rot = tracks[i].rot
            if not rot.offsets:
                continue
            if not rot.knots or rot.degree == 0:  # one value for the block: the solution at its middle frame
                first, last = b * (m - 1), min((b + 1) * (m - 1), frames - 1)  # (a short clip ends inside it)
                vals = [solved((first + last) / 2.0)[name]] * len(rot.offsets)
            else:
                us = [g - b * (m - 1) for g in at[b]]
                ys = [solved(g)[name] for g in at[b]]
                vals = fit_track(rot.knots, rot.degree, us, ys)
            plan.append((i, b, rot, vals))
    for i, b, rot, vals in plan:
        for k, (off, q) in enumerate(zip(rot.offsets, vals)):
            enc = encode_quat(q, rot.quant)
            clip.data[off:off + len(enc)] = enc
            expect[(i, b, k)] = q


def foot_heights(xml, names, parents):
    """{foot bone: [height above the clip's lowest foot, per frame]} of a clip, by forward kinematics"""
    clip = Clip(xml, names)
    _, _, ref = hp.skeleton(SKELETON)
    tracks = {n: i for i, n in enumerate(clip.names)}
    n = int(re.search(r'numFrames">(\d+)', xml).group(1))
    feet = [FEET[0], FEET[1]]
    out = {f: [] for f in feet}
    for fr in range(n):
        world = [None] * len(names)
        for bi, name in enumerate(names):
            lp, lq = hp.local_at(clip, tracks[name], fr) if name in tracks else ref[bi]
            p = parents[bi]
            if p < 0:
                world[bi] = (lp, lq)
            else:
                pp, pq = world[p]
                v = hp.qrot(pq, lp)
                world[bi] = ((pp[0] + v[0], pp[1] + v[1], pp[2] + v[2]), hp.qmul(pq, lq))
        for f in feet:
            out[f].append(world[names.index(f)][0][2])
    floor = min(min(v) for v in out.values())
    return {f: [z - floor for z in v] for f, v in out.items()}


def thigh_limiter(names, parents, xml, start_deg, keep):
    """f(bone, q, frame) -> q: while the vanilla foot of that leg is in the air, a thigh swung forward more than
    start_deg from its standing direction (in the pelvis frame) keeps only `keep` of the swing beyond it - turned
    straight back toward standing, so its twist stays. The cut fades in from AIR_FROM to AIR_FULL units of foot height:
    a foot on the ground (stance, strike, push-off) keeps the vanilla thigh, so nothing slides."""
    bones, _, ref = hp.skeleton(SKELETON)
    assert bones == names
    rest = {}
    for i, b in enumerate(names):
        p = parents[i]
        rest[b] = ref[i][1] if p < 0 else hp.qmul(rest[names[p]], ref[i][1])
    forward = hp.qrot(inv(rest[PELVIS]), (0.0, 1.0, 0.0))
    heights = foot_heights(xml, names, parents)
    data = {}
    for (thigh, calf), foot in zip(LEGS, FEET):
        assert names[parents[names.index(thigh)]] == PELVIS
        bone = ref[names.index(calf)][0]  # the calf joint in the thigh frame: the thigh bone's own direction
        data[thigh] = (bone, unit(hp.qrot(ref[names.index(thigh)][1], bone)), heights[foot])

    def air(z, frame):
        n = len(z)
        frame = max(0.0, min(n - 1.0, frame))
        i = int(frame)
        h = z[i] if i + 1 >= n else z[i] + (z[i + 1] - z[i]) * (frame - i)
        return max(0.0, min(1.0, (h - AIR_FROM) / (AIR_FULL - AIR_FROM)))

    vclip = Clip(xml, names)
    knee_of = {calf: (thigh, foot) for (thigh, calf), foot in zip(LEGS, FEET)}

    def cut(name, q, frame):
        """(axis in the pelvis frame, degrees) the thigh q is turned back by, or None"""
        bone, d0, z = data[name]
        w = air(z, frame)
        d = unit(hp.qrot(q, bone))
        a = math.degrees(math.acos(max(-1.0, min(1.0, dot(d, d0)))))
        if w <= 0.0 or a <= start_deg or dot([x - y for x, y in zip(d, d0)], forward) <= 0:
            return None
        return unit(cross(d, d0)), (a - start_deg) * (1.0 - keep) * w

    def knee_fold(thigh, calf, foot, frame):
        """(axis in the calf's parent frame, degrees): the extra knee bend that keeps the ankle and the toe of the
        cut leg at least as high as in the vanilla clip at this frame (a shorter swing with a straight-hanging shin
        drags the toe: sprint toe -0.2 against vanilla 3.7)"""
        pose = Pose(vclip, names, parents, ref, frame)
        tp, tq = pose.local(thigh)
        c = cut(thigh, tq, frame)
        if c is None:
            return None
        pp, pq = pose.world(PELVIS)
        cp, cq = pose.local(calf)
        fp, fq = pose.local(foot)
        op = pose.local(TOES[foot])[0]
        hip = add(pp, hp.qrot(pq, tp))

        def heights(thq, caq):
            wt = hp.qmul(pq, thq)
            wc = hp.qmul(wt, caq)
            ankle = add(add(hip, hp.qrot(wt, cp)), hp.qrot(wc, fp))
            return ankle[2], add(ankle, hp.qrot(hp.qmul(wc, fq), op))[2]

        want = heights(tq, cq)
        nt = hp.qmul(axis_angle(*c), tq)
        axis = hp.qrot(inv(nt), c[0])

        def clears(deg):
            got = heights(nt, hp.qmul(axis_angle(axis, deg), cq))
            return got[0] >= want[0] - 0.05 and got[1] >= want[1] - 0.05

        if clears(0.0):
            return None
        lo, hi = 0.0, KNEE_MAX
        if not clears(hi):
            return axis, hi
        for _ in range(20):
            mid = (lo + hi) / 2
            lo, hi = (lo, mid) if clears(mid) else (mid, hi)
        return axis, hi

    def limit(name, q, frame):
        if name in data:
            c = cut(name, q, frame)
            return q if c is None else hp.qmul(axis_angle(*c), q)
        if name in knee_of:
            k = knee_fold(knee_of[name][0], name, knee_of[name][1], frame)
            return q if k is None else hp.qmul(axis_angle(*k), q)
        return q
    return limit


def point_frames(clip, i):
    """the frame each rotation control point of track i stands for (its Greville abscissa), over all blocks"""
    m = int(re.search(r'maxFramesPerBlock">(\d+)', clip.xml).group(1))
    out = []
    for b, tracks in enumerate(clip.blocks):
        rot = tracks[i].rot
        k_n, deg = rot.knots, rot.degree
        pts = []
        for k in range(len(rot.offsets)):
            if not k_n or deg == 0:
                pts.append(b * (m - 1) + 0.0)
            else:
                pts.append(b * (m - 1) + sum(k_n[k + 1:k + deg + 1]) / deg)
        out.append(pts)
    return out


def unit(v):
    n = math.sqrt(sum(x * x for x in v))
    return tuple(x / n for x in v)


def dot(a, b):
    return sum(x * y for x, y in zip(a, b))


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def plan_for(src, names, parents):
    """(leg function or None, extra palm shift) for the vanilla clip src"""
    for rx, thigh, shift in CLIP_PLAN:
        if rx.match(os.path.basename(src)):
            return (thigh_limiter(names, parents, to_xml(src), *thigh) if thigh else None), shift or (0.0, 0.0, 0.0)
    return None, (0.0, 0.0, 0.0)


def cover_clip(src, names, upper, pose, legs, expect):
    """the vanilla clip with the cover pose written above the spine and the leg function applied below it"""
    clip = Clip(to_xml(src), names)
    original = bytes(clip.data)
    changed = skipped = 0
    for i, name in enumerate(clip.names):
        if legs and i not in upper:
            at = point_frames(clip, i)
            for b, tracks in enumerate(clip.blocks):
                rot = tracks[i].rot
                prev = None
                for k, off in enumerate(rot.offsets):
                    q = rot.value(clip.data, k)
                    new = legs(name, q, at[b][k])
                    if prev is not None and dot(new, prev) < 0:
                        new = tuple(-x for x in new)
                    if new is not q:
                        enc = encode_quat(new, rot.quant)
                        clip.data[off:off + len(enc)] = enc
                        expect[(i, b, k)] = new
                    prev = new
            continue
        if i not in upper or name not in pose:
            continue
        target = pose[name]
        for b, tracks in enumerate(clip.blocks):
            rot = tracks[i].rot
            if not rot.offsets:  # takes the default (identity), no bytes to hold another value
                if angle(target, (0.0, 0.0, 0.0, 1.0)) > 1.0:
                    skipped += 1
                continue
            enc = encode_quat(target, rot.quant)
            assert len(enc) == ROT_SIZE[rot.quant]
            for k, off in enumerate(rot.offsets):
                clip.data[off:off + len(enc)] = enc
                expect[(i, b, k)] = target
            changed += 1
    return clip, original, changed, skipped


def build_clip(src, names, parents, ref, upper, pose, targets, legs=None):
    expect = {}
    clip, original, changed, skipped = cover_clip(src, names, upper, pose, legs, expect)
    spine_pass(clip, names, parents, ref, expect)
    ik_pass(clip, names, parents, ref, targets, expect)
    binary = open(src, "rb").read()
    if binary.count(original) != 1:
        raise RuntimeError(f"{os.path.basename(src)}: the spline data block is not found exactly once in the file")
    out = binary.replace(original, bytes(clip.data))
    return out, changed, skipped, expect


def verify(path, names, upper, vanilla, expect):
    """the written clip decodes to what was meant: cover pose / IK above the spine, the vanilla clip (after the leg
    function) below it; (worst cover/IK error, worst leg error) in degrees"""
    got = Clip(to_xml(path), names)
    ref = Clip(to_xml(vanilla), names)
    worst_up = worst_low = 0.0
    for i, name in enumerate(got.names):
        for b, tracks in enumerate(got.blocks):
            rot = tracks[i].rot
            for k in range(len(rot.offsets)):
                q = rot.value(got.data, k)
                want = expect.get((i, b, k)) or ref.blocks[b][i].rot.value(ref.data, k)
                if i in upper:
                    worst_up = max(worst_up, angle(q, want))
                else:
                    worst_low = max(worst_low, angle(q, want))
    return worst_up, worst_low


def main():
    args = [a for a in sys.argv[1:]]
    dst = DST
    if args == ["--config-only"]:  # conditions / priority changed, the clips did not
        cfg = write_json(os.path.join(dst, "config.json"), CONFIG)
        print(f"naked_male: config {'written' if cfg else 'unchanged'} -> {dst}")
        return
    if "--out" in args:  # build somewhere else (an offline check before the mod folder)
        dst = args[args.index("--out") + 1]
        del args[args.index("--out"):args.index("--out") + 2]
    if len(args) != 1 or not os.path.isdir(args[0]):
        sys.exit(__doc__)
    src_dir = args[0]
    names, parents = skeleton()
    bones, _, ref = hp.skeleton(SKELETON)
    assert bones == names
    upper = upper_body(names, parents)
    cover = cover_pose(names)
    # the palms' place comes from the full cover pose; the straighter posture only changes how the arms reach it
    idle, _, _, _ = cover_clip(os.path.join(src_dir, HAND_REF_CLIP), names, upper, cover, None, {})
    targets = hand_targets(idle, names, parents, ref)
    pose = softened(cover, os.path.join(src_dir, HAND_REF_CLIP), names)
    os.makedirs(os.path.join(dst, "male"), exist_ok=True)
    written = kept = 0
    built = set()
    for f in sorted(os.listdir(src_dir)):
        if not WANTED.match(f):
            continue
        src = os.path.join(src_dir, f)
        legs, shift = plan_for(src, names, parents)
        data, changed, skipped, expect = build_clip(src, names, parents, ref, upper, pose,
                                                    shifted(targets, shift), legs)
        out = os.path.join(dst, "male", f)
        built.add(f.lower())
        if os.path.exists(out) and open(out, "rb").read() == data:
            kept += 1
        else:
            # a new file, not a write into the old one: mods\ files are hard-linked from snapshot backups
            # (work\backups\npc_state_2026-12-10\links), and an in-place write would change the backup too
            with open(out + ".tmp", "wb") as fh:
                fh.write(data)
            os.replace(out + ".tmp", out)
            written += 1
        up, low = verify(out, names, upper, src, expect)
        # a re-encoded rotation (THREECOMP40) rounds to ~0.04 deg; untouched leg bytes must match exactly
        flag = "" if up < 0.2 and low < (0.1 if legs else 0.01) else "   <<< CHECK"
        print(f"{f:34} tracks set {changed:3}, identity-default left {skipped}, cover/IK err {up:.3f} deg, "
              f"legs vs vanilla {low:.3f} deg{flag}")
    removed = 0
    for f in os.listdir(os.path.join(dst, "male")):
        if f.lower().endswith(".hkx") and f.lower() not in built:
            os.remove(os.path.join(dst, "male", f))
            removed += 1
    cfg = write_json(os.path.join(dst, "config.json"), CONFIG)
    h = hashlib.md5()
    for f in sorted(built):
        h.update(open(os.path.join(dst, "male", f), "rb").read())
    print(f"naked_male: {len(built)} clip(s), {written} written, {kept} unchanged, {removed} removed, config "
          f"{'written' if cfg else 'unchanged'}, set MD5 {h.hexdigest().upper()} -> {dst}")


if __name__ == "__main__":
    main()
