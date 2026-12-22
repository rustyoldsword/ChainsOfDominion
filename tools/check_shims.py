#!/usr/bin/env python
"""Prove that the compiled shims are complete. Prints a summary, exit code 1 when a check fails.

usage:  python -I check_shims.py [upstream Scripts folder] [shims folder]
                                [--table shim-table.json] [--vmad esm-vmad.json] [--extras shim_extras.json]
                                [--skip NAME ...] [--json FILE] [--verbose]

Checks (facts are read from the compiled pex files on both sides, not from the generator's memory):
  0  the files in shims/src and shim-table.json are exactly what the generator produces now
  1  every upstream .pex (except the skipped ones) has a shim .pex, fresh and with a clean header
  2  per script: property names equal the original's (+ documented additions bound by the plugins),
     same type (after type mapping), same auto / read / write shape, same flags and default text
  3  every property the plugins bind (scripts and alias scripts) exists in the shim and its type can
     hold the bound value; scripts sit on record types their parent class fits; fragments exist
  4  every function and event name of the original (any state) is callable on the shim with the same
     parameters; events and full properties forward to their native
  5  shim-table.json matches the native declarations of the compiled shims 1:1
  6  no user / machine name or local path in src, pex and the table

FAIL = the shims are wrong. WARN = inherited from upstream (same in the original) or cannot be decided.
"""
import argparse
import collections
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
if HERE not in sys.path:
    sys.path.insert(0, HERE)
import gen_shims as G       # noqa: E402
import build_shims as B     # noqa: E402
psclib = G.psclib

# the .pex of the mod; its .psc are read from <upstream>\Source, or from the backup copy (gen_shims.source_dir_for)
DEFAULT_UPSTREAM = os.path.join(G.ROOT, "mods", "PAH Diary Of Mine", "Scripts")
DEFAULT_SHIMS = os.path.join(HERE, "..", "shims")
ALIAS_FAMILY = {"alias", "referencealias", "locationalias"}
VMAD_BUILTIN = {"int": "int", "float": "float", "bool": "bool", "string": "string"}


class Check:
    def __init__(self, num, title):
        self.num = num
        self.title = title
        self.fails = []
        self.warns = []
        self.stats = collections.OrderedDict()

    def fail(self, msg):
        self.fails.append(msg)

    def warn(self, msg):
        self.warns.append(msg)

    def stat(self, key, n=1):
        self.stats[key] = self.stats.get(key, 0) + n


def norm_type(t):
    return re.sub(r"\s+", "", t or "none").lower()


def pex_object(path):
    return G.read_pex(path)["objects"][0]


def all_functions(obj):
    """{lower name: (state, func)} over all states, the empty state wins."""
    out = {}
    for state in sorted(obj["states"], key=lambda s: (s != "", s.lower())):
        for name, f in obj["states"][state].items():
            out.setdefault(name.lower(), (state, name, f))
    return out


