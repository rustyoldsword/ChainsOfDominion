"""Static check: every Shim::On / Shim::Quiet in src\\ names a native that exists in data\\shim-table.json,
and every form name / setting key used as a string literal exists in the generated tables.

Usage: python -I tools\\check_handlers.py      (exit code 1 on any miss or on a native handled twice)
A miss means native code that can never run (a renamed upstream function, a typo) - found here instead of in game.
A native handled twice means the later Shim::On silently replaces the earlier handler (Shim.cpp On() overwrites).
The parsing is shared with tools\\unhandled.py (handler_sites, load_natives, load_sources).
"""
import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

WRAPPER = re.compile(r'const auto (\w+) = \[\]\(std::string_view a_fn, Shim::Handler a_handler\) \{\s*Shim::(On|Quiet)\("([^"]+)", a_fn')


def wrapped_handlers(text):
    """(script, function) of handlers registered through a one-letter wrapper of Shim::On."""
    out = []
    for alias, _kind, script in WRAPPER.findall(text):
        for fn in re.findall(r'(?<![\w.])' + re.escape(alias) + r'\(\s*"([^"]+)"', text):
            out.append((script, fn))
    return out


def handler_sites(t):
    """Every (script, function, quiet) a source text registers, by all the registration patterns the project uses."""
    out = []
    for kind, script, fn in re.findall(r'Shim::(On|Quiet)\(\s*"([^"]+)"\s*,\s*"([^"]+)"', t):
        out.append((script, fn, kind == "Quiet"))
    for script, fn in wrapped_handlers(t):
        out.append((script, fn, False))
    # handlers registered in a loop over names: for (const char* <var> : { ... }) { Shim::On("Script", <var>
    for m in re.finditer(r'for \(const char\* (\w+) : \{([^}]*)\}\) \{\s*Shim::(On|Quiet)\("([^"]+)", (\w+)\b', t):
        var, names, kind, script, arg = m.groups()
        if arg == var:
            for fn in re.findall(r'"([^"]+)"', names):
                out.append((script, fn, kind == "Quiet"))
    wrappers = {alias: script for alias, _kind, script in WRAPPER.findall(t)}
    # the same loop through a one-letter wrapper: for (const char* <var> : { ... }) { W(<var>, ...
    for var, names, alias in re.findall(r'for \(const char\* (\w+) : \{([^}]*)\}\) \{\s*(\w+)\(\1\b', t):
        if alias in wrappers:
            for fn in re.findall(r'"([^"]+)"', names):
                out.append((wrappers[alias], fn, False))
    # a quiet list: const auto Q = [](std::initializer_list<const char*> a_names) { for (const char* n : a_names) {
    # Shim::Quiet("Script", n); } }; ... Q({ "A", "B" });
    for alias, kind, script in re.findall(r'const auto (\w+) = \[\]\(std::initializer_list<const char\*> a_names\) \{\s*for \(const char\* n : a_names\) \{\s*'
                                          r'Shim::(On|Quiet)\("([^"]+)", n\)', t):
        for names in re.findall(r'(?<![\w.:])' + re.escape(alias) + r'\(\{([^}]*)\}\)', t):
            for fn in re.findall(r'"([^"]+)"', names):
                out.append((script, fn, kind == "Quiet"))
    # a loop over pairs / tuples whose first member is the name: for (auto [<var>, ...] : { std::pair{ "A", ... }, ... })
    # { Shim::On("Script", <var> ...  or  { W(<var> ...
    for m in re.finditer(r'for \(auto \[(\w+)[^\]]*\] : \{(.*?)\}\) \{\s*(?:Shim::(On|Quiet)\("([^"]+)", (\w+)\b|(\w+)\((\w+)\b)', t, re.S):
        var, body, kind, script, arg, alias, arg2 = m.groups()
        names = re.findall(r'std::(?:pair|tuple)\{\s*"([^"]+)"', body)
        if script and arg == var:
            out.extend((script, fn, kind == "Quiet") for fn in names)
        elif alias in wrappers and arg2 == var:
            out.extend((wrappers[alias], fn, False) for fn in names)
    # handlers registered from a table of rows: static constexpr Row rows[] = { { "Function", ... }, ... };
    # for (const auto& r : rows) { Shim::On("Script", r.<field> ...) } - or "get:" / "set:" + r.<field> for accessors
    tables = {name: body for name, body in re.findall(r'(?:static )?constexpr \w+ (\w+)\[\] = \{(.*?)\};', t, re.S)}
    wrappers = {alias: script for alias, _kind, script in WRAPPER.findall(t)}
    for row, table, body in re.findall(r'for \(const auto& (\w+) : (\w+)\) \{(?=(.{0,700}))', t, re.S):
        if table not in tables:
            continue
        body = body.split('for (', 1)[0]  # only this loop's body, not the next loop's
        first = re.findall(r'\{\s*"([^"]+)"', tables[table])
        for script in re.findall(r'Shim::On\("([^"]+)",\s*' + re.escape(row) + r'\.\w+\b', body):
            for fn in first:
                out.append((script, fn, False))
        # a computed name: Shim::On("Script", std::string("Prefix") + row.field [+ "Suffix"]), or the same through a
        # one-letter wrapper W(std::string("Prefix") + row.field [+ "Suffix"], ...)
        name_re = r'std::string\("([\w:]*)"\)\s*\+\s*' + re.escape(row) + r'\.\w+(?:\s*\+\s*"(\w*)")?'
        for script, prefix, suffix in re.findall(r'Shim::On\("([^"]+)",\s*' + name_re, body):
            for fn in first:
                out.append((script, prefix + fn + suffix, False))
        for alias, prefix, suffix in re.findall(r'(?<![\w.:])(\w+)\(\s*' + name_re, body):
            if alias in wrappers:
                for fn in first:
                    out.append((wrappers[alias], prefix + fn + suffix, False))
        # Shim::On("Script", std::string(row.field) + "Suffix")
        for script, suffix in re.findall(r'Shim::On\("([^"]+)",\s*std::string\(' + re.escape(row) + r'\.\w+\)\s*\+\s*"(\w*)"', body):
            for fn in first:
                out.append((script, fn + suffix, False))
        # a wrapper over a table: W(row.field, ...)
        for alias in re.findall(r'(?<![\w.:])(\w+)\(\s*' + re.escape(row) + r'\.\w+\s*,', body):
            if alias in wrappers:
                for fn in first:
                    out.append((wrappers[alias], fn, False))
        for prefix, _field in re.findall(r'std::string\("(get:|set:)"\) \+ ' + re.escape(row) + r'\.(\w+)', body):
            for script in re.findall(r'Shim::On\("([^"]+)",\s*' + prefix[:3] + r'\b', body):
                for fn in first:
                    out.append((script, prefix + fn, False))
    # handlers registered from a name array in a loop: constexpr const char* names[] = { ... };
    # for (const char* n : names) { Shim::On("Script", [std::string("Prefix") + ]n
    arrays = {name: body for name, body in re.findall(r'constexpr const char\* (\w+)\[\] = \{(.*?)\};', t, re.S)}
    for var, array, body in re.findall(r'for \(const char\* (\w+) : (\w+)\) \{(?=(.{0,400}))', t, re.S):
        if array not in arrays:
            continue
        names = re.findall(r'"([^"]+)"', arrays[array])
        for script, prefix in re.findall(r'Shim::On\("([^"]+)",\s*(?:std::string\("(\w*)"\)\s*\+\s*)?' + re.escape(var) + r'\b', body.split('for (', 1)[0]):
            for fn in names:
                out.append((script, (prefix or "") + fn, False))
    # handlers registered from a name array: const char* names[N] = { ... }; Shim::On("Script", names[i]
    for array, script in re.findall(r'const char\* (\w+)\[\d*\] = \{[^}]*\};\s*Shim::On\("([^"]+)",\s*\1\[', t):
        for fn in re.findall(r'"([^"]+)"', re.search(r'const char\* ' + array + r'\[\d*\] = \{([^}]*)\}', t).group(1)):
            out.append((script, fn, False))
    # handlers registered from a list of tuples / pairs whose first member is the name:
    # for (const auto& [fn, ...] : { std::tuple{ "Name", ... }, ... }) { ... W(fn, ...) or Shim::On("Script", fn, ...)
    for var, body in re.findall(r'for \(const auto& \[(\w+)[^\]]*\] : \{((?:\s*std::(?:tuple|pair)\{[^{}]*\},?)+)\s*\}\) \{', t):
        names = re.findall(r'std::(?:tuple|pair)\{\s*"([^"]+)"', body)
        start = t.find(body) + len(body)
        loop = t[start:start + 700].split('for (', 1)[0]
        for script in re.findall(r'Shim::On\("([^"]+)",\s*' + re.escape(var) + r'\b', loop):
            for fn in names:
                out.append((script, fn, False))
        for alias in re.findall(r'(?<![\w.:])(\w+)\(\s*' + re.escape(var) + r'\s*,', loop):
            if alias in wrappers:
                for fn in names:
                    out.append((wrappers[alias], fn, False))
    # a computed name from an array of words: std::array<const char*, N> words{ "A", ... }; ...
    # W(std::format("Get{}Modifier", words[...]) or Shim::On("Script", std::format("Get{}Modifier", words[...])
    words = {name: re.findall(r'"([^"]+)"', body) for name, body in re.findall(r'std::array<const char\*, \d+> (\w+)\{([^}]*)\}', t)}
    for alias, fmt, array in re.findall(r'(?<![\w.:])(\w+)\(\s*std::format\("([^"]*\{\}[^"]*)",\s*(\w+)\[', t):
        if alias in wrappers and array in words:
            for w in words[array]:
                out.append((wrappers[alias], fmt.replace("{}", w), False))
    for script, fmt, array in re.findall(r'Shim::On\("([^"]+)",\s*std::format\("([^"]*\{\}[^"]*)",\s*(\w+)\[', t):
        if array in words:
            for w in words[array]:
                out.append((script, fmt.replace("{}", w), False))
    return out


