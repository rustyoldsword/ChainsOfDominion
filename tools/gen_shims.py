#!/usr/bin/env python
"""Generate Papyrus shims for every own script of Diary of Mine.

A shim keeps the script name, the properties and every function / event signature of the upstream
script, but has no logic: functions are `native` (implemented by the SKSE plugin), events forward
to a native `NG_<Event>`, full properties forward to `NG_Get_<Prop>` / `NG_Set_<Prop>`.

usage:
  python -I gen_shims.py <upstream Scripts folder> <output folder> <version>
         [--table data/shim-table.json] [--vmad inventory/esm-vmad.json]
         [--vanilla DIR ...] [--foreign-root DIR ...] [--skip NAME ...] [--strict-props]
         [--extras tools/shim_extras.json] [--port-map port-map.json] [--passthrough FILE] [--all-native]

Passthrough: scripts whose kind in port-map.json is a fragment kind or magic-effect keep their ORIGINAL
source (first line `; Passthrough: ...`, then the upstream file byte for byte) when build_shims.py has
proven that it compiles against the shims; it records that in <output folder>/passthrough.json. Such a
script has an empty "functions" list in shim-table.json. Without that file every script is a native
shim, so the normal entry point is build_shims.py, which runs this generator itself.

  <upstream Scripts folder>  holds *.pex and Source/*.psc of the upstream mod
  <output folder>            receives src/*.psc and gen-report.json
  <version>                  upstream version string, e.g. 8.5.6f

The optional extras file adds members that do not exist upstream but that the DLL needs on a shim:
  {"<Script>": [{"kind": "event", "name": "OnX", "params": [{"type": "Form", "name": "akWho"}]},
                {"kind": "function", "name": "DoY", "returns": "Bool", "params": [...], "global": false}]}
An extra event is emitted like an upstream event (Event OnX -> native NG_OnX), an extra function as a
plain native. Extras come after the upstream members, behind `; --- Chains of Dominion extras ---`.
A name that collides with an upstream member is an error.

A source with a matching .pex is an own script (gets a shim); a source without one is a header of
another mod (no shim, its type is never referenced by a shim).

Output is deterministic: sorted, LF line endings, no timestamps; files are rewritten only when
their content changes. Exit code 0 = ok, 2 = upstream could not be read reliably (nothing written).
"""
import argparse
import collections
import json
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
if HERE not in sys.path:
    sys.path.insert(0, HERE)
import psclib  # noqa: E402  (read-only helper, see patch below)

ROOT = os.path.abspath(os.path.join(HERE, "..", "..", ".."))
DEFAULT_VANILLA = [os.path.join(ROOT, "basegame", "Data", "Scripts", "Source"),      # SKSE-extended
                   os.path.join(ROOT, "basegame", "Data", "Source", "Scripts")]      # vanilla
DEFAULT_FOREIGN_ROOTS = [os.path.join(ROOT, "mods")]
DEFAULT_VMAD = os.path.join(HERE, "..", "inventory", "esm-vmad.json")
DEFAULT_TABLE = os.path.join(HERE, "..", "data", "shim-table.json")
DEFAULT_EXTRAS = os.path.join(HERE, "shim_extras.json")
DEFAULT_SKIP = ["SlaveTatsMCMMenu"]
# The .psc of the mods were moved out of mods\ on 17.12 into this folder (same <mod>\Scripts\Source layout; the .pex
# stay in mods\PAH Diary Of Mine\Scripts): <upstream>\Source is read when it holds sources, else the copy here, and
# the other mods' sources are looked up in both places (mods\ first).
BACKUP_PSC_ROOT = os.path.join(ROOT, "work", "backups", "psc_from_mods_2026-12-17")
BACKUP_SOURCE = os.path.join(BACKUP_PSC_ROOT, "PAH Diary Of Mine", "Scripts", "Source")
if os.path.isdir(BACKUP_PSC_ROOT):
    DEFAULT_FOREIGN_ROOTS.append(BACKUP_PSC_ROOT)
# The headers of Paradise Halls / AYGAS / PAH Slave Cart / HSH that the 26.11 shims were typed with came from the mod
# "Diary Of Mine - Patches", which was later removed from mods\. The same stub sources stay in the DoM repack stage;
# they are searched last, under the old mod name, so the generator reproduces the shims built on 26.11.
EXTRA_SOURCE_DIRS = [("Diary Of Mine - Patches", os.path.join(ROOT, "work", "DoM_Repack", "stage", "01 Script Stubs", "Source", "Scripts"))]


def source_dir_for(upstream):
    """The Source folder of an upstream Scripts folder when it holds .psc files (the mod's own folder is left empty
    since 17.12), else the backup copy of DoM's sources."""
    own = os.path.join(upstream, "Source")
    if os.path.isdir(own) and any(f.lower().endswith(".psc") for f in os.listdir(own)):
        return own
    return BACKUP_SOURCE if os.path.isdir(BACKUP_SOURCE) else own
EXTRAS_MARKER = "; --- Chains of Dominion extras ---"
DEFAULT_PORT_MAP = os.path.join(HERE, "..", "port-map.json")
# script kinds (port-map.json) whose ORIGINAL source is shipped when it compiles against the shims:
# their bodies are glue that calls into the core scripts, which are the native ones.
PASSTHROUGH_KINDS = {"dialogue-fragment", "perk-fragment", "quest-fragment", "scene-fragment",
                     "package-fragment", "magic-effect"}
PASSTHROUGH_PREFIX = "; Passthrough: original Diary of Mine "

BUILTIN = {"int": "Int", "float": "Float", "bool": "Bool", "string": "String"}
# functions the compiler adds to every pex (and state events it adds to parentless scripts)
INJECTED = {"getstate", "gotostate", "onbeginstate", "onendstate"}

# Papyrus classes that the game binds to an engine type (vanilla + SKSE). A class is only used
# when its source exists in the vanilla folders.
ENGINE_NATIVE = """Action Activator ActiveMagicEffect Actor ActorBase ActorValueInfo Alias Ammo Apparatus Armor
ArmorAddon Art AssociationType Book Cell Class ColorForm CombatStyle ConstructibleObject Container Door
EffectShader Enchantment EncounterZone EquipSlot Explosion Faction Flora Form FormList Furniture
GlobalVariable Hazard HeadPart Idle ImageSpaceModifier ImpactDataSet Ingredient Key Keyword LeveledActor
LeveledItem LeveledSpell Light Location LocationAlias LocationRefType MagicEffect Message MiscObject
MusicType ObjectReference Outfit Package Perk Potion Projectile Quest Race ReferenceAlias Scene Scroll
Shout SoulGem Sound SoundCategory SoundDescriptor Spell Static TalkingActivator TextureSet Topic TopicInfo
TreeObject VisualEffect VoiceType Weapon Weather WordOfPower WorldSpace""".split()

