"""Let DOMKimli bleed: clear the "Doesn't Bleed" flag (ACBS bit 0x10000) of NPC_ 3533C2.

Diary of Mine 8.5.6f sets that flag on Kimli alone; the engine then draws no hit marks on her at all, so slap, whip
and cane marks (and blood) never showed on her while they did on every other NPC (owner, 18.12).

Usage: python -I kimli_bleed.py <in DiaryOfMine.esm> <out file>
Idempotent: a file whose Kimli already bleeds is copied through unchanged.
Only the NPC_ record 3533C2 and, if it is compressed, the size of the top NPC_ group change.
"""
import struct
import sys
import zlib

NPC_LOCAL = 0x3533C2
DOESNT_BLEED = 0x00010000
COMPRESSED = 0x00040000


def main(src, dst):
    data = open(src, "rb").read()
    assert data[:4] == b"TES4"
    pos = 24 + struct.unpack_from("<I", data, 4)[0]
    while pos < len(data):
        assert data[pos:pos + 4] == b"GRUP", hex(pos)
        gsize, label, gtype = struct.unpack_from("<I4sI", data, pos + 4)
        if gtype == 0 and label == b"NPC_":
            break
        pos += gsize
    else:
        raise SystemExit("no NPC_ group")
    gpos, gend = pos, pos + gsize
    pos += 24
    while pos < gend:
        rtype, dsize, flags, formid = struct.unpack_from("<4sIII", data, pos)
        if rtype == b"NPC_" and formid & 0xFFFFFF == NPC_LOCAL:
            break
        pos += 24 + dsize
    else:
        raise SystemExit("DOMKimli not found")
    body = data[pos + 24:pos + 24 + dsize]
    compressed = bool(flags & COMPRESSED)
    if compressed:
        plain = bytearray(zlib.decompress(body[4:]))
        assert len(plain) == struct.unpack_from("<I", body)[0]
    else:
        plain = bytearray(body)
    p, acbs = 0, None
    while p < len(plain):
        st, sz = struct.unpack_from("<4sH", plain, p)
        assert st != b"XXXX"
        if st == b"ACBS":
            assert acbs is None and sz == 24
            acbs = p + 6
        p += 6 + sz
    assert p == len(plain) and acbs is not None
    cur = struct.unpack_from("<I", plain, acbs)[0]
    if not cur & DOESNT_BLEED:
        open(dst, "wb").write(data)
        print(f"already bleeds (flags {cur:#x}), copied unchanged")
        return
    struct.pack_into("<I", plain, acbs, cur & ~DOESNT_BLEED)
    if compressed:
        body2 = struct.pack("<I", len(plain)) + zlib.compress(bytes(plain), 6)
    else:
        body2 = bytes(plain)
    delta = len(body2) - len(body)
    out = bytearray(data[:pos + 24] + body2 + data[pos + 24 + dsize:])
    struct.pack_into("<I", out, pos + 4, len(body2))
    struct.pack_into("<I", out, gpos + 4, gsize + delta)
    open(dst, "wb").write(out)
    print(f"patched: flags {cur:#x} -> {cur & ~DOESNT_BLEED:#x}, NPC body {len(body)} -> {len(body2)} bytes, "
          f"file {len(data)} -> {len(out)}")


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
