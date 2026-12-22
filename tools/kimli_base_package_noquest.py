"""Give DOMKimli a base package that keeps her on the cross without any quest.

Why: DOMKimliSitCrossOverride (85ED8B), put first in her base list on 18.12, did not hold her: it is owned by
DOM03Quest and one of its inputs is an alias of that quest, so while the quest is not running yet (new-game
init) the engine cannot use it and falls through to Olava's Whiterun packages.  She starts in Whiterun and
walks back.

What this does (idempotent):
  * adds PACK DOMKimliSitCrossBase - a copy of 85ED8B without QNAM, its Location input pointing at the cross
    reference 35D5CA instead of alias 1;
  * makes it the first PKID of NPC_ 3533C2 (replacing 85ED8B there if the 18.12 fix put it first);
  * updates group sizes, HEDR record count and next object id.

Usage: python -I kimli_base_package_noquest.py <in DiaryOfMine.esm> <out file>
"""
import struct
import sys
import zlib

NPC_LOCAL = 0x3533C2
SRC_PACK = 0x85ED8B
CROSS_REF = 0x35D5CA
NEW_EDID = b"DOMKimliSitCrossBase\x00"
COMPRESSED = 0x00040000


def subrecords(body):
    p = 0
    while p < len(body):
        st, sz = struct.unpack_from("<4sH", body, p)
        assert st != b"XXXX"
        yield st, body[p + 6:p + 6 + sz]
        p += 6 + sz
    assert p == len(body)


def pack_sub(st, val):
    return st + struct.pack("<H", len(val)) + val


def top_groups(data, start):
    pos = start
    while pos < len(data):
        assert data[pos:pos + 4] == b"GRUP", hex(pos)
        gsize, label, gtype = struct.unpack_from("<I4sI", data, pos + 4)
        yield pos, gsize, label, gtype
        pos += gsize
    assert pos == len(data)


def records(data, gpos, gsize):
    pos, gend = gpos + 24, gpos + gsize
    while pos < gend:
        rtype, dsize, flags, formid = struct.unpack_from("<4sIII", data, pos)
        assert rtype != b"GRUP"
        yield pos, rtype, dsize, flags, formid
        pos += 24 + dsize
    assert pos == gend


def main(src, dst):
    data = open(src, "rb").read()
    assert data[:4] == b"TES4"
    hsize = struct.unpack_from("<I", data, 4)[0]
    assert data[24:28] == b"HEDR"
    version, num_records, next_id = struct.unpack_from("<fII", data, 30)
    start = 24 + hsize
    groups = {label: (pos, gsize) for pos, gsize, label, gtype in top_groups(data, start) if gtype == 0}
    npc_g, pack_g = groups[b"NPC_"], groups[b"PACK"]
    assert pack_g[0] > npc_g[0], "PACK group expected after NPC_"

    src_rec = existing = None
    for pos, rtype, dsize, flags, formid in records(data, *pack_g):
        body = data[pos + 24:pos + 24 + dsize]
        if formid & 0xFFFFFF == SRC_PACK:
            assert not flags & COMPRESSED
            src_rec = (pos, dsize, flags, formid, body)
        elif not flags & COMPRESSED and body[6:6 + len(NEW_EDID)] == NEW_EDID:
            existing = formid
    assert src_rec, "85ED8B not found"
    own = src_rec[3] & 0xFF000000

    new_pack = b""
    if existing is None:
        new_formid = own | next_id
        out_subs, saw_pldt, saw_qnam = [], 0, 0
        for st, val in subrecords(src_rec[4]):
            if st == b"EDID":
                val = NEW_EDID
            elif st == b"QNAM":
                saw_qnam += 1
                continue
            elif st == b"PLDT":
                assert struct.unpack("<IIi", val) == (8, 1, 0), val.hex()
                val = struct.pack("<IIi", 0, own | CROSS_REF, 0)
                saw_pldt += 1
            out_subs.append(pack_sub(st, val))
        assert saw_pldt == 1 and saw_qnam == 1
        body = b"".join(out_subs)
        header = data[src_rec[0]:src_rec[0] + 24]
        new_pack = b"PACK" + struct.pack("<III", len(body), src_rec[2], new_formid) + header[16:24] + body
    else:
        new_formid = existing

    for pos, rtype, dsize, flags, formid in records(data, *npc_g):
        if formid & 0xFFFFFF == NPC_LOCAL:
            break
    else:
        raise SystemExit("DOMKimli not found")
    body = data[pos + 24:pos + 24 + dsize]
    plain = zlib.decompress(body[4:]) if flags & COMPRESSED else body
    subs = list(subrecords(plain))
    pkids = [i for i, (st, _) in enumerate(subs) if st == b"PKID"]
    want = struct.pack("<I", new_formid)
    old_first = struct.pack("<I", own | SRC_PACK)
    subs = [s for i, s in enumerate(subs) if not (s[0] == b"PKID" and s[1] in (want, old_first))]
    first = next(i for i, (st, _) in enumerate(subs) if st == b"PKID")
    subs.insert(first, (b"PKID", want))
    plain2 = b"".join(pack_sub(st, val) for st, val in subs)
    if plain2 == plain and not new_pack:
        open(dst, "wb").write(data)
        print("already patched, copied unchanged")
        return
    body2 = struct.pack("<I", len(plain2)) + zlib.compress(plain2, 6) if flags & COMPRESSED else plain2
    npc_delta = len(body2) - len(body)

    out = bytearray(data)
    # later offsets first, so earlier ones stay valid
    pack_end = pack_g[0] + pack_g[1]
    out[pack_end:pack_end] = new_pack
    struct.pack_into("<I", out, pack_g[0] + 4, pack_g[1] + len(new_pack))
    out[pos + 24:pos + 24 + dsize] = body2
    struct.pack_into("<I", out, pos + 4, len(body2))
    struct.pack_into("<I", out, npc_g[0] + 4, npc_g[1] + npc_delta)
    if new_pack:
        struct.pack_into("<fII", out, 30, version, num_records + 1, next_id + 1)
    open(dst, "wb").write(out)
    print(f"patched: package {new_formid:08X} {'added' if new_pack else 'kept'}, "
          f"{len(pkids)} -> {sum(1 for s in subs if s[0] == b'PKID')} PKID, file {len(data)} -> {len(out)}")


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
