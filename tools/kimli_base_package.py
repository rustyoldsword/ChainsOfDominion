"""Put DOMKimliSitCrossOverride first in DOMKimli's own package list.

Why: on new-game init the engine places a persistent NPC where her BASE schedule points at the start hour,
before the quest alias package applies.  Kimli's base list is Olava's three Whiterun packages, so she starts
in Whiterun and walks back to the cross.  DOMKimliSitCrossOverride (85ED8B) sits her on the cross ref 35D5CA
while she is tied / following / waiting and steps aside once she is none of those.

Usage: python -I kimli_base_package.py <in DiaryOfMine.esm> <out file>
Idempotent: a file that already has the package first is copied through unchanged.
Only the NPC_ record 3533C2 and the size of the top NPC_ group change.
"""
import struct
import sys
import zlib

NPC_LOCAL = 0x3533C2
PACK_LOCAL = 0x85ED8B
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
    own = formid & 0xFF000000
    body = data[pos + 24:pos + 24 + dsize]
    if flags & COMPRESSED:
        plain = zlib.decompress(body[4:])
        assert len(plain) == struct.unpack_from("<I", body)[0]
    else:
        plain = body
    new_pkid = b"PKID" + struct.pack("<HI", 4, own | PACK_LOCAL)
    p, first = 0, None
    while p < len(plain):
        st, sz = struct.unpack_from("<4sH", plain, p)
        assert st != b"XXXX"
        if st == b"PKID" and first is None:
            first = p
        p += 6 + sz
    assert p == len(plain) and first is not None
    if plain[first:first + 10] == new_pkid:
        open(dst, "wb").write(data)
        print("already patched, copied unchanged")
        return
    plain2 = plain[:first] + new_pkid + plain[first:]
    if flags & COMPRESSED:
        body2 = struct.pack("<I", len(plain2)) + zlib.compress(plain2, 6)
    else:
        body2 = plain2
    delta = len(body2) - len(body)
    out = bytearray(data[:pos + 24] + body2 + data[pos + 24 + dsize:])
    struct.pack_into("<I", out, pos + 4, len(body2))
    struct.pack_into("<I", out, gpos + 4, gsize + delta)
    open(dst, "wb").write(out)
    print(f"patched: NPC body {len(body)} -> {len(body2)} bytes, file {len(data)} -> {len(out)}")


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