# record signature of a FORM bound to a property -> Papyrus class of that form
SIG_CLASS = {
    "AACT": "Action", "ACHR": "Actor", "ACTI": "Activator", "ALCH": "Potion", "AMMO": "Ammo", "APPA": "Apparatus",
    "ARMA": "ArmorAddon", "ARMO": "Armor", "ARTO": "Art", "ASTP": "AssociationType", "BOOK": "Book",
    "CELL": "Cell", "CLAS": "Class", "COBJ": "ConstructibleObject", "CONT": "Container", "CSTY": "CombatStyle",
    "DIAL": "Topic", "DOOR": "Door", "ECZN": "EncounterZone", "EFSH": "EffectShader", "ENCH": "Enchantment",
    "EQUP": "EquipSlot", "EXPL": "Explosion", "FACT": "Faction", "FLOR": "Flora", "FLST": "FormList",
    "FURN": "Furniture", "GLOB": "GlobalVariable", "HAZD": "Hazard", "HDPT": "HeadPart", "IDLE": "Idle",
    "IMAD": "ImageSpaceModifier", "INFO": "TopicInfo", "INGR": "Ingredient", "IPDS": "ImpactDataSet",
    "KEYM": "Key", "KYWD": "Keyword", "LCRT": "LocationRefType", "LCTN": "Location", "LIGH": "Light",
    "LVLI": "LeveledItem", "LVLN": "LeveledActor", "LVSP": "LeveledSpell", "MESG": "Message",
    "MGEF": "MagicEffect", "MISC": "MiscObject", "MUSC": "MusicType", "NPC_": "ActorBase", "OTFT": "Outfit",
    "PACK": "Package", "PERK": "Perk", "PROJ": "Projectile", "QUST": "Quest", "RACE": "Race",
    "REFR": "ObjectReference", "RFCT": "VisualEffect", "SCEN": "Scene", "SCRL": "Scroll", "SHOU": "Shout",
    "SLGM": "SoulGem", "SNCT": "SoundCategory", "SNDR": "SoundDescriptor", "SOUN": "Sound", "SPEL": "Spell",
    "STAT": "Static", "TACT": "TalkingActivator", "TREE": "TreeObject", "TXST": "TextureSet",
    "VTYP": "VoiceType", "WEAP": "Weapon", "WOOP": "WordOfPower", "WRLD": "WorldSpace", "WTHR": "Weather",
}
# record signature a SCRIPT is attached to -> class the script has to extend. Scripts on base objects
# (BOOK, ARMO, MISC, ACTI, ...) run on the placed / carried reference.
ATTACH_CLASS = {"QUST": "Quest", "ALIAS": "ReferenceAlias", "MGEF": "ActiveMagicEffect", "INFO": "TopicInfo",
                "PERK": "Perk", "PACK": "Package", "SCEN": "Scene", "NPC_": "Actor", "ACHR": "Actor"}
ATTACH_DEFAULT = "ObjectReference"


# ----------------------------------------------------------------------------------------------
# psclib workaround: `Int [] Function Foo(...)`, `Int [] x` (blank before the brackets) is legal
# Papyrus but psclib's regexes want `Int[]`. Normalise the text psclib reads (outside string literals).
# ----------------------------------------------------------------------------------------------
_RE_ARR_GAP = re.compile(r"(\w)[ \t]+\[[ \t]*\]")
_RE_ARR_IN = re.compile(r"\[[ \t]+\]")
_orig_read_text = psclib.read_text
ARRAY_GAP_FIXES = collections.Counter()


def _fix_array_spacing(text, path=None):
    out = []
    n = 0
    for line in text.split("\n"):
        if "[" in line:
            parts = []
            pos = 0
            for m in psclib.STRING_RE.finditer(line):
                seg, k1 = _RE_ARR_GAP.subn(r"\1[]", line[pos:m.start()])
                seg, k2 = _RE_ARR_IN.subn("[]", seg)
                n += k1 + k2
                parts.append(seg)
                parts.append(m.group(0))
                pos = m.end()
            seg, k1 = _RE_ARR_GAP.subn(r"\1[]", line[pos:])
            seg, k2 = _RE_ARR_IN.subn("[]", seg)
            n += k1 + k2
            parts.append(seg)
            line = "".join(parts)
        out.append(line)
    if n and path:
        ARRAY_GAP_FIXES[os.path.basename(path)] += n
    return "\n".join(out)


def _patched_read_text(path):
    return _fix_array_spacing(_orig_read_text(path), path)


psclib.read_text = _patched_read_text


# ----------------------------------------------------------------------------------------------
# compiled script reader (Skyrim .pex, big-endian)
# ----------------------------------------------------------------------------------------------
_ARITY = {0x00: 0, 0x01: 3, 0x02: 3, 0x03: 3, 0x04: 3, 0x05: 3, 0x06: 3, 0x07: 3, 0x08: 3, 0x09: 3, 0x0A: 2,
          0x0B: 2, 0x0C: 2, 0x0D: 2, 0x0E: 2, 0x0F: 3, 0x10: 3, 0x11: 3, 0x12: 3, 0x13: 3, 0x14: 1, 0x15: 2,
          0x16: 2, 0x17: 3, 0x18: 2, 0x19: 3, 0x1A: 1, 0x1B: 3, 0x1C: 3, 0x1D: 3, 0x1E: 2, 0x1F: 2, 0x20: 3,
          0x21: 3, 0x22: 4, 0x23: 4}
_VARARG = {0x17, 0x18, 0x19}


class _Reader:
    def __init__(self, data):
        self.b = data
        self.p = 0

    def u8(self):
        v = self.b[self.p]
        self.p += 1
        return v

    def u16(self):
        v = struct.unpack_from(">H", self.b, self.p)[0]
        self.p += 2
        return v

    def u32(self):
        v = struct.unpack_from(">I", self.b, self.p)[0]
        self.p += 4
        return v

    def skip(self, n):
        self.p += n

    def wstr(self):
        n = self.u16()
        s = self.b[self.p:self.p + n]
        self.p += n
        return s.decode("latin-1")


