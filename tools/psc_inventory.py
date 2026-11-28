"""Phase-0 inventory of the upstream Papyrus sources -> port-map.json (+ inventory/psc-*.json).

Usage: python -I psc_inventory.py <upstream mod folder> <project folder> <upstream version>

port-map.json is the porting ledger (spec section 8.2): one entry per function/event of every
upstream script with a body hash and a status. Rerunning keeps status / cpp / note of entries
whose hash did not change and marks changed ones "changed" in the report, so it is safe to rerun.
"""
import json
import os
import sys
from collections import Counter, defaultdict

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import psclib  # noqa: E402

BASE_KIND = {
    "topicinfo": "dialogue-fragment", "scene": "scene-fragment", "package": "package-fragment",
    "perk": "perk-fragment", "activemagiceffect": "magic-effect", "referencealias": "alias",
    "locationalias": "alias", "quest": "quest", "ski_configbase": "mcm", "ski_widgetbase": "widget",
    "objectreference": "object", "actor": "object", "book": "object", "form": "object",
}


def main():
    upstream, project, version = sys.argv[1], sys.argv[2], sys.argv[3]
    src = os.path.join(upstream, "Scripts", "Source")
    pex_dir = os.path.join(upstream, "Scripts")
    inv = os.path.join(project, "inventory")
    os.makedirs(inv, exist_ok=True)

    pex = {os.path.splitext(f)[0].lower() for f in os.listdir(pex_dir) if f.lower().endswith(".pex")}
    scripts = {}
    for f in sorted(os.listdir(src)):
        if not f.lower().endswith(".psc"):
            continue
        info = psclib.parse_psc(os.path.join(src, f))
        info["file"] = f
        if not info["scriptname"]:
            info["scriptname"] = os.path.splitext(f)[0]
        scripts[info["scriptname"].lower()] = info
    psc_names = set(scripts)
    pex_without_source = sorted(pex - psc_names)

    # where each script is attached in the plugins (VMAD)
    attached = defaultdict(Counter)
    vmad_path = os.path.join(inv, "esm-vmad.json")
    if os.path.isfile(vmad_path):
        with open(vmad_path, encoding="utf-8") as fh:
            for item in json.load(fh):
                sig = item["record"]["sig"]
                for s in item["vmad"]["scripts"]:
                    attached[s["name"].lower()][sig] += 1
                for a in item["vmad"]["aliases"]:
                    for s in a["scripts"]:
                        attached[s["name"].lower()]["QUST alias"] += 1

    def extends_chain(name):
        chain = []
        seen = set()
        cur = name
        while cur and cur.lower() not in seen:
            seen.add(cur.lower())
            s = scripts.get(cur.lower())
            if s is None:
                chain.append(cur)
                break
            if cur.lower() != name:
                chain.append(cur)
            cur = s["extends"]
        return chain

    def kind_of(info):
        low = info["scriptname"].lower()
        if low not in pex:
            return "foreign-stub"
        chain = [c.lower() for c in extends_chain(low)]
        base = None
        for c in chain:
            if c in BASE_KIND:
                base = BASE_KIND[c]
                break
        if base == "quest":
            return "quest-fragment" if (low.startswith("qf_") or "hidden" in info["flags"] and any(
                f["name"].lower().startswith("fragment_") for f in info["functions"])) else "quest"
        if base is None:
            return "library" if not info["extends"] else "other(%s)" % info["extends"]
        return base

    # who mentions which script as a type (property / variable / parameter / cast is approximated
    # by the property and variable types, which is what binds scripts together)
    referenced_by = defaultdict(set)
    for low, info in scripts.items():
        types = {p["type"].rstrip("[]").lower() for p in info["properties"]}
        types |= {v["type"].rstrip("[]").lower() for v in info["variables"]}
        for fn in info["functions"]:
            types |= {p["type"].rstrip("[]").lower() for p in fn["params"]}
            for c in fn["callees"]:
                head = c.split(".")[0].lower()
                if head in psc_names:
                    types.add(head)
        for t in types:
            if t in psc_names and t != low:
                referenced_by[t].add(info["scriptname"])

    old = {}
    pm_path = os.path.join(project, "port-map.json")
    if os.path.isfile(pm_path):
        with open(pm_path, encoding="utf-8") as fh:
            old = json.load(fh).get("scripts", {})

    out_scripts = {}
    calls = {}
    kinds = Counter()
    fn_total = 0
    line_by_kind = Counter()
    changed = []
    for low in sorted(scripts):
        info = scripts[low]
        kind = kind_of(info)
        kinds[kind] += 1
        line_by_kind[kind] += info["lines"]
        fns = {}
        for fn in info["functions"]:
            key = fn["name"]
            if fn["property"]:
                key = "%s.%s" % (fn["property"], fn["name"])
            if fn["state"]:
                key = "%s@%s" % (key, fn["state"])
            sig = "%s %s(%s)%s" % (fn["returns"] or ("event" if fn["kind"] == "event" else "void"), fn["name"],
                                   ", ".join("%s %s%s" % (p["type"], p["name"],
                                                         (" = " + p["default"]) if p["default"] else "")
                                             for p in fn["params"]),
                                   (" " + " ".join(fn["flags"])) if fn["flags"] else "")
            entry = {"kind": fn["kind"], "sig": sig, "line": fn["line"],
                     "lines": fn["end"] - fn["line"] + 1, "hash": fn["hash"],
                     "status": "todo", "cpp": None, "note": None}
            prev = old.get(info["scriptname"], {}).get("functions", {}).get(key)
            if prev:
                if prev.get("hash") == entry["hash"]:
                    for k in ("status", "cpp", "note"):
                        entry[k] = prev.get(k, entry[k])
                else:
                    changed.append("%s.%s" % (info["scriptname"], key))
                    entry["note"] = "upstream body changed (was %s, status %s)" % (prev.get("hash"), prev.get("status"))
            fns[key] = entry
            calls["%s.%s" % (info["scriptname"], key)] = fn["callees"]
            fn_total += 1
        out_scripts[info["scriptname"]] = {
            "file": info["file"], "kind": kind, "extends": info["extends"], "flags": info["flags"],
            "lines": info["lines"], "has_pex": low in pex,
            "attached": dict(attached.get(low, {})),
            "referenced_by": sorted(referenced_by.get(low, [])),
            "properties": len(info["properties"]),
            "conditional_properties": [p["name"] for p in info["properties"] if "conditional" in p["flags"]]
            + [v["name"] for v in info["variables"] if v["conditional"]],
            "functions": fns,
        }

    port_map = {
        "_about": "Diary of Mine NG porting ledger. status: todo | ported | shim-only | dropped. "
                  "Generated by tools/psc_inventory.py; edit only status / cpp / note.",
        "upstream_version": version,
        "totals": {"scripts": len(out_scripts), "functions": fn_total, "by_kind": dict(kinds),
                   "lines_by_kind": dict(line_by_kind), "pex_without_source": pex_without_source},
        "scripts": out_scripts,
    }
    with open(pm_path, "w", encoding="utf-8", newline="\n") as fh:
        json.dump(port_map, fh, ensure_ascii=False, indent=1)
    with open(os.path.join(inv, "psc-calls.json"), "w", encoding="utf-8", newline="\n") as fh:
        json.dump(calls, fh, ensure_ascii=False, indent=0, sort_keys=True)
    props = {info["scriptname"]: {"extends": info["extends"], "imports": info["imports"],
                                  "properties": info["properties"], "variables": info["variables"]}
             for info in scripts.values()}
    with open(os.path.join(inv, "psc-properties.json"), "w", encoding="utf-8", newline="\n") as fh:
        json.dump(props, fh, ensure_ascii=False, indent=0, sort_keys=True)

    print("scripts", len(out_scripts), "functions", fn_total)
    print("by kind:", dict(kinds))
    print("lines by kind:", dict(line_by_kind))
    print("pex without source:", pex_without_source)
    print("changed since last run:", len(changed))


if __name__ == "__main__":
    main()