def load_table():
    with open(os.path.join(ROOT, "data", "shim-table.json"), encoding="utf-8") as fh:
        return json.load(fh)


def load_natives(table):
    """{(script lower, function lower)} as Shim.cpp looks them up (accessors as get:<property> / set:<property>)."""
    natives = set()
    for s in table["scripts"]:
        for f in s["functions"]:
            natives.add((s["name"].lower(), native_key(f)))
    return natives


def native_key(f):
    if f.get("kind") in ("getter", "setter"):
        return ("get:" if f["kind"] == "getter" else "set:") + f["source"].lower()
    return f["source"].lower()


def load_sources():
    src = os.path.join(ROOT, "src")
    text = {}
    for base, _dirs, files in os.walk(src):
        for f in files:
            if f.endswith((".cpp", ".h", ".inl")):
                with open(os.path.join(base, f), encoding="utf-8") as fh:
                    text[os.path.relpath(os.path.join(base, f), ROOT)] = fh.read()
    return text


def expand(table, script, fn):
    """the (script lower, function lower) natives one registration reaches: script "*" = every script declaring it"""
    if script != "*":
        return [(script.lower(), fn.lower())]
    return [(s["name"].lower(), fn.lower()) for s in table["scripts"] if any(native_key(f) == fn.lower() for f in s["functions"])]