def main(argv=None):
    ap = argparse.ArgumentParser(description="Completeness checks for the Diary of Mine shims.")
    ap.add_argument("upstream", nargs="?", default=DEFAULT_UPSTREAM)
    ap.add_argument("shims", nargs="?", default=DEFAULT_SHIMS)
    ap.add_argument("--table", default=G.DEFAULT_TABLE)
    ap.add_argument("--vmad", default=G.DEFAULT_VMAD)
    ap.add_argument("--extras", default=G.DEFAULT_EXTRAS)
    ap.add_argument("--skip", nargs="*", default=None)
    ap.add_argument("--strict-props", action="store_true", help="the shims were generated with --strict-props")
    ap.add_argument("--port-map", default=G.DEFAULT_PORT_MAP)
    ap.add_argument("--all-native", action="store_true", help="the shims were generated with --all-native")
    ap.add_argument("--json", default=None, help="also write the results as JSON")
    ap.add_argument("--report", default=None, help="also write the Markdown build report (shims/REPORT.md)")
    ap.add_argument("--verbose", action="store_true", help="print every warning, not only the first ones")
    a = ap.parse_args(argv)

    shims = os.path.abspath(a.shims)
    src_dir = os.path.join(shims, "src")
    pex_dir = os.path.join(shims, "pex")
    with open(a.table, encoding="utf-8") as f:
        table_raw = f.read()
    table = json.loads(table_raw)
    version = table.get("upstream", "")

    decisions = None if a.all_native else os.path.join(shims, "passthrough.json")
    gen = G.Generator(a.upstream, version, None, None, a.vmad, a.skip, a.strict_props, a.extras,
                      a.port_map, decisions)
    gen_ok = gen.generate()
    pt = gen.pt_set                 # scripts shipped as their original source
    checks = []

    # upstream facts
    up_pex = {}
    for k in gen.own:
        up_pex[k] = pex_object(os.path.join(a.upstream, gen.pex_files[k]))
    src_files = {os.path.splitext(f)[0].lower(): f for f in os.listdir(src_dir) if f.lower().endswith(".psc")}
    pex_files = {os.path.splitext(f)[0].lower(): f for f in os.listdir(pex_dir) if f.lower().endswith(".pex")} \
        if os.path.isdir(pex_dir) else {}
    sh_pex = {}
    sh_hdr = {}
    for k, f in pex_files.items():
        try:
            px = G.read_pex(os.path.join(pex_dir, f))
            sh_pex[k] = px["objects"][0]
            sh_hdr[k] = px["header"]
        except Exception as e:      # reported by check 1
            sh_pex[k] = None
            sh_hdr[k] = {"error": str(e)}
    sh_psc = {k: psclib.parse_psc(os.path.join(src_dir, f)) for k, f in src_files.items()}
    extras_by_script = {k: {x["name"].lower(): x for x in v} for k, v in gen.extras.items()}

    # ---- 0: output is current ---------------------------------------------------------------
    c = Check(0, "generated files are current (no hand edits, no stale output)")
    checks.append(c)
    if not gen_ok:
        for e in gen.errors:
            c.fail("generator: " + e)
    else:
        for k in gen.own:
            want = os.path.splitext(gen.pex_files[k])[0] + ".psc"
            path = os.path.join(src_dir, want)
            c.stat("sources compared")
            try:
                with open(path, "rb") as f:
                    data = f.read()
            except OSError:
                c.fail("missing source " + want)
                continue
            if data != gen.blobs[k]:
                c.fail("%s differs from the generator output" % want)
            if k in pt:
                # first line = our comment, everything after it = the upstream file, byte for byte
                c.stat("passthrough sources")
                with open(os.path.join(gen.source_dir, gen.psc_files[k]), "rb") as f:
                    orig = f.read()
                body = data[3:] if data.startswith(b"\xef\xbb\xbf") else data
                if orig.startswith(b"\xef\xbb\xbf"):
                    orig = orig[3:]
                first, _, rest = body.partition(b"\n")
                if not first.startswith(G.PASSTHROUGH_PREFIX.encode("ascii")):
                    c.fail("%s lacks the passthrough header" % want)
                elif rest != orig:
                    c.fail("%s is not the unchanged upstream source" % want)
                else:
                    c.stat("passthrough sources byte-identical to upstream")
                continue
            if b"\r" in data:
                c.fail("%s has CR line endings" % want)
            if not data.startswith(G.HEADER_PREFIX.encode("ascii")):
                c.fail("%s lacks the generated-file header" % want)
        for k in sorted(set(src_files) - set(gen.own)):
            c.fail("unexpected source %s" % src_files[k])
        if table_raw != gen.table_text():
            c.fail("shim-table.json differs from the generator output")
        c.stat("table compared")

    # ---- 1: one shim pex per upstream pex ------------------------------------------------------
    c = Check(1, "every upstream .pex (except skipped) has a compiled shim")
    checks.append(c)
    expected = sorted(k for k in gen.pex_files if k not in gen.skip)
    c.stat("upstream pex", len(gen.pex_files))
    c.stat("skipped", len([k for k in gen.skip if k in gen.pex_files]))
    for k in expected:
        if k not in gen.own_set:
            c.fail("%s: upstream pex has no source, no shim can be generated" % gen.pex_files[k])
            continue
        if k not in pex_files or sh_pex.get(k) is None:
            c.fail("%s: no shim pex%s" % (gen.pex_files[k], " (%s)" % sh_hdr[k]["error"] if k in sh_hdr else ""))
            continue
        c.stat("shim pex present")
        if sh_pex[k]["name"].lower() != k:
            c.fail("%s: pex declares script '%s'" % (pex_files[k], sh_pex[k]["name"]))
        if os.path.splitext(pex_files[k])[0] != os.path.splitext(gen.pex_files[k])[0]:
            c.fail("%s: file name differs from upstream %s" % (pex_files[k], gen.pex_files[k]))
        if k in src_files and os.path.getmtime(os.path.join(pex_dir, pex_files[k])) < \
                os.path.getmtime(os.path.join(src_dir, src_files[k])):
            c.fail("%s is older than its source (stale pex)" % pex_files[k])
        h = sh_hdr[k]
        if h["user"] != B.NEUTRAL_NAME.decode("ascii") or h["machine"] != B.NEUTRAL_NAME.decode("ascii") \
                or "\\" in h["source"] or "/" in h["source"]:
            c.fail("%s: header not scrubbed (%s | %s | %s)" % (pex_files[k], h["source"], h["user"], h["machine"]))
        else:
            c.stat("headers scrubbed")
    for k in sorted(set(pex_files) - set(expected)):
        c.fail("unexpected pex %s" % pex_files[k])
    usable = [k for k in gen.own if sh_pex.get(k) is not None and k in sh_psc]

    def shim_native_class(k):
        return gen.native_class(sh_pex[k]["name"])

    # which extra properties are legitimate: bound by a plugin and absent upstream
    def allowed_extra_props(k):
        return {pn for pn in gen.bound.get(k, {}) if pn not in {p["name"].lower() for p in up_pex[k]["properties"]}}

    # ---- 2: properties -----------------------------------------------------------------------
    c = Check(2, "property sets equal the original's (plus documented plugin-bound additions)")
    checks.append(c)
    added = []
    for k in usable:
        name = gen.own_name[k]
        up = {p["name"].lower(): p for p in up_pex[k]["properties"]}
        sh = {p["name"].lower(): p for p in sh_pex[k]["properties"]}
        up_src = {p["name"].lower(): p for p in gen.parsed[k]["properties"]}
        sh_src = {p["name"].lower(): p for p in sh_psc[k]["properties"]}
        c.stat("scripts")
        c.stat("upstream properties", len(up))
        c.stat("shim properties", len(sh))
        for pn in sorted(set(up) - set(sh)):
            c.fail("%s.%s: property missing in the shim" % (name, up[pn]["name"]))
        allowed = set() if k in pt else allowed_extra_props(k)
        if k in pt:
            c.stat("passthrough scripts")
        for pn in sorted(set(sh) - set(up)):
            if pn in allowed:
                added.append("%s.%s" % (name, sh[pn]["name"]))
                c.stat("added (plugin-bound, not declared upstream)")
            else:
                c.fail("%s.%s: property does not exist upstream and no plugin binds it" % (name, sh[pn]["name"]))
        for pn in sorted(set(up) & set(sh)):
            u, s = up[pn], sh[pn]
            want = norm_type(u["type"] if k in pt else gen.map_type(u["type"], count=False))
            if norm_type(s["type"]) != want:
                c.fail("%s.%s: type %s, expected %s" % (name, u["name"], s["type"], want))
            elif norm_type(u["type"]) != want:
                c.stat("types changed by the foreign-type mapping")
            if (u["auto"], u["read"], u["write"]) != (s["auto"], s["read"], s["write"]):
                c.fail("%s.%s: auto/read/write %s, upstream %s"
                       % (name, u["name"], (s["auto"], s["read"], s["write"]), (u["auto"], u["read"], u["write"])))
            us, ss = up_src.get(pn), sh_src.get(pn)
            if us and ss:
                if sorted(us["flags"]) != sorted(ss["flags"]):
                    c.fail("%s.%s: flags %s, upstream %s" % (name, u["name"], ss["flags"], us["flags"]))
                if (us["default"] or "") != (ss["default"] or ""):
                    c.fail("%s.%s: default %r, upstream %r" % (name, u["name"], ss["default"], us["default"]))
            else:
                c.fail("%s.%s: not found in the source text" % (name, u["name"]))
            if s["name"] != u["name"] and s["name"].lower() == u["name"].lower():
                c.stat("letter case differs")
            # a full property must forward to its native accessor
            if k not in pt and not s["auto"] and not ("autoreadonly" in (ss or {}).get("flags", [])):
                for acc, prefix in (("get", "NG_Get_"), ("set", "NG_Set_")):
                    if acc in s:
                        calls = [x.lower() for x in s[acc]["calls"]]
                        if not any(x.startswith(prefix.lower()) for x in calls):
                            c.fail("%s.%s: %s does not call %s<Prop>" % (name, u["name"], acc, prefix))
                        else:
                            c.stat("accessors forwarding to a native")
    c.added = added

    # ---- 3: plugin bindings --------------------------------------------------------------------
    c = Check(3, "every plugin-bound property exists with a type that can hold the bound value")
    checks.append(c)
    attached_to = collections.defaultdict(set)      # (plugin, id, alias) -> scripts attached there
    plugins = set()
    for rec in gen.vmad:
        r = rec["record"]
        plugins.add(r["plugin"].lower())
        v = rec.get("vmad") or {}
        for s in v.get("scripts") or []:
            attached_to[(r["plugin"].lower(), r["id"], -1)].add(s["name"].lower())
        for al in v.get("aliases") or []:
            for s in al.get("scripts") or []:
                attached_to[(r["plugin"].lower(), r["id"], al["alias"])].add(s["name"].lower())

    def ancestors(cls):
        out = []
        k = cls.lower()
        while k and k not in out:
            out.append(k)
            if k in gen.own_set:
                k = (gen.shim_parent.get(k) or "").lower()
            elif k in gen.vanilla:
                k = (gen.vanilla_decl(k)[1] or "").lower()
            else:
                break
        return out

    not_ours = collections.Counter()
    orphan_pt = set()
    no_source = collections.defaultdict(set)
    for rec in gen.vmad:
        r = rec["record"]
        where = "%s %s:%s" % (r["sig"], r["plugin"], r["id"])
        for s, kind in G.vmad_scripts(rec):
            k = s["name"].lower()
            if k not in gen.own_set:
                if k in gen.vanilla:
                    not_ours["vanilla / Creation Club script"] += 1
                elif k in gen.skip:
                    not_ours["skipped script"] += 1
                elif k in gen.psc_files or gen.foreign_index().get(k):
                    not_ours["other mod's script"] += 1
                else:
                    not_ours["script with no pex upstream and no source in any known folder"] += 1
                    no_source[s["name"]].add(r["plugin"])
                continue
            c.stat("script attachments")
            if sh_pex.get(k) is None:
                c.fail("%s: no shim for attached script %s" % (where, s["name"]))
                continue
            # the script must fit the record it sits on
            want_cls = G.ATTACH_CLASS.get(kind, G.ATTACH_DEFAULT)
            nat = shim_native_class(k)
            if kind == "ALIAS":
                fits = nat.lower() in ALIAS_FAMILY
            elif want_cls == G.ATTACH_DEFAULT:
                fits = "objectreference" in ancestors(nat) or nat == "Form"
            else:
                fits = want_cls.lower() in ancestors(nat)
            if not fits:
                c.fail("%s: script %s (native class %s) is attached to a %s" % (where, s["name"], nat, kind))
            props = {p["name"].lower(): p for p in sh_pex[k]["properties"]}
            up_props = {p["name"].lower(): p for p in up_pex[k]["properties"]}
            for p in s.get("props") or []:
                c.stat("bound properties")
                sp = props.get(p["name"].lower())
                if sp is None:
                    if k in pt and p["name"].lower() not in up_props:
                        # original source is shipped unchanged, the orphan binding stays an upstream issue
                        c.stat("bound but undeclared in a passthrough script (same in upstream)")
                        orphan_pt.add("%s.%s" % (gen.own_name[k], p["name"]))
                    else:
                        c.fail("%s: %s.%s is bound but not declared by the shim" % (where, s["name"], p["name"]))
                    continue
                unchanged = p["name"].lower() in up_props and \
                    norm_type(up_props[p["name"].lower()]["type"]) == norm_type(sp["type"])
                report = c.warn if unchanged else c.fail
                tag = " [same in upstream]" if unchanged else ""
                base, arr = G.split_type(sp["type"])
                vt = p["type"]
                varr = vt.endswith("[]")
                vbase = vt[:-2] if varr else vt
                if varr != arr:
                    report("%s: %s.%s is %s but the plugin binds %s%s" % (where, s["name"], p["name"],
                                                                         sp["type"], vt, tag))
                    continue
                if vbase in VMAD_BUILTIN:
                    if base.lower() != vbase:
                        report("%s: %s.%s is %s but the plugin binds %s%s" % (where, s["name"], p["name"],
                                                                             sp["type"], vt, tag))
                    else:
                        c.stat("value bindings ok")
                    continue
                if base.lower() in G.BUILTIN:
                    report("%s: %s.%s is %s but the plugin binds an object%s" % (where, s["name"], p["name"],
                                                                                sp["type"], tag))
                    continue
                nat = gen.native_class(base)
                vals = p["value"] if isinstance(p["value"], list) else [p["value"]]
                for val in vals:
                    bk = G.bound_kind(val)
                    form = (val or {}).get("form") or {}
                    target = "%s %s:%s" % (form.get("sig"), form.get("plugin"), form.get("id"))
                    if bk == "NONE":
                        c.stat("object bindings to None")
                        continue
                    if bk == "ALIAS":
                        if nat.lower() not in ALIAS_FAMILY:
                            report("%s: %s.%s is %s (native %s) but the plugin binds quest ALIAS %s of %s%s"
                                   % (where, s["name"], p["name"], sp["type"], nat or "?", val.get("alias"),
                                      target, tag))
                            continue
                    elif bk == "?":
                        c.stat("object bindings into other plugins (type not checkable)")
                        continue
                    else:
                        fcls = G.SIG_CLASS.get(bk)
                        if not fcls:
                            c.warn("%s: %s.%s bound to a %s record, class unknown to the checker"
                                   % (where, s["name"], p["name"], bk))
                            continue
                        if nat.lower() not in ancestors(fcls):
                            report("%s: %s.%s is %s (native %s) but the plugin binds a %s (%s)%s"
                                   % (where, s["name"], p["name"], sp["type"], nat or "?", bk, target, tag))
                            continue
                    # an own script type needs that script on the bound quest / alias
                    if base.lower() in gen.own_set and bk in ("ALIAS", "QUST") \
                            and (form.get("plugin") or "").lower() in plugins:
                        key = ((form.get("plugin") or "").lower(), form.get("id"),
                               val.get("alias", -1) if bk == "ALIAS" else -1)
                        if base.lower() not in attached_to.get(key, set()):
                            c.warn("%s: %s.%s is %s but %s%s carries no such script [same in upstream]"
                                   % (where, s["name"], p["name"], sp["type"], target,
                                      " alias %s" % val.get("alias") if bk == "ALIAS" else ""))
                            continue
                    c.stat("object bindings ok")
        # fragments named by the record must exist
        v = rec.get("vmad") or {}
        for fr in v.get("fragments") or []:
            k = (fr.get("script") or v.get("fragment_file") or "").lower()
            if k in gen.own_set and sh_pex.get(k) is not None:
                c.stat("fragments")
                if fr["fragment"].lower() not in {n.lower() for n in sh_pex[k]["states"].get("", {})}:
                    if fr["fragment"].lower() in all_functions(up_pex[k]):
                        c.fail("%s: fragment %s.%s missing in the shim" % (where, fr.get("script"), fr["fragment"]))
                    else:
                        c.warn("%s: the record names fragment %s.%s, which the upstream script does not define "
                               "either [same in upstream]" % (where, gen.own_name[k], fr["fragment"]))
    for kind, n in sorted(not_ours.items()):
        c.stat("attachments of a " + kind + " (no shim)", n)
    if orphan_pt:
        c.warn("%d properties are bound by the plugin but not declared by a passthrough script (its source is the "
               "unchanged original, the engine logs the same error as upstream): %s"
               % (len(orphan_pt), ", ".join(sorted(orphan_pt, key=str.lower))))
    if no_source:
        c.warn("%d attached scripts are not own scripts (no upstream pex) and have no source here, so they get "
               "no shim: %s" % (len(no_source), ", ".join("%s (%s)" % (n, "/".join(sorted(no_source[n])))
                                                         for n in sorted(no_source, key=str.lower))))

    # ---- 4: functions and events -----------------------------------------------------------------
    c = Check(4, "every function and event of the original (any state) is callable on the shim")
    checks.append(c)
    for k in usable:
        name = gen.own_name[k]
        if k in pt:
            # compiled from the original source: must have the same shape as the upstream pex
            c.stat("passthrough scripts")
            u, s = up_pex[k], sh_pex[k]
            same = True
            if {x.lower() for x in u["states"]} != {x.lower() for x in s["states"]}:
                c.fail("%s: states differ from upstream" % name)
                same = False
            if sorted(u["variables"]) != sorted(s["variables"]):
                c.fail("%s: script variables differ from upstream" % name)
                same = False
            us = {(st.lower(), fn.lower()): f for st, fs in u["states"].items() for fn, f in fs.items()}
            ss = {(st.lower(), fn.lower()): f for st, fs in s["states"].items() for fn, f in fs.items()}
            if set(us) != set(ss):
                c.fail("%s: members differ from upstream: %s" % (name, sorted(set(us) ^ set(ss))[:6]))
                same = False
            for key in sorted(set(us) & set(ss)):
                uf, sf = us[key], ss[key]
                c.stat("passthrough members")
                if (uf["params"], uf["returns"].lower(), uf["global"], uf["native"]) != \
                        (sf["params"], sf["returns"].lower(), sf["global"], sf["native"]):
                    c.fail("%s.%s: signature differs from upstream" % (name, key[1]))
                    same = False
                elif [x.lower() for x in uf["calls"]] != [x.lower() for x in sf["calls"]]:
                    c.fail("%s.%s: body differs from upstream (call sequence)" % (name, key[1]))
                    same = False
            if same:
                c.stat("passthrough scripts with the members, signatures and call sequences of upstream")
            continue
        src_kind = {}
        for f in gen.parsed[k]["functions"]:
            if not f["property"]:
                src_kind.setdefault(f["name"].lower(), f["kind"])
        up = all_functions(up_pex[k])
        sh = {n.lower(): (n, f) for n, f in sh_pex[k]["states"].get("", {}).items()}
        if set(sh_pex[k]["states"]) - {""}:
            c.fail("%s: shim has states %s" % (name, sorted(set(sh_pex[k]["states"]) - {""})))
        if sh_pex[k]["variables"]:
            hidden = [v for v, _ in sh_pex[k]["variables"] if not v.startswith("::")]
            if hidden:
                c.fail("%s: shim has script variables %s" % (name, hidden))
        extras = extras_by_script.get(k, {})
        for fn in sorted(up):
            state, uname, uf = up[fn]
            if fn in G.INJECTED and fn not in src_kind:
                continue                      # added by the compiler, not a member of the source
            c.stat("upstream members (distinct names)")
            if fn not in sh:
                c.fail("%s.%s: missing in the shim" % (name, uname))
                continue
            sname, sf = sh[fn]
            want = [norm_type(gen.map_type(t, count=False)) for _, t in uf["params"]]
            got = [norm_type(t) for _, t in sf["params"]]
            if want != got:
                c.fail("%s.%s: parameters %s, upstream (mapped) %s" % (name, uname, got, want))
            elif [norm_type(t) for _, t in uf["params"]] != got:
                c.stat("signatures changed by the foreign-type mapping")
            if [n.lower() for n, _ in uf["params"]] != [n.lower() for n, _ in sf["params"]]:
                c.fail("%s.%s: parameter names differ" % (name, uname))
            wret = norm_type(gen.map_type(uf["returns"], count=False)) if norm_type(uf["returns"]) != "none" \
                else "none"
            if norm_type(sf["returns"]) != wret:
                c.fail("%s.%s: returns %s, upstream (mapped) %s" % (name, uname, sf["returns"], wret))
            elif norm_type(uf["returns"]) != wret:
                c.stat("return types changed by the foreign-type mapping")
            if sf["global"] != uf["global"]:
                c.fail("%s.%s: global flag differs" % (name, uname))
            kind = src_kind.get(fn, "function")
            if kind == "event":
                c.stat("events")
                if sf["native"]:
                    c.fail("%s.%s: event was emitted as a native function" % (name, uname))
                    continue
                target = [x for x in sf["calls"] if x.lower().startswith("ng_")]
                if len(target) != 1 or target[0].lower() not in sh or not sh[target[0].lower()][1]["native"]:
                    c.fail("%s.%s: event does not forward to exactly one native NG_ handler" % (name, uname))
                    continue
                hf = sh[target[0].lower()][1]
                if [norm_type(t) for _, t in hf["params"]] != got:
                    c.fail("%s.%s: handler %s has other parameters" % (name, uname, target[0]))
                else:
                    c.stat("events forwarding to a native handler")
            else:
                c.stat("functions")
                if not sf["native"]:
                    c.fail("%s.%s: function is not native" % (name, uname))
                else:
                    c.stat("functions native")
        # members of the shim that upstream does not have must be explained
        full_props = {p["name"].lower() for p in sh_pex[k]["properties"] if not p["auto"]}
        ev_names = {n for n, kd in src_kind.items() if kd == "event"} | \
                   {n for n, x in extras.items() if x["kind"] == "event"}
        for fn in sorted(set(sh) - set(up)):
            sname, sf = sh[fn]
            if fn in ("getstate", "gotostate", "onbeginstate", "onendstate") and not sf["native"]:
                continue
            if fn in extras:
                c.stat("extras from shim_extras.json")
                continue
            if fn.startswith("ng_get_") and fn[7:].rstrip("_") in full_props:
                c.stat("native getters")
                continue
            if fn.startswith("ng_set_") and fn[7:].rstrip("_") in full_props:
                c.stat("native setters")
                continue
            if fn.startswith("ng_") and fn[3:].rstrip("_") in ev_names:
                c.stat("native event handlers")
                continue
            c.fail("%s.%s: member exists only in the shim and is not explained" % (name, sname))
        for xn, x in sorted(extras.items()):
            if xn not in sh:
                c.fail("%s.%s: extra from shim_extras.json missing in the shim" % (name, x["name"]))

    # ---- 5: table ------------------------------------------------------------------------------
    c = Check(5, "shim-table.json matches the compiled native declarations 1:1")
    checks.append(c)
    t_scripts = {s["name"].lower(): s for s in table.get("scripts", [])}
    if len(t_scripts) != len(table.get("scripts", [])):
        c.fail("duplicate script names in the table")
    for k in sorted(set(t_scripts) - set(usable)):
        c.fail("table lists %s which has no compiled shim" % t_scripts[k]["name"])
    for k in usable:
        name = gen.own_name[k]
        ts = t_scripts.get(k)
        if ts is None:
            c.fail("%s: not in the table" % name)
            continue
        c.stat("scripts")
        obj = sh_pex[k]
        if ts["name"] != obj["name"] and ts["name"].lower() != obj["name"].lower():
            c.fail("%s: table name %s" % (name, ts["name"]))
        if (ts["extends"] or "").lower() != (obj["parent"] or "").lower():
            c.fail("%s: table extends '%s', pex parent '%s'" % (name, ts["extends"], obj["parent"]))
        if ts["native_class"] != shim_native_class(k):
            c.fail("%s: table native_class '%s', expected '%s'" % (name, ts["native_class"], shim_native_class(k)))
        if ts["native_class"] and ts["native_class"].lower() not in gen.engine_native:
            c.fail("%s: native_class %s is not an engine class" % (name, ts["native_class"]))
        natives = {n: f for st in obj["states"].values() for n, f in st.items() if f["native"]}
        tf = ts["functions"]
        if k in pt:
            c.stat("passthrough scripts (no natives, empty functions list)")
            if tf or natives:
                c.fail("%s: passthrough script has %d natives in the table, %d in the pex"
                       % (name, len(tf), len(natives)))
            continue
        c.stat("natives in pex", len(natives))
        c.stat("natives in table", len(tf))
        if len(tf) != len(natives):
            c.fail("%s: %d natives in the table, %d in the pex" % (name, len(tf), len(natives)))
        tnames = [f["name"] for f in tf]
        if len(set(n.lower() for n in tnames)) != len(tnames):
            c.fail("%s: duplicate native names in the table" % name)
        lower_natives = {n.lower(): (n, f) for n, f in natives.items()}
        for n in sorted(set(lower_natives) - {x.lower() for x in tnames}):
            c.fail("%s.%s: native in the pex but not in the table" % (name, lower_natives[n][0]))
        # declaration order of the source
        decl = [f["name"] for f in sorted(sh_psc[k]["functions"], key=lambda f: f["line"])
                if "native" in f["flags"] and not f["property"]]
        if decl != tnames:
            c.fail("%s: table order / names differ from the declaration order in the source" % name)
        if not ts["native_class"] and any(not f["static"] for f in tf):
            c.warn("%s has no parent class but %d non-global natives (%s): there is no engine type for 'self'"
                   % (name, sum(1 for f in tf if not f["static"]),
                      ", ".join(f["name"] for f in tf if not f["static"])))
        for f in tf:
            got = lower_natives.get(f["name"].lower())
            if got is None:
                c.fail("%s.%s: in the table but not a native of the pex" % (name, f["name"]))
                continue
            pname, pf = got
            if pname != f["name"] and pname.lower() != f["name"].lower():
                c.fail("%s.%s: name differs from the pex (%s)" % (name, f["name"], pname))
            if f["static"] != pf["global"]:
                c.fail("%s.%s: static flag differs from the pex" % (name, f["name"]))
            if f["kind"] not in ("function", "event", "getter", "setter"):
                c.fail("%s.%s: bad kind %s" % (name, f["name"], f["kind"]))
            c.stat("kind " + f["kind"])
            if len(f["params"]) != len(pf["params"]):
                c.fail("%s.%s: %d parameters in the table, %d in the pex"
                       % (name, f["name"], len(f["params"]), len(pf["params"])))
                continue
            c.stat("parameters", len(f["params"]))

            def as_type(d):
                if d["type"] == "none":
                    return "none"
                base = d["class"] if d["type"] == "object" else d["type"]
                return (base + ("[]" if d["array"] else "")).lower()

            for d, (pn, ptype) in zip(f["params"], pf["params"]):
                if d["name"].lower() != pn.lower() or as_type(d) != norm_type(ptype):
                    c.fail("%s.%s: parameter %s %s, pex has %s %s"
                           % (name, f["name"], as_type(d), d["name"], ptype, pn))
            if as_type(f["returns"]) != norm_type(pf["returns"]):
                c.fail("%s.%s: returns %s, pex has %s" % (name, f["name"], as_type(f["returns"]), pf["returns"]))
            for d in f["params"] + [f["returns"]]:
                if d["type"] == "object":
                    want = gen.native_class(d["class"])
                    if d["native_class"] != want or not want or want.lower() not in gen.engine_native:
                        c.fail("%s.%s: native_class '%s' for class %s, expected '%s'"
                               % (name, f["name"], d["native_class"], d["class"], want))
                    lk = d["class"].lower()
                    if lk not in gen.own_set and lk not in gen.vanilla:
                        c.fail("%s.%s: class %s is a foreign type" % (name, f["name"], d["class"]))
                elif d["class"] or d["native_class"]:
                    c.fail("%s.%s: class given for a non-object type" % (name, f["name"]))
                if d["type"] not in ("none", "int", "float", "bool", "string", "object"):
                    c.fail("%s.%s: type %s is outside the contract" % (name, f["name"], d["type"]))

    # ---- 6: nothing local ships ------------------------------------------------------------------
    c = Check(6, "no user / machine name or local path in src, pex and the table")
    checks.append(c)
    scan = [os.path.join(src_dir, f) for f in sorted(src_files.values())] + \
           [os.path.join(pex_dir, f) for f in sorted(pex_files.values())] + [a.table]
    c.stat("files scanned", len(scan))
    for path, pat, n in B.leak_scan(scan):
        c.fail("%s contains '%s' x%d" % (path, pat, n))
    # no type of another mod may be referenced by a compiled shim
    foreign_refs = 0
    for k in usable:
        obj = sh_pex[k]
        types = {obj["parent"]} | {p["type"] for p in obj["properties"]}
        for f in obj["states"].get("", {}).values():
            types.add(f["returns"])
            types.update(t for _, t in f["params"])
        for t in types:
            base = G.split_type(t)[0].lower()
            if base and base not in G.BUILTIN and base != "none" and base not in gen.own_set \
                    and base not in gen.vanilla:
                foreign_refs += 1
                c.fail("%s references the foreign type %s" % (gen.own_name[k], t))
    c.stat("foreign type references", foreign_refs)

    # ---- summary ---------------------------------------------------------------------------------
    fallback = [k for k in gen.candidates if k not in pt]
    print("Diary of Mine %s shims - %d scripts: %d native shims (%d core + %d fragment / magic-effect scripts "
          "that fell back to native) + %d passthrough (original source) of %d candidates"
          % (version, len(gen.own), len(gen.own) - len(pt), len(gen.own) - len(gen.candidates), len(fallback),
             len(pt), len(gen.candidates)))
    for k in fallback:
        print("       fell back to native: %s - %s"
              % (gen.own_name[k], gen.pt_failed.get(gen.own_name[k]) or "no passthrough decision recorded"))
    limit = None if a.verbose else 12
    failed = 0
    for c in checks:
        status = "FAIL" if c.fails else "PASS"
        failed += bool(c.fails)
        print("[%s] (%d) %s" % (status, c.num, c.title))
        if c.stats:
            print("       " + "; ".join("%s: %d" % kv for kv in c.stats.items()))
        for m in c.fails[:limit]:
            print("       FAIL " + m)
        if limit and len(c.fails) > limit:
            print("       ... %d more failures" % (len(c.fails) - limit))
        if c.warns:
            print("       %d warnings" % len(c.warns))
            for m in c.warns[:limit]:
                print("       warn " + m)
            if limit and len(c.warns) > limit:
                print("       ... %d more warnings (use --verbose)" % (len(c.warns) - limit))
        if getattr(c, "added", None):
            print("       added properties: " + ", ".join(c.added))
    print("RESULT: %s (%d of %d checks failed)" % ("FAIL" if failed else "PASS", failed, len(checks)))
    if a.json:
        data = {"upstream": version, "result": "FAIL" if failed else "PASS",
                "checks": [{"num": c.num, "title": c.title, "status": "FAIL" if c.fails else "PASS",
                            "stats": c.stats, "fails": c.fails, "warns": c.warns,
                            "added": getattr(c, "added", [])} for c in checks]}
        G.write_if_changed(os.path.abspath(a.json), (json.dumps(data, indent=1) + "\n").encode("utf-8"))
    if a.report:
        text = build_report(gen, checks, version, shims, up_pex)
        G.write_if_changed(os.path.abspath(a.report), text.encode("utf-8"))
    return 1 if failed else 0


