"""Give DOMKimli plain farm clothes instead of fine clothes.

DOFT of NPC_ 3533C2: FineClothesOutfit01 (Skyrim.esm 09D5E0) -> FarmClothesOutfit02 (Skyrim.esm 02D75E:
Common Clothes + Common Stitched Boots).  A captive tied to a cross in a cottage should not wear fine clothes.

Usage: python -I kimli_outfit.py <in DiaryOfMine.esm> <out file>
Idempotent: a file that already has the new outfit is copied through unchanged.
Only the NPC_ record 3533C2 and the size of the top NPC_ group change.
"""
import struct
import sys
import zlib

NPC_LOCAL = 0x3533C2
OLD_OUTFIT = 0x0009D5E0  # Skyrim.esm is master 00
NEW_OUTFIT = 0x0002D75E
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
    assert flags & COMPRESSED
    body = data[pos + 24:pos + 24 + dsize]
    plain = bytearray(zlib.decompress(body[4:]))
    assert len(plain) == struct.unpack_from("<I", body)[0]
    p, doft = 0, None
    while p < len(plain):
        st, sz = struct.unpack_from("<4sH", plain, p)
        assert st != b"XXXX"
        if st == b"DOFT":
            assert doft is None and sz == 4
            doft = p + 6
        p += 6 + sz
    assert p == len(plain) and doft is not None
    cur = struct.unpack_from("<I", plain, doft)[0]
    if cur == NEW_OUTFIT:
        open(dst, "wb").write(data)
        print("already patched, copied unchanged")
        return
    assert cur == OLD_OUTFIT, hex(cur)
    struct.pack_into("<I", plain, doft, NEW_OUTFIT)
    body2 = struct.pack("<I", len(plain)) + zlib.compress(bytes(plain), 6)
    delta = len(body2) - len(body)
    out = bytearray(data[:pos + 24] + body2 + data[pos + 24 + dsize:])
    struct.pack_into("<I", out, pos + 4, len(body2))
    struct.pack_into("<I", out, gpos + 4, gsize + delta)
    open(dst, "wb").write(out)
    print(f"patched: NPC body {len(body)} -> {len(body2)} bytes, file {len(data)} -> {len(out)}")


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
