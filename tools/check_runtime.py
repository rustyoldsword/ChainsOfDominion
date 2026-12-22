"""Static checks for the runtime bugs a code-to-code comparison with Diary of Mine cannot see. Exit code 1 on any hit.
Each check is a class of bug the owner met in game on 19.12:

1. calls  - a native -> Papyrus call into a DoM script passes a different number of arguments than the DoM function
            has. The VM does not fill default values for calls from native code: the call fails with "Expected 7, got
            6" and nothing happens (panel "sex", "follow", notifications).
            Checked: Name("Func", { ... }), Name("Script", "Func", { ... }) and Vm::CallMethod(obj, "Script", "Func",
            cb, args...). Only DoM scripts are known: calls into SexLab, vanilla or other mods are not checked.
2. oar    - a DiaryOfMine.esm faction read by an Open Animation Replacer config under mods\\ is not mirrored onto the
            actor (data\\forms.json projected_factions): OAR tests the actor's real factions, so that animation set
            never plays (walk on all fours). gen_forms.py adds them; this catches a forms.json older than a new OAR mod.
3. clips  - an equip / unequip clip shipped in our OAR folders has no weaponDraw / weaponSheathe annotation: the
            engine never counts the weapon as drawn or put away (the slap tool: back to combat stance after R, P+
            timing out on "Player weapon sheathing").

Usage: python -I tools\\check_runtime.py [--src DIR] [--forms FILE] [--mod DIR] [--only calls|oar|clips]
The options point a check at other inputs (used to prove a check catches an old bug)."""
import argparse
import json
import os
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
PROJECT = os.path.dirname(HERE)
ROOT = os.path.abspath(os.path.join(PROJECT, "..", ".."))
if HERE not in sys.path:
    sys.path.insert(0, HERE)
import gen_shims as G  # noqa: E402

DOM_SCRIPTS = os.path.join(ROOT, "mods", "PAH Diary Of Mine", "Scripts")
MODS = os.path.join(ROOT, "mods")
HKXC = os.path.join(ROOT, "work", "tools", "serde-hkx", "hkxc.exe")
DECL = re.compile(r'^\s*(?:\w+(?:\[\])?\s+)?Function\s+(\w+)\s*\((.*?)\)', re.I | re.M)
SOURCE_EXT = (".cpp", ".h", ".inl")


# ---- 1. argument counts ----------------------------------------------------------------------------------------------
def dom_functions():
    """{lower function: [(script, params, required)]} and {(lower script, lower function): params} from DoM's .psc."""
    psc_dir = G.source_dir_for(DOM_SCRIPTS)
    by_name, by_script = {}, {}
    for f in os.listdir(psc_dir):
        if not f.lower().endswith(".psc"):
            continue
        with open(os.path.join(psc_dir, f), encoding="utf-8", errors="replace") as fh:
            text = fh.read()
        script = f[:-4]
        for m in DECL.finditer(text):
            params = [p.strip() for p in m.group(2).split(",") if p.strip()]
            required = [p for p in params if "=" not in p]
            by_name.setdefault(m.group(1).lower(), []).append((script, len(params), len(required)))
            by_script[(script.lower(), m.group(1).lower())] = len(params)
    return psc_dir, by_name, by_script


def split_top(s):
    """top-level comma split"""
    depth, cur, out = 0, "", []
    for ch in s:
        if ch in "({[":
            depth += 1
        elif ch in ")}]":
            depth -= 1
        if ch == "," and depth == 0:
            out.append(cur.strip())
            cur = ""
        else:
            cur += ch
    if cur.strip():
        out.append(cur.strip())
    return out


def call_args(text, start):
    """top-level arguments of the call whose '(' is at start"""
    depth = 0
    for i in range(start, len(text)):
        ch = text[i]
        if ch in "({[":
            depth += 1
        elif ch in ")}]":
            depth -= 1
            if depth == 0:
                return split_top(text[start + 1:i])
    return []


BRACE_CALL = re.compile(r'\b(\w+)\(\s*(?:"(\w+)"\s*,\s*)?"(\w+)"\s*,\s*\{([^{}]*(?:\{[^{}]*\}[^{}]*)*)\}')


def check_calls(src_dir):
    psc_dir, by_name, by_script = dom_functions()
    hits = []
    for base, _dirs, files in os.walk(src_dir):
        for f in files:
            if not f.endswith(SOURCE_EXT):
                continue
            path = os.path.join(base, f)
            with open(path, encoding="utf-8", errors="replace") as fh:
                text = fh.read()
            where = lambda pos: "%s:%d" % (os.path.relpath(path, src_dir), text.count("\n", 0, pos) + 1)  # noqa: E731
            for m in BRACE_CALL.finditer(text):
                cands = by_name.get(m.group(3).lower())
                if not cands:
                    continue
                n = len(split_top(m.group(4)))
                if m.group(2):
                    cands = [c for c in cands if c[0].lower() == m.group(2).lower()] or cands
                if any(c[1] == n for c in cands):
                    continue
                hits.append("%s %s(%s\"%s\") passes %d, DoM: %s" % (
                    where(m.start()), m.group(1), ('"%s", ' % m.group(2)) if m.group(2) else "", m.group(3), n,
                    ", ".join("%s %d (required %d)" % c for c in cands)))
            for m in re.finditer(r'Vm::CallMethod\s*\(', text):
                a = call_args(text, m.end() - 1)
                if len(a) < 4:
                    continue
                key = (a[1].strip('"').lower(), a[2].strip('"').lower())
                if key in by_script and len(a) - 4 != by_script[key]:
                    hits.append("%s Vm::CallMethod %s.%s passes %d, DoM has %d" % (
                        where(m.start()), a[1].strip('"'), a[2].strip('"'), len(a) - 4, by_script[key]))
    return "native -> DoM script calls with a wrong argument count (DoM sources: %s)" % psc_dir, hits