def build_report(gen, checks, version, shims, up_pex):
    """Markdown build report, made only from the generator data, compile.log and the check results."""
    rep = gen.report()
    cnt = collections.Counter(rep["counts"])
    pt = gen.pt_set
    L = []
    add = L.append
    add("# Diary of Mine %s - shims for Chains of Dominion: build report" % version)
    add("")
    add("Generated by `tools/check_shims.py --report` from the generator data, `compile.log` and the check")
    add("results. Do not edit; rerun `tools/build_shims.py`, then `tools/check_shims.py --report shims/REPORT.md`.")
    add("Work document (it names local paths): only `src/*.psc`, `pex/*.pex` and `data/shim-table.json` ship.")
    add("")
    add("## Counts")
    add("")
    add("| | |")
    add("|---|---|")
    add("| upstream sources / compiled scripts | %d psc / %d pex |" % (len(gen.psc_files), len(gen.pex_files)))
    add("| headers of other mods (source without pex, no shim) | %d |" % len(gen.headers))
    add("| skipped own scripts | %d (%s) |" % (len(rep["skipped"]), ", ".join(rep["skipped"]) or "-"))
    add("| **scripts built** | **%d** |" % len(gen.own))
    add("| - core scripts as all-native shims | %d |" % (len(gen.own) - len(gen.candidates)))
    add("| - fragment / magic-effect scripts kept as original source (passthrough) | %d of %d candidates |"
        % (len(pt), len(gen.candidates)))
    add("| - fragment / magic-effect scripts that fell back to an all-native shim | %d |"
        % (len(gen.candidates) - len(pt)))
    by_kind = collections.Counter(gen.kinds.get(k, "?") for k in gen.own)
    add("| scripts by kind (port-map.json) | %s |" % ", ".join("%s %d" % kv for kv in sorted(by_kind.items())))
    by_class = collections.Counter(e["native_class"] or "(no parent)" for e in gen.entries)
    add("| scripts by engine class | %s |" % ", ".join("%s %d" % kv for kv in by_class.most_common()))
    add("| **natives in shim-table.json** | **%d** |" % cnt["natives_total"])
    add("| - functions | %d (%d of them global / static) |" % (cnt["natives_function"], cnt["natives_static"]))
    add("| - event handlers `NG_<Event>` | %d (%d of them extras) |" % (cnt["natives_event"], cnt["extras_event"]))
    add("| - property getters `NG_Get_<Prop>` | %d |" % cnt["natives_getter"])
    add("| - property setters `NG_Set_<Prop>` | %d |" % cnt["natives_setter"])
    add("| scripts with natives / with an empty functions list | %d / %d |"
        % (sum(1 for e in gen.entries if e["functions"]), sum(1 for e in gen.entries if not e["functions"])))
    add("| properties of the native shims | %d auto / AutoReadOnly + %d full, %d of them added from plugin bindings |"
        % (cnt["properties_auto"], cnt["properties_full"], cnt["properties_extra"]))
    big = sorted(((len(e["functions"]), e["name"]) for e in gen.entries), reverse=True)[:6]
    add("| largest scripts (natives) | %s |" % ", ".join("%s %d" % (n, c) for c, n in big))
    add("")
    add("## Passthrough (original source compiled against the shims)")
    add("")
    cand_kind = collections.Counter(gen.kinds.get(k, "?") for k in gen.candidates)
    ok_kind = collections.Counter(gen.kinds.get(k, "?") for k in gen.passthrough)
    add("| kind | candidates | kept as source | fell back to native |")
    add("|---|---|---|---|")
    for kind in sorted(cand_kind):
        add("| %s | %d | %d | %d |" % (kind, cand_kind[kind], ok_kind[kind], cand_kind[kind] - ok_kind[kind]))
    add("")
    add("A passthrough file is the upstream source byte for byte behind one comment line; its script has an empty")
    add("`functions` list in shim-table.json (nothing to register). Core kinds are always all-native shims.")
    add("")
    add("### Fragments that could not be kept as source")
    add("")
    fb = [k for k in gen.candidates if k not in pt]
    if fb:
        add("| script | kind | natives | compiler's first error |")
        add("|---|---|---|---|")
        nat = {e["name"]: len(e["functions"]) for e in gen.entries}
        for k in fb:
            n = gen.own_name[k]
            add("| %s | %s | %d | `%s` |" % (n, gen.kinds.get(k, "?"), nat.get(n, 0),
                                            (gen.pt_failed.get(n) or "no decision recorded").replace("|", "/")))
    else:
        add("None.")
    add("")
    add("## Extras (members that do not exist upstream, from tools/shim_extras.json)")
    add("")
    if rep["extras"]:
        add("| script | kind | member | native |")
        add("|---|---|---|---|")
        for x in rep["extras"]:
            add("| %s | %s | %s | %s |" % (x["script"], x["kind"], x["name"], x["native"]))
    else:
        add("None.")
    add("")
    add("## Parent replacements")
    add("")
    if rep["parent_replacements"]:
        add("| script | upstream parent | shim parent | resolved from |")
        add("|---|---|---|---|")
        for x in rep["parent_replacements"]:
            add("| %s | %s | %s | %s |" % (x["script"], x["original"], x["shim"], x["via"]))
    else:
        add("None.")
    add("")
    add("## Foreign types replaced in the native shims")
    add("")
    add("| foreign type | replaced by | uses | resolved from |")
    add("|---|---|---|---|")
    for x in rep["foreign_types"]:
        add("| %s | %s | %d | %s |" % (x["name"], x["class"], x["uses"], x["via"]))
    add("")
    changed = {"return type": [], "parameter": [], "property": []}
    for k in gen.own:
        if k in pt:
            continue
        seen = set()
        for f in gen.parsed[k]["functions"]:
            if f["property"] or f["name"].lower() in seen:
                continue
            seen.add(f["name"].lower())
            if f["returns"] and norm_type(gen.map_type(f["returns"], False)) != norm_type(f["returns"]):
                changed["return type"].append("%s.%s: %s -> %s" % (gen.own_name[k], f["name"], f["returns"],
                                                                 gen.map_type(f["returns"], False)))
            for p in f["params"]:
                if norm_type(gen.map_type(p["type"], False)) != norm_type(p["type"]):
                    changed["parameter"].append("%s.%s(%s %s -> %s)%s"
                                                % (gen.own_name[k], f["name"], p["type"], p["name"],
                                                   gen.map_type(p["type"], False),
                                                   " [event]" if f["kind"] == "event" else ""))
        for pr in gen.parsed[k]["properties"]:
            if norm_type(gen.map_type(pr["type"], False)) != norm_type(pr["type"]):
                changed["property"].append("%s.%s: %s -> %s" % (gen.own_name[k], pr["name"], pr["type"],
                                                              gen.map_type(pr["type"], False)))
    for what in ("return type", "parameter", "property"):
        add("Members with a changed %s (%d):" % (what, len(changed[what])))
        add("")
        for x in changed[what]:
            add("- `%s`" % x)
        add("")
    add("## Emitted differently from the upstream declaration")
    add("")
    add("Properties added to native shims because a plugin binds them and the upstream script does not declare them:")
    add("")
    if rep["extra_properties"]:
        add("| script | property | type | reason |")
        add("|---|---|---|---|")
        for x in rep["extra_properties"]:
            add("| %s | %s | %s | %s |" % (x["script"], x["name"], x["type"], x["reason"]))
    else:
        add("None.")
    add("")
    add("- natives renamed because `NG_<name>` was taken: %s"
        % (", ".join("%s.%s -> %s" % (x["script"], x["wanted"], x["used"]) for x in rep["renamed_natives"])
           or "none"))
    add("- events emitted as plain native functions because the compiler rejected the Event: none "
        "(%d events of the native shims stay `Event` and forward to `NG_<Event>`)" % cnt["events"])
    add("- psclib workaround, `T []` read as `T[]` (places per file): %s"
        % (", ".join("%s %d" % kv for kv in sorted(rep["psclib_array_gap_fixes"].items())) or "none"))
    add("- parsed source vs upstream pex (parent, properties, members per state, signatures): %d scripts differ"
        % len(rep["pex_mismatch"]))
    for n in rep["notes"]:
        add("- note: " + n)
    add("")
    add("## Compile")
    add("")
    log_path = os.path.join(shims, "compile.log")
    try:
        with open(log_path, encoding="utf-8") as f:
            log = f.read()
    except OSError:
        log = ""
    sections = []
    for block in log.split("==== ")[1:]:
        title = block.split("\n", 1)[0].strip()
        cmd = re.search(r"^command: (.*)$", block, re.M)
        summary = re.search(r"Batch compile of \d+ files finished\. \d+ succeeded, \d+ failed\.", block)
        sections.append((title, cmd.group(1) if cmd else "", summary.group(0) if summary else "no summary"))
    retries = [s for s in sections if s[0].startswith("pass 2 retry")]
    for title, cmd, summary in sections:
        if title.startswith("pass 2 retry"):
            continue
        add("- %s: `%s`" % (title, summary))
    if retries:
        add("- %d single-script retries in pass 2 (see compile.log)" % len(retries))
    final = [s for s in sections if s[0].startswith("final batch")]
    if final:
        add("")
        add("Final commands (cwd = an empty temp folder). Native shims import the shim sources and the vanilla /")
        add("SKSE sources only; the passthrough batch may additionally import the passthrough-only folders at the")
        add("end of its list (PapyrusUtil SE, a hard requirement of the mod). The compiled folders are copies of")
        add("the files in shims/src.")
        add("")
        add("```")
        for title, cmd, summary in final:
            add("# " + title)
            add(cmd)
        add("```")
    add("")
    add("Pex headers scrubbed with `%s` (source path -> bare file name; user and machine -> `%s`)."
        % (B.DEFAULT_SCRUBBER, B.NEUTRAL_NAME.decode("ascii")))
    add("")
    add("## Check results")
    add("")
    add("| # | check | result | numbers |")
    add("|---|---|---|---|")
    for c in checks:
        add("| %d | %s | %s | %s |" % (c.num, c.title, "FAIL" if c.fails else "PASS",
                                      "; ".join("%s: %d" % kv for kv in c.stats.items())))
    add("")
    for c in checks:
        if c.fails:
            add("Failures of check %d:" % c.num)
            add("")
            for m in c.fails[:200]:
                add("- " + m)
            add("")
    add("Warnings (same in upstream, or not decidable from the data):")
    add("")
    any_warn = False
    for c in checks:
        for m in c.warns:
            add("- (%d) %s" % (c.num, m))
            any_warn = True
    if not any_warn:
        add("None.")
    add("")
    return "\n".join(L)


if __name__ == "__main__":
    sys.exit(main())
