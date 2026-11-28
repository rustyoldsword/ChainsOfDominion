"""Phase-0 dump of the upstream DoM plugins: forms, conditions, VMAD bindings, dialogue lines.

Usage: python -I esm_dump.py <upstream mod folder> <game Data folder> <out folder>
Writes <out>/esm-forms.json, esm-conditions.json, esm-vmad.json, esm-dialogue.json, esm-summary.json.
Read-only on the inputs; rerunning overwrites the outputs with the same content.
"""
import json
import os
import struct
import sys
from collections import Counter

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import esmlib  # noqa: E402

PLUGINS = ["DiaryOfMine.esm", "DOMFarmhands.esp", "DOMSBC.esp", "paradise_halls_farengars_study.esp"]


def find_master(name, upstream, data_dir, extra_dirs):
    for d in [upstream, data_dir] + extra_dirs:
        p = os.path.join(d, name)
        if os.path.isfile(p):
            return p
    return None


def load_names(path, cache):
    """EditorIDs of a master: {local formid (24 bit): (sig, edid)}."""
    if path in cache:
        return cache[path]
    names = {}
    for rec in esmlib.iter_records(path, skip_top=esmlib.SKIP_TOP_GROUPS_FOR_NAMES):
        if rec.sig in (b"TES4", b"INFO"):
            continue
        try:
            ed = rec.edid()
        except Exception:  # noqa: BLE001
            ed = None
        if ed:
            names[rec.formid & 0xFFFFFF] = (rec.sig.decode("latin1"), ed)
    cache[path] = names
    return names


def main():
    upstream, data_dir, out = sys.argv[1], sys.argv[2], sys.argv[3]
    extra = sys.argv[4:]
    os.makedirs(out, exist_ok=True)
    name_cache = {}
    forms = {}
    conditions = []
    vmad = []
    dialogue = []
    summary = {}

    for plugin in PLUGINS:
        path = os.path.join(upstream, plugin)
        if not os.path.isfile(path):
            continue  # older / newer upstream versions ship a different set of small plugins
        masters, flags = esmlib.read_header(path)
        own_index = len(masters)
        master_names = []
        missing = []
        for m in masters:
            mp = find_master(m, upstream, data_dir, extra)
            if mp is None:
                missing.append(m)
                master_names.append({})
            else:
                master_names.append(load_names(mp, name_cache))

        own = {}
        recs = list(esmlib.iter_records(path))
        for rec in recs:
            if rec.sig == b"TES4":
                continue
            ed = None
            try:
                ed = rec.edid()
            except Exception:  # noqa: BLE001
                pass
            own[rec.formid & 0xFFFFFF] = (rec.sig.decode("latin1"), ed)

        def resolve(fid):
            if fid == 0:
                return None
            idx = fid >> 24
            local = fid & 0xFFFFFF
            if idx >= own_index:
                sig, ed = own.get(local, ("?", None))
                return {"plugin": plugin, "id": "%06X" % local, "sig": sig, "edid": ed}
            sig, ed = master_names[idx].get(local, ("?", None))
            return {"plugin": masters[idx], "id": "%06X" % local, "sig": sig, "edid": ed}

        counts = Counter()
        for rec in recs:
            if rec.sig == b"TES4":
                continue
            sig = rec.sig.decode("latin1")
            counts[sig] += 1
            me = resolve(rec.formid)
            me["sig"] = sig  # an override of a master record: the master name table may not hold it
            if me["edid"] is None:
                try:
                    me["edid"] = rec.edid()
                except Exception:  # noqa: BLE001
                    pass
            key = "%s|%s" % (me["plugin"], me["id"])
            is_override = (rec.formid >> 24) < own_index
            if is_override:
                key = key + "|override:" + plugin
            forms[key] = {"sig": sig, "edid": me["edid"], "override_in": plugin if is_override else None}

            parent_dial = None
            for gtype, label in rec.group_stack:
                if gtype == 7:
                    parent_dial = resolve(struct.unpack("<I", label)[0])

            conds = []
            texts = []
            vm = None
            extra_fields = {}
            for c in esmlib.record_conditions(rec):
                c["p1_form"] = resolve(c["p1"]) if c["p1"] > 0xFF else None
                c["p2_form"] = resolve(c["p2"]) if c["p2"] > 0xFF else None
                c["ref_form"] = resolve(c["ref"]) if c["ref"] else None
                if c["use_global"]:
                    c["value_form"] = resolve(c["value"])
                c["run_on"] = esmlib.RUN_ON.get(c["run_on"], str(c["run_on"]))
                conds.append(c)
            for ssig, data in rec.subrecords():
                if ssig == b"VMAD":
                    vm = esmlib.parse_vmad(data, rec.sig)
                elif ssig == b"NAM1" and rec.sig == b"INFO":
                    texts.append(esmlib.zstr(data))
                elif ssig == b"FULL" and rec.sig == b"DIAL":
                    extra_fields["full"] = esmlib.zstr(data)
                elif ssig == b"RNAM" and rec.sig == b"INFO":
                    extra_fields["prompt"] = esmlib.zstr(data)
                elif ssig == b"QNAM" and rec.sig == b"DIAL":
                    extra_fields["quest"] = resolve(struct.unpack("<I", data[:4])[0])
                elif ssig == b"SNAM" and rec.sig == b"DIAL":
                    extra_fields["subtype"] = data[:4].decode("latin1")
                elif ssig == b"FLTV" and rec.sig == b"GLOB":
                    extra_fields["value"] = round(struct.unpack("<f", data[:4])[0], 4)
                elif ssig == b"DNAM" and rec.sig == b"QUST":
                    qf = struct.unpack_from("<H", data, 0)[0]
                    extra_fields["quest_flags"] = qf
                    extra_fields["start_game_enabled"] = bool(qf & 0x0001)
            if conds:
                conditions.append({"record": me, "parent_dial": parent_dial, "conditions": conds})
            if vm is not None:
                def fix(scripts):
                    for s in scripts:
                        for p in s["props"]:
                            v = p["value"]
                            if isinstance(v, dict):
                                v["form"] = resolve(v["form"])
                            elif isinstance(v, list):
                                for e in v:
                                    if isinstance(e, dict):
                                        e["form"] = resolve(e["form"])
                fix(vm["scripts"])
                for a in vm["aliases"]:
                    fix(a["scripts"])
                vmad.append({"record": me, "vmad": vm})
            if rec.sig in (b"INFO", b"DIAL"):
                d = {"record": me, "parent_dial": parent_dial, "responses": texts}
                d.update(extra_fields)
                dialogue.append(d)
            elif extra_fields:
                forms[key].update(extra_fields)

        summary[plugin] = {"masters": masters, "missing_masters": missing, "flags": flags,
                           "records": dict(sorted(counts.items(), key=lambda kv: -kv[1]))}

    def dump(name, obj):
        with open(os.path.join(out, name), "w", encoding="utf-8", newline="\n") as f:
            json.dump(obj, f, ensure_ascii=False, indent=1, sort_keys=True)

    dump("esm-forms.json", forms)
    dump("esm-conditions.json", conditions)
    dump("esm-vmad.json", vmad)
    dump("esm-dialogue.json", dialogue)
    dump("esm-summary.json", summary)
    vm_err = [v["record"] for v in vmad if v["vmad"]["error"]]
    print(json.dumps(summary, indent=1))
    print("records with conditions:", len(conditions), "vmad:", len(vmad), "vmad parse errors:", len(vm_err))
    for e in vm_err[:10]:
        print("  vmad error in", e)


if __name__ == "__main__":
    main()
