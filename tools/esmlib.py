"""Minimal read-only Skyrim SE plugin reader for the Diary of Mine NG inventory tools.

Only what the phase-0 inventory needs: record iteration (with GRUP context), subrecords
(XXXX sizes, zlib-compressed records), EDID, CTDA conditions and VMAD script properties.
Nothing here writes plugins.
"""
import struct
import zlib

SKIP_TOP_GROUPS_FOR_NAMES = {b"CELL", b"WRLD", b"NAVI", b"LAND", b"NAVM", b"REFR", b"ACHR"}


class Record:
    __slots__ = ("sig", "flags", "formid", "version", "data", "group_stack")

    def __init__(self, sig, flags, formid, version, data, group_stack):
        self.sig = sig
        self.flags = flags
        self.formid = formid
        self.version = version
        self.data = data
        self.group_stack = group_stack

    def payload(self):
        if self.flags & 0x00040000:
            return zlib.decompress(self.data[4:])
        return self.data

    def subrecords(self):
        d = self.payload()
        pos = 0
        n = len(d)
        big = None
        while pos + 6 <= n:
            sig = d[pos:pos + 4]
            size = struct.unpack_from("<H", d, pos + 4)[0]
            pos += 6
            if sig == b"XXXX":
                big = struct.unpack_from("<I", d, pos)[0]
                pos += size
                continue
            if big is not None:
                size = big
                big = None
            yield sig, d[pos:pos + size]
            pos += size

    def edid(self):
        for sig, data in self.subrecords():
            if sig == b"EDID":
                return data.rstrip(b"\x00").decode("cp1252", "replace")
        return None


def iter_records(path, want_top=None, skip_top=None):
    """Yield Record objects. want_top/skip_top filter top-level GRUP labels (bytes)."""
    with open(path, "rb") as f:
        buf = f.read()
    n = len(buf)

    def walk(pos, end, stack):
        while pos + 24 <= end:
            sig = buf[pos:pos + 4]
            size, a, b = struct.unpack_from("<III", buf, pos + 4)
            if sig == b"GRUP":
                label = buf[pos + 8:pos + 12]
                gtype = b
                gend = pos + size
                if gtype == 0:
                    if (want_top is not None and label not in want_top) or (
                            skip_top is not None and label in skip_top):
                        pos = gend
                        continue
                yield from walk(pos + 24, gend, stack + [(gtype, label)])
                pos = gend
            else:
                flags = a
                formid = b
                version = struct.unpack_from("<H", buf, pos + 20)[0]
                data = buf[pos + 24:pos + 24 + size]
                yield Record(sig, flags, formid, version, data, stack)
                pos += 24 + size

    yield from walk(0, n, [])


def read_header(path):
    """Return (masters list, flags) from the TES4 record."""
    with open(path, "rb") as f:
        head = f.read(24)
        size, flags = struct.unpack_from("<II", head, 4)
        data = f.read(size)
    rec = Record(b"TES4", flags, 0, 0, data, [])
    masters = []
    for sig, d in rec.subrecords():
        if sig == b"MAST":
            masters.append(d.rstrip(b"\x00").decode("cp1252", "replace"))
    return masters, flags


def zstr(b):
    return b.split(b"\x00", 1)[0].decode("cp1252", "replace")


# ---------------------------------------------------------------- conditions

def parse_ctda(data):
    """CTDA (32 bytes). Returns dict with raw fields."""
    op = data[0]
    comp_raw = data[4:8]
    func = struct.unpack_from("<H", data, 8)[0]
    p1, p2, run_on, ref = struct.unpack_from("<IIII", data, 12)
    p3 = struct.unpack_from("<i", data, 28)[0] if len(data) >= 32 else -1
    use_global = bool(op & 0x04)
    return {
        "op": ["==", "!=", ">", ">=", "<", "<="][(op >> 5) & 7] if ((op >> 5) & 7) < 6 else "?",
        "or": bool(op & 0x01),
        "use_global": use_global,
        "swap": bool(op & 0x10),
        "value": struct.unpack("<I", comp_raw)[0] if use_global else round(struct.unpack("<f", comp_raw)[0], 4),
        "func": func,
        "p1": p1,
        "p2": p2,
        "run_on": run_on,
        "ref": ref,
        "p3": p3,
    }


RUN_ON = {0: "Subject", 1: "Target", 2: "Reference", 3: "CombatTarget", 4: "LinkedRef",
          5: "QuestAlias", 6: "PackageData", 7: "EventData"}


def record_conditions(rec):
    """Yield condition dicts of a record, with CIS1/CIS2 strings attached and the
    last 'context' subrecord seen before the condition (to tell effect/stage/alias apart)."""
    last = None
    ctx = None
    for sig, data in rec.subrecords():
        if sig == b"CTDA":
            if last is not None:
                yield last
            last = parse_ctda(data)
            last["ctx"] = ctx
        elif sig == b"CIS1" and last is not None:
            last["s1"] = zstr(data)
        elif sig == b"CIS2" and last is not None:
            last["s2"] = zstr(data)
        elif sig not in (b"CITC",):
            ctx = sig.decode("latin1")
    if last is not None:
        yield last


# ---------------------------------------------------------------- VMAD