def main():
    table = load_table()
    natives = load_natives(table)
    with open(os.path.join(ROOT, "data", "forms.json"), encoding="utf-8") as fh:
        forms = json.load(fh)
    with open(os.path.join(ROOT, "data", "settings-schema.json"), encoding="utf-8") as fh:
        schema = json.load(fh)
    form_names = {e.lower() for t in forms["forms"].values() for e in t}
    setting_keys = {e["key"].lower() for e in schema["settings"]}

    text = load_sources()
    own_settings = set()
    for t in text.values():
        own_settings |= {m.lower() for m in re.findall(r'Settings::Define\(\s*"([^"]+)"', t)}

    misses = []
    handlers = 0
    where = {}
    for path, t in text.items():
        for script, fn, quiet in handler_sites(t):
            handlers += 1
            keys = expand(table, script, fn)
            if not keys or any(k not in natives for k in keys):
                misses.append("%s: no native %s.%s in the shim table" % (path, script, fn))
            if not quiet:
                for k in keys:
                    where.setdefault(k, []).append(path)
        for name in re.findall(r'(?:Registry::(?:SetRank|Remove|Rank|In)\([^,()]*,\s*|Forms::(?:Get<[^>]+>|Find)\(|AddVanilla\([^,()]*,\s*|RemoveVanilla\([^,()]*,\s*)"([A-Za-z0-9_]+)"', t):
            if name.lower() not in form_names:
                misses.append("%s: form '%s' is not in forms.json" % (path, name))
        for key in re.findall(r'Settings::(?:Num|Bool|Int|Text)\(\s*"([^"]+)"', t):
            if key.lower() not in setting_keys and key.lower() not in own_settings:
                misses.append("%s: setting '%s' is neither in the schema nor defined" % (path, key))
    twice = sorted((k, v) for k, v in where.items() if len(v) > 1)
    for m in sorted(set(misses)):
        print("MISS", m)
    for (script, fn), paths in twice:
        print("TWICE %s.%s: %s" % (script, fn, ", ".join(paths)))
    print("handlers checked: %d, natives in the table: %d, misses: %d, handled twice: %d" % (handlers, len(natives), len(set(misses)), len(twice)))
    sys.exit(1 if misses or twice else 0)


if __name__ == "__main__":
    main()