def read_pex(path):
    """-> {"header": {source, user, machine}, "objects": [{name, parent, properties, states}]}
    properties: [{name, type, read, write, auto, get?, set?}]; states: {state: {function: func}};
    func: {returns, global, native, params: [(name, type)], calls: [callee names]}."""
    with open(path, "rb") as f:
        r = _Reader(f.read())
    if r.u32() != 0xFA57C0DE:
        raise ValueError(path + ": not a pex")
    r.skip(4 + 8)
    header = {"source": r.wstr(), "user": r.wstr(), "machine": r.wstr()}
    strings = [r.wstr() for _ in range(r.u16())]

    def sref():
        return strings[r.u16()]

    if r.u8():                                  # debug info
        r.skip(8)
        for _ in range(r.u16()):
            r.skip(7)
            r.skip(2 * r.u16())
    for _ in range(r.u16()):                    # user flags
        r.skip(3)

    def vdata():
        t = r.u8()
        if t in (1, 2):
            return strings[r.u16()]
        if t in (3, 4):
            return r.u32()
        if t == 5:
            return r.u8()
        return None

    def func():
        f = {"returns": sref()}
        r.skip(2 + 4)
        fl = r.u8()
        f["global"] = bool(fl & 1)
        f["native"] = bool(fl & 2)
        f["params"] = [(sref(), sref()) for _ in range(r.u16())]
        for _ in range(r.u16()):
            r.skip(4)
        calls = []
        props = []
        for _ in range(r.u16()):
            op = r.u8()
            args = [vdata() for _ in range(_ARITY[op])]
            if op in _VARARG:
                for _ in range(vdata()):
                    vdata()
                calls.append(args[1] if op == 0x19 else args[0])
            elif op in (0x1C, 0x1D):            # propget / propset: property name, object, value
                props.append(("get" if op == 0x1C else "set", args[0], args[1]))
        f["calls"] = calls
        f["propaccess"] = props
        return f

    objects = []
    for _ in range(r.u16()):
        o = {"name": sref()}
        r.skip(4)
        o["parent"] = sref()
        r.skip(2 + 4)
        o["autostate"] = sref()
        o["variables"] = []
        for _ in range(r.u16()):
            vn = sref()
            vt = sref()
            r.skip(4)
            vdata()
            o["variables"].append((vn, vt))
        o["properties"] = []
        for _ in range(r.u16()):
            p = {"name": sref(), "type": sref()}
            r.skip(2 + 4)
            fl = r.u8()
            p["read"] = bool(fl & 1)
            p["write"] = bool(fl & 2)
            p["auto"] = bool(fl & 4)
            if fl & 4:
                r.skip(2)
            else:
                if fl & 1:
                    p["get"] = func()
                if fl & 2:
                    p["set"] = func()
            o["properties"].append(p)
        o["states"] = {}
        for _ in range(r.u16()):
            sn = sref()
            fs = {}
            for _ in range(r.u16()):
                fn = sref()
                fs[fn] = func()
            o["states"][sn] = fs
        objects.append(o)
    if r.p != len(r.b):
        raise ValueError("%s: %d trailing bytes" % (path, len(r.b) - r.p))
    return {"header": header, "objects": objects}


# ----------------------------------------------------------------------------------------------
# small helpers
# ----------------------------------------------------------------------------------------------
_RE_SCRIPTNAME = re.compile(r"(?im)^[ \t]*scriptname[ \t]+(\w+)(?:[ \t]+extends[ \t]+(\w+))?")


def script_decl(path):
    """(declared name, parent or None) of a source file, without a full parse."""
    m = _RE_SCRIPTNAME.search(psclib.strip_comments(psclib.read_text(path)))
    if not m:
        return None, None
    return m.group(1), m.group(2)


def split_type(t):
    """'Actor[]' -> ('Actor', True)"""
    t = re.sub(r"\s+", "", t or "")
    if t.endswith("[]"):
        return t[:-2], True
    return t, False


def write_if_changed(path, data):
    """data = bytes. Returns True when the file was (re)written."""
    try:
        with open(path, "rb") as f:
            if f.read() == data:
                return False
    except OSError:
        pass
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(data)
    return True


def vmad_scripts(rec):
    """yield (script entry, attach kind) for the scripts and alias scripts of one VMAD record."""
    v = rec.get("vmad") or {}
    for s in v.get("scripts") or []:
        yield s, rec["record"]["sig"]
    for a in v.get("aliases") or []:
        for s in a.get("scripts") or []:
            yield s, "ALIAS"


def bound_kind(val):
    """kind of one bound object value: 'ALIAS', a record signature, '?' (other plugin) or 'NONE'."""
    if not isinstance(val, dict):
        return None
    if val.get("alias", -1) not in (-1, None):
        return "ALIAS"
    form = val.get("form")
    if not form:
        return "NONE"
    return form.get("sig") or "?"