class _R:
    def __init__(self, d):
        self.d = d
        self.p = 0

    def u8(self):
        v = self.d[self.p]
        self.p += 1
        return v

    def i8(self):
        v = struct.unpack_from("<b", self.d, self.p)[0]
        self.p += 1
        return v

    def u16(self):
        v = struct.unpack_from("<H", self.d, self.p)[0]
        self.p += 2
        return v

    def i16(self):
        v = struct.unpack_from("<h", self.d, self.p)[0]
        self.p += 2
        return v

    def u32(self):
        v = struct.unpack_from("<I", self.d, self.p)[0]
        self.p += 4
        return v

    def i32(self):
        v = struct.unpack_from("<i", self.d, self.p)[0]
        self.p += 4
        return v

    def f32(self):
        v = struct.unpack_from("<f", self.d, self.p)[0]
        self.p += 4
        return v

    def wstr(self):
        n = self.u16()
        s = self.d[self.p:self.p + n].decode("cp1252", "replace")
        self.p += n
        return s

    def left(self):
        return len(self.d) - self.p


def _read_object(r, objfmt):
    if objfmt == 1:
        formid = r.u32()
        alias = r.i16()
        r.u16()
    else:
        r.u16()
        alias = r.i16()
        formid = r.u32()
    return {"form": formid, "alias": alias}


def _read_value(r, t, objfmt):
    if t == 1:
        return _read_object(r, objfmt)
    if t == 2:
        return r.wstr()
    if t == 3:
        return r.i32()
    if t == 4:
        return round(r.f32(), 6)
    if t == 5:
        return bool(r.u8())
    if 11 <= t <= 15:
        n = r.u32()
        return [_read_value(r, t - 10, objfmt) for _ in range(n)]
    if t == 0:
        return None
    raise ValueError("VMAD property type %d" % t)


PROP_TYPES = {0: "none", 1: "object", 2: "string", 3: "int", 4: "float", 5: "bool",
              11: "object[]", 12: "string[]", 13: "int[]", 14: "float[]", 15: "bool[]"}


def _read_scripts(r, version, objfmt):
    scripts = []
    count = r.u16()
    for _ in range(count):
        name = r.wstr()
        flags = r.u8() if version >= 4 else 0
        props = []
        pc = r.u16()
        for _ in range(pc):
            pname = r.wstr()
            ptype = r.u8()
            pflags = r.u8() if version >= 4 else 1
            props.append({"name": pname, "type": PROP_TYPES.get(ptype, str(ptype)),
                          "value": _read_value(r, ptype, objfmt)})
        scripts.append({"name": name, "flags": flags, "props": props})
    return scripts


def parse_vmad(data, rec_sig):
    """Return {"scripts": [...], "fragments": {...}|None, "aliases": [...]}.
    Fragment parsing is best effort; a failure there keeps the scripts."""
    r = _R(data)
    version = r.i16()
    objfmt = r.i16()
    out = {"scripts": _read_scripts(r, version, objfmt), "fragment_file": None,
           "fragments": [], "aliases": [], "error": None}
    if r.left() <= 0:
        return out
    try:
        if rec_sig == b"INFO":
            r.i8()
            flags = r.u8()
            out["fragment_file"] = r.wstr()
            for bit, kind in ((1, "begin"), (2, "end")):
                if flags & bit:
                    r.i8()
                    sname = r.wstr()
                    fname = r.wstr()
                    out["fragments"].append({"kind": kind, "script": sname, "fragment": fname})
        elif rec_sig == b"PACK":
            r.i8()
            flags = r.u8()
            out["fragment_file"] = r.wstr()
            for bit, kind in ((1, "begin"), (2, "end"), (4, "change")):
                if flags & bit:
                    r.i8()
                    sname = r.wstr()
                    fname = r.wstr()
                    out["fragments"].append({"kind": kind, "script": sname, "fragment": fname})
        elif rec_sig == b"PERK":
            r.i8()
            out["fragment_file"] = r.wstr()
            n = r.u16()
            for _ in range(n):
                idx = r.u16()
                r.i16()
                r.i8()
                sname = r.wstr()
                fname = r.wstr()
                out["fragments"].append({"kind": "entry%d" % idx, "script": sname, "fragment": fname})
        elif rec_sig == b"SCEN":
            r.i8()
            flags = r.u8()
            out["fragment_file"] = r.wstr()
            for bit, kind in ((1, "begin"), (2, "end")):
                if flags & bit:
                    r.i8()
                    sname = r.wstr()
                    fname = r.wstr()
                    out["fragments"].append({"kind": kind, "script": sname, "fragment": fname})
            n = r.u16()
            for _ in range(n):
                r.u16()
                r.i8()
                r.i8()
                phase = r.u32()
                sname = r.wstr()
                fname = r.wstr()
                out["fragments"].append({"kind": "phase%d" % phase, "script": sname, "fragment": fname})
        elif rec_sig == b"QUST":
            r.i8()
            n = r.u16()
            out["fragment_file"] = r.wstr()
            for _ in range(n):
                stage = r.u16()
                r.i16()
                log = r.i32()
                r.i8()
                sname = r.wstr()
                fname = r.wstr()
                out["fragments"].append({"kind": "stage%d/%d" % (stage, log), "script": sname,
                                         "fragment": fname})
            an = r.u16()
            for _ in range(an):
                obj = _read_object(r, objfmt)
                av = r.i16()
                aof = r.i16()
                scripts = _read_scripts(r, av, aof)
                out["aliases"].append({"alias": obj["alias"], "scripts": scripts})
    except Exception as e:  # noqa: BLE001 - best effort, reported to the caller
        out["error"] = "%s at %d/%d" % (e, r.p, len(data))
    return out
