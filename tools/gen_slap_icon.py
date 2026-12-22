r"""Write the inventory icon of the "Slap with hand" weapon: an open palm with motion strokes, drawn here as vector
shapes (our own art, nothing taken from other icon packs). Idempotent: same input, same bytes.

python -I tools\gen_slap_icon.py <output .swf>

SWF version 10, ActionScript 2 (SkyUI / Inventory Interface Information Injector), 128x128 stage; frame 1: stop() and an
invisible 128x128 size box kept on every frame; frame 2 labelled "cod_slap" holds the icon as one movie clip - the
layout of the icon packs I4 already shows. White fill so I4's iconColor can tint it.
"""
import math
import struct
import sys

TW = 20          # twips per pixel
FILL = (0xFF, 0xFF, 0xFF)   # white; --preview draws it black to look at it on a light background
LABEL = 'cod_slap'


class Bits:
    def __init__(self):
        self.out = bytearray()
        self.acc = 0
        self.n = 0

    def ub(self, v, n):
        for i in range(n - 1, -1, -1):
            self.acc = (self.acc << 1) | ((v >> i) & 1)
            self.n += 1
            if self.n == 8:
                self.out.append(self.acc)
                self.acc = self.n = 0

    def sb(self, v, n):
        self.ub(v & ((1 << n) - 1), n)

    def flush(self):
        if self.n:
            self.out.append(self.acc << (8 - self.n))
            self.acc = self.n = 0
        return bytes(self.out)


def sbits(*vals):
    n = 1
    for v in vals:
        while not (-(1 << (n - 1)) <= v < (1 << (n - 1))):
            n += 1
    return n


def rect(xmin, xmax, ymin, ymax):
    b = Bits()
    n = max(sbits(xmin, xmax, ymin, ymax), 1)
    b.ub(n, 5)
    for v in (xmin, xmax, ymin, ymax):
        b.sb(v, n)
    return b.flush()


def tag(code, body):
    if len(body) < 0x3F:
        return struct.pack('<H', (code << 6) | len(body)) + body
    return struct.pack('<HI', (code << 6) | 0x3F, len(body)) + body


def rounded_rect(x0, y0, x1, y1, r):
    """clockwise path (y down) as ('M', p) / ('L', p) / ('Q', ctrl, p) in pixels"""
    return [('M', (x0 + r, y0)), ('L', (x1 - r, y0)), ('Q', (x1, y0), (x1, y0 + r)), ('L', (x1, y1 - r)),
            ('Q', (x1, y1), (x1 - r, y1)), ('L', (x0 + r, y1)), ('Q', (x0, y1), (x0, y1 - r)),
            ('L', (x0, y0 + r)), ('Q', (x0, y0), (x0 + r, y0))]


def define_shape(sid, path):
    pts = [p for cmd in path for p in cmd[1:]]
    xs = [round(x * TW) for x, _ in pts]
    ys = [round(y * TW) for _, y in pts]
    b = Bits()
    b.ub(1, 8)                                   # one fill style
    b.ub(0x00, 8)                                # solid
    for c in FILL:                               # RGB in DefineShape
        b.ub(c, 8)
    b.ub(0, 8)                                   # no line styles
    b.ub(1, 4)                                   # NumFillBits
    b.ub(0, 4)                                   # NumLineBits
    cur = None
    for cmd in path:
        if cmd[0] == 'M':
            x, y = round(cmd[1][0] * TW), round(cmd[1][1] * TW)
            b.ub(0, 1)                           # style change record
            b.ub(0, 1); b.ub(0, 1); b.ub(1, 1); b.ub(0, 1); b.ub(1, 1)  # FillStyle1 + MoveTo
            n = sbits(x, y)
            b.ub(n, 5); b.sb(x, n); b.sb(y, n)
            b.ub(1, 1)                           # FillStyle1 = 1
            cur = (x, y)
        elif cmd[0] == 'L':
            x, y = round(cmd[1][0] * TW), round(cmd[1][1] * TW)
            dx, dy = x - cur[0], y - cur[1]
            if dx == 0 and dy == 0:
                continue
            n = max(sbits(dx, dy), 2)
            b.ub(1, 1); b.ub(1, 1); b.ub(n - 2, 4); b.ub(1, 1)  # edge, straight, general line
            b.sb(dx, n); b.sb(dy, n)
            cur = (x, y)
        else:
            cx, cy = round(cmd[1][0] * TW), round(cmd[1][1] * TW)
            x, y = round(cmd[2][0] * TW), round(cmd[2][1] * TW)
            d = (cx - cur[0], cy - cur[1], x - cx, y - cy)
            if not any(d):                       # a corner of radius 0
                continue
            n = max(sbits(*d), 2)
            b.ub(1, 1); b.ub(0, 1); b.ub(n - 2, 4)                # edge, curved
            for v in d:
                b.sb(v, n)
            cur = (x, y)
    b.ub(0, 6)                                   # end of shape
    body = struct.pack('<H', sid) + rect(min(xs), max(xs), min(ys), max(ys)) + b.flush()
    return tag(2, body)


