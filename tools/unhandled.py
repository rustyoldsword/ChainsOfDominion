"""List, per script, every native in data\\shim-table.json that has no handler in src\\ (no Shim::On / Shim::Quiet).

Usage: python -I tools\\unhandled.py [Script ...] [--names] [--json out.json]
  no script names = every script; --names prints the function names (else only the counts); --json writes the
  full list. The registration patterns are tools\\check_handlers.py's (handler_sites); a registration through a
  computed name that no pattern recognises is resolved by the fallback below and listed as "dynamic" so it can be
  checked by eye. Quiet natives (handled another way on purpose) count as handled.
"""
import json
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import check_handlers as ch  # noqa: E402


def dynamic_sites(t, natives_by_script):
    """Shim::On("Script", <expression>) with a computed name. A std::format("Get{}Modifier", ...) name is expanded
    with the string literals around it (counted as handled); for any other expression the literals of the 2500
    characters before the call that name a native of that script are only candidates: listed, never counted."""
    out = []
    for m in re.finditer(r'Shim::(?:On|Quiet)\(\s*"([^"]+)"\s*,\s*(?![\s"])([^,]+),', t):
        script, expr = m.group(1), m.group(2).strip()
        if expr == "a_fn":
            continue
        known = natives_by_script.get(script.lower(), set())
        window = t[max(0, m.start() - 2500):m.start() + 300]
        prefixes = [p for p in ("get:", "set:") if '"' + p + '"' in window] or [""]
        for lit in re.findall(r'"([A-Za-z_][\w:]*)"', window):
            for p in prefixes + [""]:
                key = (p + lit).lower()
                if key in known:
                    out.append((script, key, expr, False))
        # std::format("Get{}Modifier", ...) style names: expand {} with the literals of the window
        for fmt in re.findall(r'std::format\("([^"]*\{\}[^"]*)"', expr):
            for lit in re.findall(r'"([A-Za-z_]\w*)"', window):
                key = fmt.replace("{}", lit).lower()
                if key in known:
                    out.append((script, key, expr, True))
    return out


def main(argv):
    want = [a.lower() for a in argv if not a.startswith("--")]
    names = "--names" in argv
    out_json = argv[argv.index("--json") + 1] if "--json" in argv else None
    if out_json:
        want = [w for w in want if w != out_json.lower()]
    table = ch.load_table()
    natives_by_script = {}
    for s in table["scripts"]:
        natives_by_script[s["name"].lower()] = {ch.native_key(f) for f in s["functions"]}
    handled = set()
    sources = ch.load_sources()
    for path, t in sources.items():
        for script, fn, _quiet in ch.handler_sites(t):
            handled.update(ch.expand(table, script, fn))
    dynamic = set()
    for path, t in sources.items():
        for script, key, expr, sure in dynamic_sites(t, natives_by_script):
            if (script.lower(), key) not in handled:
                dynamic.add((script.lower(), key, path, expr, sure))
    handled.update((s, k) for s, k, _p, _e, sure in dynamic if sure)

    report = {}
    total = left = 0
    for s in table["scripts"]:
        if want and s["name"].lower() not in want:
            continue
        miss = []
        for f in s["functions"]:
            key = ch.native_key(f)
            if (s["name"].lower(), key) not in handled:
                miss.append({"name": f["source"], "kind": f.get("kind", "function"), "native": f["name"]})
        report[s["name"]] = {"functions": len(s["functions"]), "unhandled": miss}
        total += len(s["functions"])
        left += len(miss)
        print("%-24s %5d natives, %5d unhandled" % (s["name"], len(s["functions"]), len(miss)))
        if names:
            for m in miss:
                print("    %s%s" % ({"getter": "get:", "setter": "set:"}.get(m["kind"], ""), m["name"]))
    print("total: %d natives, %d unhandled" % (total, left))
    if dynamic:
        print("computed names (check by eye; 'counted' = taken as handled, 'candidate' = still listed unhandled):")
        for script, key, path, expr, sure in sorted(dynamic):
            print("    %s %s.%s  <- %s: %s" % ("counted  " if sure else "candidate", script, key, path, expr))
    if out_json:
        with open(out_json, "w", encoding="utf-8") as fh:
            json.dump(report, fh, indent=1)


if __name__ == "__main__":
    main(sys.argv[1:])
