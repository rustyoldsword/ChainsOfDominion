"""Generate data/forms.json: the only place where FormIDs of the upstream plugins live.

Usage: python -I gen_forms.py <project folder> <upstream version>
Reads inventory/esm-forms.json, esm-vmad.json, esm-conditions.json (tools/esm_dump.py).

forms    : plugin -> EditorID -> local FormID (hex, 6 digits). Own records of the four upstream plugins plus every
           master form the upstream scripts or conditions refer to.
bindings : script -> property -> value, as the plugin's VMAD sets it, when every record the script is attached to
           agrees. An object is ["Plugin", "FORMID"] (+ alias index when it is a quest alias), an array is a list.
varying  : script -> properties whose value differs between the records the script is attached to (per-line
           dialogue fragments, per-alias indices) - those must be read from the live script object instead.
"""
import json
import os
import re
import sys


def main():
    project, version = sys.argv[1], sys.argv[2]
    inv = os.path.join(project, "inventory")
    with open(os.path.join(inv, "esm-forms.json"), encoding="utf-8") as fh:
        all_forms = json.load(fh)
    with open(os.path.join(inv, "esm-vmad.json"), encoding="utf-8") as fh:
        vmad = json.load(fh)
    with open(os.path.join(inv, "esm-conditions.json"), encoding="utf-8") as fh:
        conds = json.load(fh)

    forms = {}

    def add(plugin, fid, edid):
        if edid:
            forms.setdefault(plugin, {})[edid] = fid

    for key, v in all_forms.items():
        if "|override:" in key:
            continue
        plugin, fid = key.split("|")[:2]
        add(plugin, fid, v.get("edid"))

    def add_ref(f):
        if isinstance(f, dict) and f.get("edid"):
            add(f["plugin"], f["id"], f["edid"])

    for rec in conds:
        for c in rec["conditions"]:
            for k in ("p1_form", "p2_form", "ref_form", "value_form"):
                add_ref(c.get(k))

    def norm(v):
        if isinstance(v, dict):
            f = v.get("form")
            if not f:
                return None
            add_ref(f)
            out = [f["plugin"], f["id"]]
            if v.get("alias", -1) >= 0:
                out.append(v["alias"])
            return out
        if isinstance(v, list):
            return {"list": [norm(x) for x in v]}
        return v

    seen = {}      # script -> prop -> list of normalized values (one per attachment)
    attach = {}    # script -> number of attachments

    def take(scripts):
        for s in scripts:
            name = s["name"]
            attach[name] = attach.get(name, 0) + 1
            d = seen.setdefault(name, {})
            for p in s["props"]:
                d.setdefault(p["name"], []).append(norm(p["value"]))

    for item in vmad:
        take(item["vmad"]["scripts"])
        for a in item["vmad"]["aliases"]:
            take(a["scripts"])

    bindings = {}
    varying = {}
    for script in sorted(seen):
        for prop in sorted(seen[script]):
            values = seen[script][prop]
            first = json.dumps(values[0], sort_keys=True)
            same = all(json.dumps(v, sort_keys=True) == first for v in values) and len(values) == attach[script]
            if same:
                bindings.setdefault(script, {})[prop] = values[0]
            else:
                varying.setdefault(script, []).append(prop)

    # factions the ENGINE reads (dialogue, package, perk and effect conditions): the registry must mirror these into
    # the game; every other DoM faction is plain number storage and stays in the registry only
    projected = set()
    for rec in conds:
        for c in rec["conditions"]:
            f = c.get("p1_form")
            if f and f.get("sig") == "FACT" and f.get("edid"):
                projected.add(f["edid"])
    # read by our own Open Animation Replacer conditions (tools/port_modesty.py: a slave whose arms a device binds
    # does not cover herself); the other factions those conditions read are already in the set above
    projected.add("DOMHasArmsDevice")
    # ...and every DiaryOfMine.esm faction any OAR config under mods\ reads (DoM's own sets - Walk On Four, Bound Hands -,
    # the DD to OAR user.json overrides, ours): OAR tests the actor's real factions. The 0.1.0 port counted only the
    # plugin's conditions, so DoM's crawl never played - DOMIsWalkingOnFour stayed in the registry (owner 19.12)
    dom_factions = {int(key.split("|")[1], 16): v.get("edid") for key, v in all_forms.items()
                    if key.startswith("DiaryOfMine.esm|") and "|override:" not in key and v.get("sig") == "FACT" and v.get("edid")}
    mods_dir = os.path.normpath(os.path.join(project, "..", "..", "mods"))
    oar_ref = re.compile(r'"pluginName"\s*:\s*"DiaryOfMine\.esm"\s*,\s*"formID"\s*:\s*"([0-9A-Fa-f]+)"|'
                         r'"formID"\s*:\s*"([0-9A-Fa-f]+)"\s*,\s*"pluginName"\s*:\s*"DiaryOfMine\.esm"', re.I)
    oar_added = set()
    for root, _dirs, files in os.walk(mods_dir):
        if "openanimationreplacer" not in root.lower():
            continue
        for name in files:
            if name.lower() not in ("config.json", "user.json"):
                continue
            try:
                with open(os.path.join(root, name), encoding="utf-8-sig") as fh:
                    text = fh.read()
            except OSError:
                continue
            for m in oar_ref.finditer(text):
                edid = dom_factions.get(int(m.group(1) or m.group(2), 16))
                if edid and edid not in projected:
                    oar_added.add(edid)
    projected |= oar_added
    if oar_added:
        print("factions read by OAR configs, mirrored too:", ", ".join(sorted(oar_added)))

    # where a script lives when it sits on exactly one quest (the object native code dispatches Papyrus calls to)
    homes = {}
    seen_home = {}
    for item in vmad:
        if item["record"]["sig"] != "QUST":
            continue
        for s in item["vmad"]["scripts"]:
            seen_home.setdefault(s["name"], []).append([item["record"]["plugin"], item["record"]["id"]])
        add_ref(item["record"])
    for name, where in seen_home.items():
        if len(where) == 1:
            homes[name] = where[0]

    # quest aliases that carry scripts: quest -> [alias ids] per alias script (the slave / slaver slots)
    alias_slots = {}
    for item in vmad:
        if item["record"]["sig"] != "QUST":
            continue
        for a in item["vmad"]["aliases"]:
            for s in a["scripts"]:
                key = s["name"]
                alias_slots.setdefault(key, {}).setdefault(item["record"]["plugin"] + "|" + item["record"]["id"], []).append(a["alias"])

    out = {"upstream": version, "forms": {p: dict(sorted(d.items())) for p, d in sorted(forms.items())},
           "bindings": bindings, "varying": varying, "projected_factions": sorted(projected),
           "homes": homes, "alias_slots": alias_slots}
    os.makedirs(os.path.join(project, "data"), exist_ok=True)
    path = os.path.join(project, "data", "forms.json")
    with open(path, "w", encoding="utf-8", newline="\n") as fh:
        json.dump(out, fh, ensure_ascii=False, indent=0, sort_keys=True)
    print("forms:", {p: len(d) for p, d in forms.items()})
    print("scripts with bindings:", len(bindings), "properties:", sum(len(v) for v in bindings.values()),
          "varying:", sum(len(v) for v in varying.values()), "size:", os.path.getsize(path))


if __name__ == "__main__":
    main()