def fixed(v):
    return round(v * 65536)


def place(sid, depth, tx=0.0, ty=0.0, angle=0.0, hidden=False):
    """PlaceObject2; hidden=True adds a colour transform with alpha 0 (the invisible size box)"""
    b = Bits()
    if angle:
        # rotation = scale (cos, cos) + rotate-skew (sin, -sin)
        c, s = math.cos(math.radians(angle)), math.sin(math.radians(angle))
        sx = sy = fixed(c)
        r0, r1 = fixed(s), fixed(-s)
        n = sbits(sx, sy)
        b.ub(1, 1); b.ub(n, 5); b.sb(sx, n); b.sb(sy, n)
        n = sbits(r0, r1)
        b.ub(1, 1); b.ub(n, 5); b.sb(r0, n); b.sb(r1, n)
    else:
        b.ub(0, 1); b.ub(0, 1)                   # no scale, no rotation
    x, y = round(tx * TW), round(ty * TW)
    n = sbits(x, y)
    b.ub(n, 5); b.sb(x, n); b.sb(y, n)
    matrix = b.flush()
    if not hidden:
        return tag(26, bytes([0x06]) + struct.pack('<HH', depth, sid) + matrix)
    c = Bits()
    c.ub(0, 1); c.ub(1, 1); c.ub(10, 4)          # no add terms, mult terms, 10 bits each (8.8 fixed)
    for v in (256, 256, 256, 0):                 # R G B x1, alpha x0
        c.sb(v, 10)
    return tag(26, bytes([0x0E]) + struct.pack('<HH', depth, sid) + matrix + c.flush())


def define_sprite(sid, places):
    """a movie clip of one frame holding the given PlaceObject2 tags"""
    return tag(39, struct.pack('<HH', sid, 1) + b''.join(places) + tag(1, b'') + tag(0, b''))


def build():
    shapes = []      # (path, tx, ty, angle)
    # palm
    shapes.append((rounded_rect(40, 58, 88, 110, 14), 0, 0, 0))
    # fingers: index, middle, ring, little
    for x0, top in ((40, 24), (52.5, 16), (65, 20), (77.5, 32)):
        shapes.append((rounded_rect(x0, top, x0 + 10.5, 72, 5.25), 0, 0, 0))
    # thumb, tilted out to the left
    shapes.append((rounded_rect(-6, -21, 6, 21, 6), 33, 79, -38))
    # motion strokes on the right
    for y, x0, x1 in ((46, 97, 117), (60, 100, 122), (74, 97, 117)):
        shapes.append((rounded_rect(x0, y, x1, y + 5, 2.5), 0, 0, 0))

    # Same layout as the icon packs I4 already shows (The Handy Icon Collection): frame 1 stops the movie and places an
    # invisible 128x128 box that stays on every frame - the menu sizes the icon by the clip's bounds, so without it the
    # clip measures 0x0 on load; frame 2 is labelled and shows the icon as one movie clip.
    box = 1
    tags = [tag(69, struct.pack('<I', 0)),                 # FileAttributes: ActionScript 2
            tag(9, bytes(255 - c for c in FILL)),          # SetBackgroundColor: black (white for --preview)
            tag(12, bytes([0x07, 0x00])),                  # DoAction: stop
            define_shape(box, rounded_rect(0, 0, 128, 128, 0)),
            place(box, 1, hidden=True),
            tag(1, b'')]                                   # ShowFrame
    first = box + 1
    for i, (path, tx, ty, ang) in enumerate(shapes):
        tags.append(define_shape(first + i, path))
    sprite = first + len(shapes)
    tags.append(define_sprite(sprite, [place(first + i, i + 1, tx, ty, ang)
                                       for i, (path, tx, ty, ang) in enumerate(shapes)]))
    tags.append(tag(43, LABEL.encode('ascii') + b'\0'))
    tags.append(place(sprite, 2))
    tags.append(tag(1, b''))                     # ShowFrame
    tags.append(tag(0, b''))                     # End
    body = rect(0, 128 * TW, 0, 128 * TW) + struct.pack('<HH', 24 << 8, 2) + b''.join(tags)
    return b'FWS' + bytes([10]) + struct.pack('<I', 8 + len(body)) + body


if __name__ == '__main__':
    if '--preview' in sys.argv:
        FILL = (0, 0, 0)
    data = build()
    with open(sys.argv[1], 'wb') as fh:
        fh.write(data)
    print(sys.argv[1], len(data), 'bytes')