# ----------------------------------------------------------------------------------------------
# the generator
# ----------------------------------------------------------------------------------------------
class Generator:
    def __init__(self, upstream, version="", vanilla_dirs=None, foreign_roots=None, vmad_path=None,
                 skip=None, strict_props=False, extras_path=None, port_map=None, passthrough=None):
        """port_map: port-map.json (script kinds). passthrough: None = every script is a native shim;
        a path = decisions file written by build_shims.py ({"upstream", "ok": [...], "failed": {...}});
        a set / list of script names = exactly these candidates are emitted as passthrough."""
        self.upstream = upstream
        self.version = version
        self.source_dir = source_dir_for(upstream)
        self.strict_props = strict_props
        self.skip = sorted({s.lower() for s in (DEFAULT_SKIP if skip is None else skip)})
        self.vanilla_dirs = DEFAULT_VANILLA if vanilla_dirs is None else vanilla_dirs
        self.foreign_roots = DEFAULT_FOREIGN_ROOTS if foreign_roots is None else foreign_roots
        self.notes = []
        self.errors = []

        self.pex_files = {os.path.splitext(f)[0].lower(): f for f in sorted(os.listdir(upstream))
                          if f.lower().endswith(".pex")}
        self.psc_files = {os.path.splitext(f)[0].lower(): f for f in sorted(os.listdir(self.source_dir))
                          if f.lower().endswith(".psc")}
        self.own = sorted(k for k in self.psc_files if k in self.pex_files and k not in self.skip)
        self.own_set = set(self.own)
        self.headers = sorted(k for k in self.psc_files if k not in self.pex_files)
        self.pex_without_source = sorted(k for k in self.pex_files if k not in self.psc_files)

        # vanilla + SKSE index, first folder wins
        self.vanilla = {}
        for d in self.vanilla_dirs:
            for f in sorted(os.listdir(d)):
                if f.lower().endswith(".psc"):
                    self.vanilla.setdefault(f[:-4].lower(), os.path.join(d, f))
        self._vanilla_decl = {}
        self.engine_native = {c.lower(): c for c in ENGINE_NATIVE if c.lower() in self.vanilla}

        self.parsed = {k: psclib.parse_psc(os.path.join(self.source_dir, self.psc_files[k])) for k in self.own}
        self.own_name = {k: (self.parsed[k]["scriptname"] or os.path.splitext(self.psc_files[k])[0])
                         for k in self.own}
        for k in self.own:
            if self.own_name[k].lower() != k:
                self.errors.append("%s: Scriptname '%s' does not match the file name"
                                   % (self.psc_files[k], self.own_name[k]))
            if k in self.vanilla:
                self.notes.append("own script %s shadows a vanilla script of the same name" % self.own_name[k])

        self._foreign_index = None
        self._resolved = {}
        self.foreign_types = {}       # lower -> {"name", "class", "via", "uses"}
        self.load_vmad(vmad_path)
        self.collect_type_bindings()
        self.shim_parent = {}         # lower own -> canonical parent or None
        self.parent_replacements = []
        for k in self.own:
            self.shim_parent[k] = self.decide_parent(k)
        self.load_extras(extras_path)
        self.load_passthrough(port_map, passthrough)

    # ---- indexes -------------------------------------------------------------------------
    def vanilla_decl(self, k):
        if k not in self._vanilla_decl:
            name, parent = script_decl(self.vanilla[k])
            self._vanilla_decl[k] = (name or os.path.splitext(os.path.basename(self.vanilla[k]))[0], parent)
        return self._vanilla_decl[k]

    def foreign_index(self):
        """lower script name -> [(label, path)]: upstream headers first, then every mod folder."""
        if self._foreign_index is None:
            idx = collections.defaultdict(list)
            for k in sorted(self.psc_files):
                if k not in self.own_set:
                    idx[k].append(("upstream header", os.path.join(self.source_dir, self.psc_files[k])))
            for root in self.foreign_roots:
                try:
                    mods = sorted(os.listdir(root), key=str.lower)
                except OSError:
                    continue
                for mod in mods:
                    for sub in (os.path.join("Scripts", "Source"), os.path.join("Source", "Scripts")):
                        d = os.path.join(root, mod, sub)
                        try:
                            names = sorted(os.listdir(d), key=str.lower)
                        except OSError:
                            continue
                        for f in names:
                            if f.lower().endswith(".psc"):
                                idx[f[:-4].lower()].append(("mod '%s'" % mod, os.path.join(d, f)))
            if self.foreign_roots is DEFAULT_FOREIGN_ROOTS:
                for mod, d in EXTRA_SOURCE_DIRS:
                    try:
                        names = sorted(os.listdir(d), key=str.lower)
                    except OSError:
                        continue
                    for f in names:
                        if f.lower().endswith(".psc"):
                            idx[f[:-4].lower()].append(("mod '%s'" % mod, os.path.join(d, f)))
            self._foreign_index = idx
        return self._foreign_index

    def load_vmad(self, path):
        self.vmad = []
        self.attach = collections.defaultdict(collections.Counter)   # script -> Counter(kind)
        self.bound = collections.defaultdict(dict)                    # script -> prop -> {name, type, values}
        self.vmad_path = path
        if not path or not os.path.isfile(path):
            self.notes.append("no VMAD inventory given: parents / types that need it fall back to Form")
            return
        with open(path, encoding="utf-8") as f:
            self.vmad = json.load(f)
        for rec in self.vmad:
            for s, kind in vmad_scripts(rec):
                k = s["name"].lower()
                self.attach[k][kind] += 1
                for p in s.get("props") or []:
                    e = self.bound[k].setdefault(p["name"].lower(),
                                                 {"name": p["name"], "types": set(), "kinds": collections.Counter()})
                    e["types"].add(p["type"])
                    vals = p["value"] if isinstance(p["value"], list) else [p["value"]]
                    for val in vals:
                        bk = bound_kind(val)
                        if bk:
                            e["kinds"][bk] += 1

    def load_extras(self, path):
        """members the DLL needs that upstream does not have: lower script -> [validated entries]"""
        self.extras = {}
        self.extras_path = path
        if not path or not os.path.isfile(path):
            return
        with open(path, encoding="utf-8-sig") as f:
            data = json.load(f)
        ident = re.compile(r"^[A-Za-z_]\w*$")

        def known_type(t, where):
            base, _ = split_type(t)
            lb = base.lower()
            if lb in BUILTIN or lb in self.own_set or lb in self.vanilla:
                return True
            self.errors.append("extras: %s: type '%s' is neither a vanilla/SKSE type nor an own script" % (where, t))
            return False

        for script in sorted(data, key=str.lower):
            k = script.lower()
            if k not in self.own_set:
                self.errors.append("extras: '%s' is not an own script with a shim" % script)
                continue
            out = []
            for i, e in enumerate(data[script]):
                where = "%s[%d]" % (script, i)
                kind = str(e.get("kind", "")).lower()
                name = e.get("name", "")
                if kind not in ("event", "function"):
                    self.errors.append("extras: %s: kind must be 'event' or 'function'" % where)
                    continue
                if not isinstance(name, str) or not ident.match(name):
                    self.errors.append("extras: %s: bad name %r" % (where, name))
                    continue
                where = "%s.%s" % (script, name)
                params = []
                ok = True
                for a in e.get("params") or []:
                    if not ident.match(str(a.get("name", ""))):
                        self.errors.append("extras: %s: bad parameter name %r" % (where, a.get("name")))
                        ok = False
                        continue
                    ok = known_type(a.get("type", ""), where) and ok
                    params.append({"type": a.get("type", ""), "name": a["name"], "default": a.get("default")})
                returns = e.get("returns") or None
                if returns and returns.lower() == "none":
                    returns = None
                if returns:
                    if kind == "event":
                        self.errors.append("extras: %s: an event cannot return a value" % where)
                        ok = False
                    else:
                        ok = known_type(returns, where) and ok
                is_global = bool(e.get("global"))
                if is_global and kind == "event":
                    self.errors.append("extras: %s: an event cannot be global" % where)
                    ok = False
                if ok:
                    out.append({"kind": kind, "name": name, "params": params, "returns": returns,
                                "global": is_global})
            if out:
                self.extras[k] = out

    def load_passthrough(self, port_map, passthrough):
        """which scripts keep their original source. candidates = own scripts of a PASSTHROUGH_KINDS kind;
        passthrough = the candidates that were proven to compile against the shims."""
        self.kinds = {}
        if port_map and os.path.isfile(port_map):
            with open(port_map, encoding="utf-8") as f:
                data = json.load(f)
            for name, e in (data.get("scripts") or {}).items():
                self.kinds[name.lower()] = e.get("kind") or ""
            unknown = [self.own_name[k] for k in self.own if k not in self.kinds]
            if unknown:
                self.notes.append("no kind in port-map.json (treated as core, native): " + ", ".join(unknown))
        self.candidates = [k for k in self.own if self.kinds.get(k) in PASSTHROUGH_KINDS]
        self.pt_failed = {}
        ok = set()
        if isinstance(passthrough, str):
            if os.path.isfile(passthrough):
                with open(passthrough, encoding="utf-8") as f:
                    data = json.load(f)
                if data.get("upstream") == self.version:
                    ok = {n.lower() for n in data.get("ok") or []}
                    self.pt_failed = dict(data.get("failed") or {})
                else:
                    self.notes.append("passthrough decisions are for upstream '%s', ignored: every script is a "
                                      "native shim until build_shims.py has run" % data.get("upstream"))
            elif self.candidates:
                self.notes.append("no passthrough decisions yet: every script is a native shim until "
                                  "build_shims.py has run")
        elif passthrough:
            ok = {n.lower() for n in passthrough}
        self.passthrough = sorted(k for k in self.candidates if k in ok)
        self.pt_set = set(self.passthrough)
        for k in self.passthrough:
            if k in self.extras:
                self.errors.append("extras: %s keeps its original source (passthrough); members can only be "
                                   "added to native shims" % self.own_name[k])

    def passthrough_blob(self, k):
        """the upstream source, byte for byte, behind one comment line."""
        with open(os.path.join(self.source_dir, self.psc_files[k]), "rb") as f:
            raw = f.read()
        bom = b""
        if raw.startswith(b"\xef\xbb\xbf"):
            bom, raw = raw[:3], raw[3:]
        nl = b"\r\n" if b"\r\n" in raw else b"\n"
        line = "%s%s source, compiled against the Chains of Dominion shims." % (PASSTHROUGH_PREFIX, self.version)
        return bom + line.encode("ascii") + nl + raw

    def collect_type_bindings(self):
        """what the plugins bind to properties, per declared property type (used for unknown types)."""
        self.type_bindings = collections.defaultdict(collections.Counter)
        for k in self.own:
            for pr in self.parsed[k]["properties"]:
                base, _ = split_type(pr["type"])
                e = self.bound.get(k, {}).get(pr["name"].lower())
                if e:
                    self.type_bindings[base.lower()].update(e["kinds"])

    # ---- class resolution ------------------------------------------------------------------
    def resolve_class(self, name, _seen=None):
        """nearest own / vanilla class for a script name -> (canonical class, how) or None."""
        k = name.lower()
        if k in self._resolved:
            return self._resolved[k]
        if k in self.own_set:
            res = (self.own_name[k], "own script")
        elif k in self.vanilla:
            res = (self.vanilla_decl(k)[0], "vanilla")
        else:
            res = None
            seen = set() if _seen is None else _seen
            if k not in seen:
                seen.add(k)
                for label, path in self.foreign_index().get(k, []):
                    _, parent = script_decl(path)
                    if not parent:
                        continue
                    r = self.resolve_class(parent, seen)
                    if r:
                        how = "%s extends %s (source in %s)" % (name, parent, label)
                        if r[1] not in ("own script", "vanilla"):
                            how += "; " + r[1]
                        res = (r[0], how)
                        break
        if _seen is None or res is not None:
            self._resolved[k] = res
        return res

    def class_from_kinds(self, kinds, attach):
        """class guessed from VMAD kinds (attach=True: record types a script is attached to;
        False: forms / aliases bound to a property)."""
        known = [x for x in kinds if x not in ("?", "NONE")]
        if not known:
            return None
        if "ALIAS" in known:
            return "ReferenceAlias"
        if attach:
            classes = {ATTACH_CLASS.get(x, ATTACH_DEFAULT) for x in known}
        else:
            classes = {SIG_CLASS.get(x) for x in known}
        if len(classes) == 1 and None not in classes:
            return classes.pop()
        return None

    def foreign_class(self, name):
        """class that replaces a foreign script type -> canonical class (always succeeds)."""
        k = name.lower()
        e = self.foreign_types.get(k)
        if e is None:
            res = self.resolve_class(name)
            if res:
                cls, via = res
            else:
                cls = self.class_from_kinds(self.attach.get(k, {}), True)
                if cls:
                    via = "no source; attached to %s records in the plugins" % "/".join(sorted(self.attach[k]))
                else:
                    cls = self.class_from_kinds(self.type_bindings.get(k, {}), False)
                    if cls:
                        via = "no source; the plugins bind %s to properties of this type" \
                              % "/".join(sorted(self.type_bindings[k]))
                    else:
                        cls, via = "Form", "no source and no usable plugin binding: Form"
            e = self.foreign_types[k] = {"name": name, "class": cls, "via": via, "uses": 0}
        return e["class"]

    def decide_parent(self, k):
        orig = self.parsed[k]["extends"]
        if not orig:
            return None
        lk = orig.lower()
        if lk in self.own_set:
            return self.own_name[lk]
        if lk in self.vanilla:
            return self.vanilla_decl(lk)[0]
        res = self.resolve_class(orig)
        if res:
            cls, via = res
        else:
            cls = self.class_from_kinds(self.attach.get(k, {}), True)
            if cls:
                via = "no source for %s; script is attached to %s records" % (orig, "/".join(sorted(self.attach[k])))
            else:
                cls, via = "Form", "no source for %s and the script is not attached in any plugin: Form" % orig
                self.notes.append("%s: parent %s could not be resolved, used Form" % (self.own_name[k], orig))
        self.parent_replacements.append({"script": self.own_name[k], "original": orig, "shim": cls, "via": via})
        return cls

    def map_type(self, t, count=True):
        """type text of the original -> type text used in the shim."""
        base, arr = split_type(t)
        lb = base.lower()
        if lb in BUILTIN:
            out = BUILTIN[lb]
        elif lb == "var":
            out = "Var"
        elif lb in self.own_set:
            out = self.own_name[lb]
        elif lb in self.vanilla:
            out = self.vanilla_decl(lb)[0]
        else:
            out = self.foreign_class(base)
            if count:
                self.foreign_types[lb]["uses"] += 1
        return out + ("[]" if arr else "")

    def native_class(self, cls):
        """nearest engine-native Papyrus class of a class name ('' when there is none)."""
        seen = set()
        k = (cls or "").lower()
        while k and k not in seen:
            seen.add(k)
            if k in self.own_set:
                k = (self.shim_parent.get(k) or "").lower()
            elif k in self.vanilla:
                if k in self.engine_native:
                    return self.engine_native[k]
                k = (self.vanilla_decl(k)[1] or "").lower()
            else:
                return ""
        return ""

    def type_info(self, t):
        if not t:
            return {"type": "none", "array": False, "class": "", "native_class": ""}
        base, arr = split_type(t)
        lb = base.lower()
        if lb in BUILTIN or lb == "var":
            return {"type": lb, "array": arr, "class": "", "native_class": ""}
        return {"type": "object", "array": arr, "class": base, "native_class": self.native_class(base)}

    # ---- upstream sanity: parsed source vs compiled script ---------------------------------------
    def crosscheck_pex(self, k):
        """compare what psclib read with what the upstream .pex declares. -> list of messages"""
        msgs = []
        p = self.parsed[k]
        try:
            obj = read_pex(os.path.join(self.upstream, self.pex_files[k]))["objects"][0]
        except Exception as e:  # unreadable pex: report, do not guess
            return ["cannot read upstream pex: %s" % e]
        if (obj["parent"] or "").lower() != (p["extends"] or "").lower():
            msgs.append("parent: pex '%s', source '%s'" % (obj["parent"], p["extends"]))
        pp = {x["name"].lower(): x for x in obj["properties"]}
        sp = {x["name"].lower(): x for x in p["properties"]}
        if set(pp) != set(sp):
            msgs.append("properties only in pex %s, only in source %s"
                        % (sorted(set(pp) - set(sp)), sorted(set(sp) - set(pp))))
        for n in sorted(set(pp) & set(sp)):
            if pp[n]["type"].lower() != re.sub(r"\s+", "", sp[n]["type"]).lower():
                msgs.append("property %s: pex type %s, source type %s" % (n, pp[n]["type"], sp[n]["type"]))
        pf = {}
        for sn, fs in obj["states"].items():
            for fn, f in fs.items():
                pf[(sn.lower(), fn.lower())] = f
        sf = {}
        for f in p["functions"]:
            if not f["property"]:
                sf[((f["state"] or "").lower(), f["name"].lower())] = f
        only_pex = sorted(x for x in set(pf) - set(sf) if x[1] not in INJECTED)
        only_src = sorted(set(sf) - set(pf))
        if only_pex or only_src:
            msgs.append("functions only in pex %s, only in source %s" % (only_pex, only_src))
        for key in sorted(set(pf) & set(sf)):
            a = [t.lower() for _, t in pf[key]["params"]]
            b = [re.sub(r"\s+", "", x["type"]).lower() for x in sf[key]["params"]]
            if a != b:
                msgs.append("%s: pex params %s, source params %s" % (key, a, b))
            ra = pf[key]["returns"].lower()
            rb = re.sub(r"\s+", "", sf[key]["returns"] or "none").lower()
            if ra != rb:
                msgs.append("%s: pex returns %s, source returns %s" % (key, ra, rb))
            if pf[key]["global"] != ("global" in sf[key]["flags"]):
                msgs.append("%s: global flag differs" % (key,))
        return msgs

    # ---- extra properties bound by the plugins ----------------------------------------------------
    def declared_props(self, k):
        out = set()
        seen = set()
        while k in self.own_set and k not in seen:
            seen.add(k)
            out.update(pr["name"].lower() for pr in self.parsed[k]["properties"])
            k = (self.shim_parent.get(k) or "").lower()
        return out

    def foreign_chain_declares(self, parent, prop):
        """does the (foreign) parent chain declare the property? True / False / None (source missing)"""
        seen = set()
        k = (parent or "").lower()
        while k and k not in seen:
            seen.add(k)
            if k in self.own_set or k in self.vanilla:
                return False
            cands = self.foreign_index().get(k, [])
            if not cands:
                return None
            label, path = cands[0]
            info = psclib.parse_psc(path)
            if any(pr["name"].lower() == prop for pr in info["properties"]):
                return True
            k = (info["extends"] or "").lower()
        return False

    def vmad_prop_type(self, e):
        types = sorted(e["types"])
        if len(types) != 1:
            return None
        t = types[0]
        arr = t.endswith("[]")
        base = t[:-2] if arr else t
        if base in BUILTIN:
            out = BUILTIN[base]
        elif base == "object":
            out = self.class_from_kinds(e["kinds"], False) or "Form"
        else:
            return None
        return out + ("[]" if arr else "")

    def extra_props(self, k):
        """properties the plugins bind on this script that the upstream source does not declare:
        inherited from a replaced foreign parent, or orphaned upstream."""
        out = []
        declared = self.declared_props(k)
        orig_parent = self.parsed[k]["extends"]
        foreign_parent = bool(orig_parent) and orig_parent.lower() not in self.own_set \
            and orig_parent.lower() not in self.vanilla
        for pn in sorted(self.bound.get(k, {})):
            if pn in declared:
                continue
            e = self.bound[k][pn]
            t = self.vmad_prop_type(e)
            if not t:
                self.notes.append("%s.%s: bound by a plugin with inconsistent types %s, not emitted"
                                  % (self.own_name[k], e["name"], sorted(e["types"])))
                continue
            inherited = self.foreign_chain_declares(orig_parent, pn) if foreign_parent else False
            if inherited:
                reason = "inherited from replaced parent %s" % orig_parent
            elif inherited is None:
                reason = "assumed inherited from replaced parent %s (its source is not available)" % orig_parent
            else:
                reason = "bound by the plugin but not declared by the upstream script (orphan)"
                if self.strict_props:
                    continue
            out.append({"script": self.own_name[k], "name": e["name"], "type": t, "reason": reason})
        return out

    # ---- one shim -----------------------------------------------------------------------------
    def build_script(self, k):
        p = self.parsed[k]
        name = self.own_name[k]
        parent = self.shim_parent[k]
        funcs = collections.OrderedDict()   # lower name -> chosen definition
        events = collections.OrderedDict()
        accessors = collections.defaultdict(dict)   # prop lower -> {"get": fn, "set": fn}
        for f in p["functions"]:
            if f["property"]:
                accessors[f["property"].lower()][f["name"].lower()] = f
                continue
            table = events if f["kind"] == "event" else funcs
            cur = table.get(f["name"].lower())
            if cur is None or (cur["state"] and not f["state"]):
                table[f["name"].lower()] = f
        both = sorted(set(funcs) & set(events))
        if both:
            self.errors.append("%s: declared both as function and as event: %s" % (name, both))

        used = set(funcs) | set(events)

        def unique(want):
            n = want
            while n.lower() in used:
                n += "_"
            if n != want:
                self.renamed.append({"script": name, "wanted": want, "used": n})
            used.add(n.lower())
            return n

        def params_text(params, defaults=True):
            out = []
            for a in params:
                s = "%s %s" % (self.map_type(a["type"]), a["name"])
                if defaults and a.get("default") is not None:
                    s += " = " + a["default"]
                out.append(s)
            return ", ".join(out)

        def params_info(params):
            out = []
            for a in params:
                info = self.type_info(self.map_type(a["type"], count=False))
                out.append({"name": a["name"], "type": info["type"], "array": info["array"],
                            "class": info["class"], "native_class": info["native_class"]})
            return out

        lines = ["; Generated by tools/gen_shims.py from Diary of Mine %s. Do not edit." % self.version]
        decl = "Scriptname " + name
        if parent:
            decl += " extends " + parent
        for fl, text in (("hidden", "Hidden"), ("conditional", "Conditional")):
            if fl in p["flags"]:
                decl += " " + text
        lines.append(decl)
        table = []
        prop_names = []

        # properties
        props = [dict(pr, extra=False) for pr in p["properties"]]
        for x in self.extra_props(k):
            self.prop_extras.append(x)
            props.append({"name": x["name"], "type": x["type"], "default": None, "flags": ["auto"],
                          "auto": True, "extra": True})
        props.sort(key=lambda pr: (pr["name"].lower(), pr["name"]))
        native_lines = []
        if props:
            lines.append("")
        for pr in props:
            ptype = pr["type"] if pr["extra"] else self.map_type(pr["type"])
            tail = ""
            for fl, text in (("hidden", "Hidden"), ("conditional", "Conditional")):
                if fl in pr["flags"]:
                    tail += " " + text
            prop_names.append(pr["name"])
            if pr["auto"]:
                s = "%s Property %s" % (ptype, pr["name"])
                if pr["default"] is not None:
                    s += " = " + pr["default"]
                s += " AutoReadOnly" if "autoreadonly" in pr["flags"] else " Auto"
                lines.append(s + tail)
                self.counts["properties_auto"] += 1
                continue
            self.counts["properties_full"] += 1
            acc = accessors.get(pr["name"].lower(), {})
            if not acc:
                self.errors.append("%s.%s: full property without Get/Set" % (name, pr["name"]))
            lines.append("%s Property %s%s" % (ptype, pr["name"], tail))
            if "get" in acc:
                gname = unique("NG_Get_" + pr["name"])
                lines += ["\t%s Function Get()" % ptype, "\t\tReturn %s()" % gname, "\tEndFunction"]
                native_lines.append("%s Function %s() native" % (ptype, gname))
                table.append({"name": gname, "source": pr["name"], "kind": "getter", "static": False,
                              "returns": self.type_info(ptype), "params": []})
            if "set" in acc:
                sname = unique("NG_Set_" + pr["name"])
                lines += ["\tFunction Set(%s value)" % ptype, "\t\t%s(value)" % sname, "\tEndFunction"]
                native_lines.append("Function %s(%s value) native" % (sname, ptype))
                info = self.type_info(ptype)
                table.append({"name": sname, "source": pr["name"], "kind": "setter", "static": False,
                              "returns": self.type_info(None),
                              "params": [{"name": "value", "type": info["type"], "array": info["array"],
                                          "class": info["class"], "native_class": info["native_class"]}]})
            lines.append("EndProperty")
        if native_lines:
            lines.append("")
            lines += native_lines

        # events
        ev_native = []
        if events:
            lines.append("")
        for en in sorted(events):
            f = events[en]
            hname = unique("NG_" + f["name"])
            args = ", ".join(a["name"] for a in f["params"])
            lines += ["Event %s(%s)" % (f["name"], params_text(f["params"])),
                      "\t%s(%s)" % (hname, args), "EndEvent"]
            ev_native.append("Function %s(%s) native" % (hname, params_text(f["params"], defaults=False)))
            table.append({"name": hname, "source": f["name"], "kind": "event", "static": False,
                          "returns": self.type_info(None), "params": params_info(f["params"])})
            self.counts["events"] += 1
        if ev_native:
            lines.append("")
            lines += ev_native

        # functions
        if funcs:
            lines.append("")
        for fn in sorted(funcs):
            f = funcs[fn]
            rtype = self.map_type(f["returns"]) if f["returns"] else None
            s = "%sFunction %s(%s) native" % (rtype + " " if rtype else "", f["name"], params_text(f["params"]))
            is_global = "global" in f["flags"]
            if is_global:
                s += " global"
            lines.append(s)
            table.append({"name": f["name"], "source": f["name"], "kind": "function", "static": is_global,
                          "returns": self.type_info(rtype), "params": params_info(f["params"])})
            self.counts["functions"] += 1
            if is_global:
                self.counts["functions_global"] += 1
            if "native" in f["flags"]:
                self.notes.append("%s.%s is already native upstream" % (name, f["name"]))

        # members that exist only for the DLL (tools/shim_extras.json)
        extras = self.extras.get(k, [])
        if extras:
            lines += ["", EXTRAS_MARKER]
        for x in extras:
            hname = "NG_" + x["name"] if x["kind"] == "event" else None
            clash = [n for n in (x["name"], hname) if n and n.lower() in used]
            if clash:
                self.errors.append("extras: %s.%s collides with the upstream / generated member %s"
                                   % (name, x["name"], ", ".join(clash)))
                continue
            used.add(x["name"].lower())
            if x["kind"] == "event":
                used.add(hname.lower())
                args = ", ".join(a["name"] for a in x["params"])
                lines += ["Event %s(%s)" % (x["name"], params_text(x["params"])),
                          "\t%s(%s)" % (hname, args), "EndEvent",
                          "Function %s(%s) native" % (hname, params_text(x["params"], defaults=False))]
                table.append({"name": hname, "source": x["name"], "kind": "event", "static": False,
                              "returns": self.type_info(None), "params": params_info(x["params"])})
            else:
                rtype = self.map_type(x["returns"]) if x["returns"] else None
                s = "%sFunction %s(%s) native" % (rtype + " " if rtype else "", x["name"],
                                                  params_text(x["params"]))
                if x["global"]:
                    s += " global"
                lines.append(s)
                table.append({"name": x["name"], "source": x["name"], "kind": "function", "static": x["global"],
                              "returns": self.type_info(rtype), "params": params_info(x["params"])})
            self.counts["extras_" + x["kind"]] += 1
            self.extra_members.append({"script": name, "kind": x["kind"], "name": x["name"],
                                       "native": table[-1]["name"]})
        text = "\n".join(lines) + "\n"
        entry = {"name": name, "extends": parent or "", "native_class": self.native_class(name),
                 "functions": table}
        return text, entry, prop_names

    # ---- everything -----------------------------------------------------------------------------
    def generate(self):
        self.counts = collections.Counter()
        self.prop_extras = []
        self.extra_members = []
        self.renamed = []
        self.pex_mismatch = {}
        for k in self.own:
            msgs = self.crosscheck_pex(k)
            if msgs:
                self.pex_mismatch[self.own_name[k]] = msgs
        if self.pex_mismatch:
            self.errors.append("%d scripts: parsed source differs from the upstream pex" % len(self.pex_mismatch))
        self.texts = {}       # native shims only
        self.blobs = {}       # every script: the bytes of its file in src/
        self.entries = []
        self.props = {}
        for k in self.own:
            if k in self.pt_set:
                # original source is shipped: no natives, nothing for the DLL to register
                self.blobs[k] = self.passthrough_blob(k)
                self.entries.append({"name": self.own_name[k], "extends": self.shim_parent[k] or "",
                                     "native_class": self.native_class(self.own_name[k]), "functions": []})
                self.props[self.own_name[k]] = sorted((pr["name"] for pr in self.parsed[k]["properties"]),
                                                      key=lambda n: (n.lower(), n))
                self.counts["scripts_passthrough"] += 1
                continue
            text, entry, prop_names = self.build_script(k)
            try:
                text.encode("ascii")
            except UnicodeEncodeError:
                self.notes.append("%s: shim contains non-ASCII text (written as UTF-8)" % self.own_name[k])
            self.texts[k] = text
            self.blobs[k] = text.encode("utf-8")
            self.entries.append(entry)
            self.props[self.own_name[k]] = prop_names
            self.counts["scripts_native"] += 1
            if k in self.candidates:
                self.counts["scripts_native_fallback"] += 1
        self.counts["scripts"] = len(self.own)
        self.counts["passthrough_candidates"] = len(self.candidates)
        kinds = collections.Counter(f["kind"] for e in self.entries for f in e["functions"])
        for kind in ("function", "event", "getter", "setter"):
            self.counts["natives_" + kind] = kinds[kind]
        self.counts["natives_total"] = sum(kinds.values())
        self.counts["natives_static"] = sum(1 for e in self.entries for f in e["functions"] if f["static"])
        self.counts["properties_extra"] = len(self.prop_extras)
        return not self.errors

    def table_text(self):
        """shim-table.json, one native per line."""
        out = ['{"upstream": %s,' % json.dumps(self.version), ' "scripts": [']
        for i, e in enumerate(self.entries):
            out.append('  {"name": %s, "extends": %s, "native_class": %s,'
                       % (json.dumps(e["name"]), json.dumps(e["extends"]), json.dumps(e["native_class"])))
            if e["functions"]:
                out.append('   "functions": [')
                n = len(e["functions"])
                for j, f in enumerate(e["functions"]):
                    out.append("     " + json.dumps(f) + ("," if j < n - 1 else "]}")
                               + ("," if j == n - 1 and i < len(self.entries) - 1 else ""))
            else:
                out.append('   "functions": []}' + ("," if i < len(self.entries) - 1 else ""))
        out.append(" ]}")
        return "\n".join(out) + "\n"

    def report(self):
        return {
            "upstream": self.version,
            "counts": dict(sorted(self.counts.items())),
            "own_scripts": [self.own_name[k] for k in self.own],
            "skipped": [os.path.splitext(self.psc_files.get(k, self.pex_files.get(k, k)))[0] for k in self.skip
                        if k in self.psc_files or k in self.pex_files],
            "headers_without_pex": [os.path.splitext(self.psc_files[k])[0] for k in self.headers],
            "pex_without_source": [os.path.splitext(self.pex_files[k])[0] for k in self.pex_without_source],
            "parent_replacements": self.parent_replacements,
            "foreign_types": [self.foreign_types[k] for k in sorted(self.foreign_types)
                              if self.foreign_types[k]["uses"]],
            "extra_properties": self.prop_extras,
            "extras": self.extra_members,
            "passthrough": {
                "candidates": len(self.candidates),
                "ok": [self.own_name[k] for k in self.passthrough],
                "fallback_native": {self.own_name[k]: self.pt_failed.get(self.own_name[k], "")
                                    for k in self.candidates if k not in self.pt_set},
            },
            "renamed_natives": self.renamed,
            "properties": self.props,
            "psclib_array_gap_fixes": dict(sorted((k, v) for k, v in ARRAY_GAP_FIXES.items()
                                                  if os.path.splitext(k)[0].lower() in self.own_set)),
            "pex_mismatch": self.pex_mismatch,
            "notes": sorted(set(self.notes)),
            "errors": self.errors,
        }


