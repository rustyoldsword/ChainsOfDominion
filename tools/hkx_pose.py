"""Where are the two actors of a paired clip: forward kinematics of hkaSplineCompressedAnimation (hkxc XML).
Usage: python -I pose.py <skel.xml> <A1.xml> <A2.xml> [...pairs]"""
import math
import os
import re
import sys

# splinehkx.py (the spline-compressed animation decoder) lives in the CameraSwayFix project next to this one
sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))),
                                'CameraSwayFix', 'tools'))
from splinehkx import Clip, skeleton_bones, decode_quat  # noqa: E402
import struct  # noqa: E402


def qmul(a, b):
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return (aw * bx + ax * bw + ay * bz - az * by,
            aw * by - ax * bz + ay * bw + az * bx,
            aw * bz + ax * by - ay * bx + az * bw,
            aw * bw - ax * bx - ay * by - az * bz)


def qrot(q, v):
    p = qmul(qmul(q, (v[0], v[1], v[2], 0.0)), (-q[0], -q[1], -q[2], q[3]))
    return p[:3]


def deboor(knots, pts, deg, u):
    n = len(pts) - 1
    if n == 0 or deg == 0:
        return pts[0]
    i = deg
    while i < n and knots[i + 1] <= u:
        i += 1
    d = [list(pts[j + i - deg]) for j in range(deg + 1)]
    for r in range(1, deg + 1):
        for j in range(deg, r - 1, -1):
            lo, hi = knots[j + i - deg], knots[j + 1 + i - r]
            a = 0.0 if hi == lo else (u - lo) / (hi - lo)
            d[j] = [(1 - a) * x + a * y for x, y in zip(d[j - 1], d[j])]
    return d[deg]


def skeleton(path):
    s = open(path, encoding='utf-8').read()
    bones = skeleton_bones(path)
    par = [int(x) for x in re.search(r'parentIndices" numelements="\d+">([^<]*)<', s).group(1).split()]
    ref = re.search(r'referencePose" numelements="\d+">([^<]*)<', s).group(1)
    tup = [tuple(float(x) for x in t.split()) for t in re.findall(r'\(([^)]*)\)', ref)]
    pose = [(tup[3 * i], tup[3 * i + 1]) for i in range(len(bones))]
    return bones, par, pose


def local_at(clip, i, frame):
    m = int(re.search(r'maxFramesPerBlock">(\d+)', clip.xml).group(1))
    b = min(len(clip.blocks) - 1, int(frame // (m - 1)))
    u = frame - b * (m - 1)
    t = clip.blocks[b][i]
    pos = []
    for ax in range(3):
        if ax in t.pos.minmax:
            pts = [[t.pos.point_values(clip.data, k)[ax]] for k in range(len(t.pos.points))]
            pos.append(deboor(t.pos.knots, pts, t.pos.degree, u)[0])
        elif ax in t.pos.static:
            pos.append(struct.unpack_from('<f', clip.data, t.pos.static[ax])[0])
        else:
            pos.append(0.0)
    if t.rot.knots:
        qs = [list(t.rot.value(clip.data, k)) for k in range(len(t.rot.offsets))]
        for k in range(1, len(qs)):  # keep the hemisphere
            if sum(x * y for x, y in zip(qs[k], qs[k - 1])) < 0:
                qs[k] = [-x for x in qs[k]]
        q = deboor(t.rot.knots, qs, t.rot.degree, u)
        n = math.sqrt(sum(x * x for x in q))
        q = tuple(x / n for x in q)
    else:
        q = t.rot.value(clip.data, 0)
    return tuple(pos), q


def world(clip, skel, frame):
    bones, par, ref = skel
    tracks = {n: i for i, n in enumerate(clip.names)}
    out = [None] * len(bones)
    for bi, name in enumerate(bones):
        lp, lq = local_at(clip, tracks[name], frame) if name in tracks else ref[bi]
        p = par[bi]
        if p < 0:
            out[bi] = (lp, lq)
        else:
            pp, pq = out[p]
            v = qrot(pq, lp)
            out[bi] = ((pp[0] + v[0], pp[1] + v[1], pp[2] + v[2]), qmul(pq, lq))
    return {bones[i]: out[i][0] for i in range(len(bones))}


def get(w, key):
    for k, v in w.items():
        if k.startswith(key):
            return v
    raise KeyError(key)


def dist(a, b):
    return math.sqrt(sum((x - y) ** 2 for x, y in zip(a, b)))


def fmt(v):
    return '(' + ' '.join(f'{x:6.1f}' for x in v) + ')'


def facing(w):
    l, r = get(w, 'NPC L Thigh'), get(w, 'NPC R Thigh')
    rx, ry = r[0] - l[0], r[1] - l[1]
    fx, fy = -ry, rx  # up x right
    return math.degrees(math.atan2(fx, fy))  # 0 = +Y (the anchor's forward), 90 = +X


def main():
    skel = skeleton(sys.argv[1])
    args = sys.argv[2:]
    for a1p, a2p in zip(args[0::2], args[1::2]):
        c1, c2 = Clip(open(a1p, encoding="utf-8").read(), skel[0]), Clip(open(a2p, encoding="utf-8").read(), skel[0])
        f1 = int(re.search(r'numFrames">(\d+)', c1.xml).group(1))
        dur = float(re.search(r'name="duration">([^<]*)', c1.xml).group(1))
        print(f'== {a1p.split(chr(92))[-1][:-4]} + A2   {dur:.2f} s')
        for frac in (0.0, 0.5, 1.0):
            fr = (f1 - 1) * frac
            w1, w2 = world(c1, skel, fr), world(c2, skel, fr)
            h1, n1, p1 = get(w1, 'NPC Head ['), get(w1, 'NPC Neck'), get(w1, 'NPC Pelvis')
            p2, lh, rh = get(w2, 'NPC Pelvis'), get(w2, 'NPC L Hand'), get(w2, 'NPC R Hand')
            f = math.radians(facing(w1))
            dx, dy = p2[0] - p1[0], p2[1] - p1[1]
            ahead = dx * math.sin(f) + dy * math.cos(f)  # >0: A2 in front of A1, <0: behind
            print(f'  t={frac:.1f}: A1 pelvis z {p1[2]:5.1f} head z {h1[2]:5.1f} faces {facing(w1):6.0f} | '
                  f'A2 pelvis z {p2[2]:5.1f} head z {get(w2, "NPC Head [")[2]:5.1f} faces {facing(w2):6.0f} | '
                  f'A2 {"behind" if ahead < 0 else "in front"} {abs(ahead):5.1f} | hands->A1 neck L {dist(lh, n1):5.1f} R {dist(rh, n1):5.1f}')


if __name__ == '__main__':
    main()