# ---- 2. OAR factions -------------------------------------------------------------------------------------------------
# a faction argument of an OAR condition (IsInFaction, FactionRank...): "Faction": { "pluginName": ..., "formID": ... }
OAR_REF = re.compile(r'"Faction"\s*:\s*\{[^{}]*?"pluginName"\s*:\s*"DiaryOfMine\.esm"\s*,\s*"formID"\s*:\s*"([0-9A-Fa-f]+)"|'
                     r'"Faction"\s*:\s*\{[^{}]*?"formID"\s*:\s*"([0-9A-Fa-f]+)"\s*,\s*"pluginName"\s*:\s*"DiaryOfMine\.esm"', re.I)


def check_oar(forms_path):
    with open(forms_path, encoding="utf-8") as fh:
        forms = json.load(fh)
    projected = set(forms.get("projected_factions", []))
    edids = {int(v, 16): k for k, v in forms.get("forms", {}).get("DiaryOfMine.esm", {}).items()}
    hits, read = [], 0
    for base, _dirs, files in os.walk(MODS):
        if "openanimationreplacer" not in base.lower():
            continue
        for name in files:
            if name.lower() not in ("config.json", "user.json"):
                continue
            path = os.path.join(base, name)
            try:
                with open(path, encoding="utf-8-sig") as fh:
                    text = fh.read()
            except OSError:
                continue
            for m in OAR_REF.finditer(text):
                read += 1
                fid = int(m.group(1) or m.group(2), 16)
                edid = edids.get(fid)
                if edid is None:
                    hits.append("%s reads DiaryOfMine.esm faction %06X, which forms.json does not know" % (os.path.relpath(path, MODS), fid))
                elif edid not in projected:
                    hits.append("%s reads %s, not in projected_factions - run tools\\gen_forms.py" % (os.path.relpath(path, MODS), edid))
    return "DiaryOfMine.esm factions read by OAR configs but not mirrored onto actors (%d references)" % read, sorted(set(hits))


# ---- 3. weapon annotations -------------------------------------------------------------------------------------------
NEED = (("unequip", "weaponSheathe"), ("equip", "weaponDraw"))


def check_clips(mod_dir):
    hits, seen = [], 0
    for base, _dirs, files in os.walk(mod_dir):
        if "openanimationreplacer" not in base.lower():
            continue
        for name in files:
            low = name.lower()
            if not low.endswith(".hkx"):
                continue
            stem = low[:-4]
            need = next((ev for kind, ev in NEED if stem.endswith("_" + kind)), None)
            if need is None:
                continue
            seen += 1
            path = os.path.join(base, name)
            with tempfile.TemporaryDirectory() as tmp:
                xml = os.path.join(tmp, "a.xml")
                r = subprocess.run([HKXC, "convert", "-i", path, "-o", xml, "-v", "xml"], capture_output=True, text=True)
                if r.returncode != 0 or not os.path.isfile(xml):
                    hits.append("%s: hkxc could not read it (%s)" % (os.path.relpath(path, mod_dir), (r.stderr or r.stdout).strip()[:200]))
                    continue
                with open(xml, encoding="utf-8") as fh:
                    text = fh.read()
            events = set(re.findall(r'<hkparam name="text">([^<]+)<', text))
            if need not in events:
                hits.append("%s: no %s annotation (has: %s)" % (os.path.relpath(path, mod_dir), need, ", ".join(sorted(events)) or "none"))
    return "equip / unequip clips in our OAR folders without the weapon annotation (%d clips)" % seen, hits


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--src", default=os.path.join(PROJECT, "src"))
    ap.add_argument("--forms", default=os.path.join(PROJECT, "data", "forms.json"))
    ap.add_argument("--mod", default=os.path.join(MODS, "Chains of Dominion"))
    ap.add_argument("--only", choices=("calls", "oar", "clips"))
    a = ap.parse_args(argv)
    runs = [("calls", lambda: check_calls(a.src)), ("oar", lambda: check_oar(a.forms)), ("clips", lambda: check_clips(a.mod))]
    failed = 0
    for key, run in runs:
        if a.only and a.only != key:
            continue
        title, hits = run()
        print("%-5s %s: %s" % (key, title, "OK" if not hits else "%d FAIL" % len(hits)))
        for h in hits:
            print("      " + h)
        failed += len(hits)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