HEADER_PREFIX = "; Generated by tools/gen_shims.py from "


def main(argv=None):
    ap = argparse.ArgumentParser(description="Generate native Papyrus shims for Diary of Mine.")
    ap.add_argument("upstream", help="upstream Scripts folder (*.pex and Source/*.psc)")
    ap.add_argument("out", help="output folder (src/*.psc and gen-report.json are written here)")
    ap.add_argument("version", help="upstream version string, e.g. 8.5.6f")
    ap.add_argument("--table", default=DEFAULT_TABLE, help="shim-table.json to write")
    ap.add_argument("--vmad", default=DEFAULT_VMAD, help="inventory/esm-vmad.json")
    ap.add_argument("--vanilla", nargs="+", default=None, help="vanilla / SKSE source folders (first wins)")
    ap.add_argument("--foreign-root", nargs="+", default=None,
                    help="folders whose <mod>/Scripts/Source and <mod>/Source/Scripts hold other mods' sources")
    ap.add_argument("--skip", nargs="*", default=None, help="own scripts that get no shim")
    ap.add_argument("--strict-props", action="store_true",
                    help="do not add properties that a plugin binds but the upstream script lacks")
    ap.add_argument("--extras", default=DEFAULT_EXTRAS,
                    help="optional JSON with DLL-only events / functions to add (default tools/shim_extras.json)")
    ap.add_argument("--port-map", default=DEFAULT_PORT_MAP, help="port-map.json with the kind of every script")
    ap.add_argument("--passthrough", default=None,
                    help="decisions file of build_shims.py (default <out>/passthrough.json); fragment and "
                         "magic-effect scripts listed there as ok keep their original source")
    ap.add_argument("--all-native", action="store_true", help="ignore the passthrough decisions")
    a = ap.parse_args(argv)

    decisions = None if a.all_native else (a.passthrough or os.path.join(a.out, "passthrough.json"))
    gen = Generator(a.upstream, a.version, a.vanilla, a.foreign_root, a.vmad, a.skip, a.strict_props, a.extras,
                    a.port_map, decisions)
    ok = gen.generate()
    rep = gen.report()
    if not ok:
        for e in gen.errors:
            print("ERROR:", e)
        for name, msgs in sorted(gen.pex_mismatch.items()):
            for m in msgs:
                print("  %s: %s" % (name, m))
        print("nothing written")
        return 2

    src = os.path.join(a.out, "src")
    os.makedirs(src, exist_ok=True)
    wanted = {}
    for k in gen.own:
        # file name = upstream .pex name, so the compiled shim drops in under the same name
        wanted[os.path.splitext(gen.pex_files[k])[0] + ".psc"] = gen.blobs[k]
    written = 0
    for fname in sorted(wanted):
        written += write_if_changed(os.path.join(src, fname), wanted[fname])
    removed = 0
    keep = {f.lower() for f in wanted}
    for f in sorted(os.listdir(src)):
        if f.lower().endswith(".psc") and f.lower() not in keep:
            path = os.path.join(src, f)
            with open(path, "rb") as fh:
                first = fh.readline().decode("latin-1")
            if first.lstrip("\xef\xbb\xbf").startswith((HEADER_PREFIX, PASSTHROUGH_PREFIX)):   # only our own output
                os.remove(path)
                removed += 1
    # fix the letter case of files that already existed under another case
    have = {f.lower(): f for f in os.listdir(src)}
    for fname in wanted:
        if have.get(fname.lower(), fname) != fname:
            os.rename(os.path.join(src, have[fname.lower()]), os.path.join(src, fname))
    write_if_changed(os.path.abspath(a.table), gen.table_text().encode("utf-8"))
    write_if_changed(os.path.join(a.out, "gen-report.json"),
                     (json.dumps(rep, indent=1, sort_keys=True) + "\n").encode("utf-8"))

    c = gen.counts
    print("Diary of Mine %s: %d scripts (%d written, %d stale removed)" % (a.version, c["scripts"], written, removed))
    print("native shims: %d, passthrough (original source): %d of %d candidates, %d candidates fell back to native"
          % (c["scripts_native"], c["scripts_passthrough"], c["passthrough_candidates"],
             c["scripts_native_fallback"]))
    print("natives: %d total = %d functions (%d global) + %d event handlers + %d getters + %d setters"
          % (c["natives_total"], c["natives_function"], c["functions_global"], c["natives_event"],
             c["natives_getter"], c["natives_setter"]))
    print("properties: %d auto + %d full, %d of them added from plugin bindings"
          % (c["properties_auto"], c["properties_full"], c["properties_extra"]))
    print("parents replaced: %d, foreign types replaced: %d, native names changed: %d"
          % (len(rep["parent_replacements"]), len(rep["foreign_types"]), len(rep["renamed_natives"])))
    print("extras (not in upstream): %d events + %d functions" % (c["extras_event"], c["extras_function"]))
    for n in rep["notes"]:
        print("note:", n)
    return 0


if __name__ == "__main__":
    sys.exit(main())
