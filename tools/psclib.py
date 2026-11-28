"""Small Papyrus source reader for the Diary of Mine NG inventory and (later) shim generator.

parse_psc(path) -> dict with scriptname, extends, flags, imports, properties, variables,
functions (name, kind, state, return type, params, flags, line range, body hash, callees).
The body hash ignores comments, whitespace and letter case outside string literals, so it
changes only when the code changes (used by port-map.json and upstream_diff).
"""
import hashlib
import re

STRING_RE = re.compile(r'"(?:\\.|[^"\\])*"')
KEYWORDS = {"if", "elseif", "while", "return", "as", "new", "function", "event", "endif", "else",
            "endwhile", "endfunction", "endevent", "int", "float", "bool", "string", "parent", "self",
            "none", "true", "false", "length", "property", "state", "endstate", "auto", "import"}


def read_text(path):
    with open(path, "rb") as f:
        raw = f.read()
    for enc in ("utf-8-sig", "cp1252"):
        try:
            return raw.decode(enc)
        except UnicodeDecodeError:
            continue
    return raw.decode("latin1")


def strip_comments(text):
    """Remove ; line comments, ;/ /; block comments and { } doc comments, keeping newlines
    (line numbers stay valid) and string literals."""
    out = []
    i = 0
    n = len(text)
    while i < n:
        c = text[i]
        if c == '"':
            j = i + 1
            while j < n and text[j] != '"' and text[j] != "\n":
                if text[j] == "\\" and j + 1 < n:
                    j += 1
                j += 1
            out.append(text[i:j + 1])
            i = j + 1
        elif c == ";":
            if i + 1 < n and text[i + 1] == "/":
                j = text.find("/;", i + 2)
                j = n if j < 0 else j + 2
                out.append("\n" * text.count("\n", i, j))
                i = j
            else:
                j = text.find("\n", i)
                i = n if j < 0 else j
        elif c == "{":
            j = text.find("}", i + 1)
            j = n if j < 0 else j + 1
            out.append("\n" * text.count("\n", i, j))
            i = j
        else:
            out.append(c)
            i += 1
    return "".join(out)


def logical_lines(clean):
    """Yield (first line number, text) with backslash continuations joined."""
    lines = clean.split("\n")
    i = 0
    while i < len(lines):
        start = i + 1
        cur = lines[i].rstrip("\r")
        while cur.rstrip().endswith("\\") and i + 1 < len(lines):
            cur = cur.rstrip()[:-1] + " " + lines[i + 1].rstrip("\r")
            i += 1
        i += 1
        yield start, cur


def norm_code(line):
    """Lowercase and squeeze whitespace outside string literals."""
    parts = []
    pos = 0
    for m in STRING_RE.finditer(line):
        parts.append(re.sub(r"\s+", " ", line[pos:m.start()].lower()))
        parts.append(m.group(0))
        pos = m.end()
    parts.append(re.sub(r"\s+", " ", line[pos:].lower()))
    return "".join(parts).strip()


def body_hash(lines):
    h = hashlib.sha1()
    for ln in lines:
        s = norm_code(ln)
        if s:
            h.update(s.encode("utf-8"))
            h.update(b"\n")
    return h.hexdigest()[:16]


CALL_RE = re.compile(r"([A-Za-z_]\w*(?:\.[A-Za-z_]\w*)*)\s*\(")
RE_SCRIPT = re.compile(r"^\s*scriptname\s+(\w+)(?:\s+extends\s+(\w+))?(.*)$", re.I)
RE_IMPORT = re.compile(r"^\s*import\s+(\w+)\s*$", re.I)
RE_FUNC = re.compile(r"^\s*(?:(\w+(?:\[\])?)\s+)?function\s+(\w+)\s*\((.*)\)\s*((?:\s*(?:global|native))*)\s*$", re.I)
RE_EVENT = re.compile(r"^\s*event\s+(\w+)\s*\((.*)\)\s*((?:\s*native)*)\s*$", re.I)
RE_PROP = re.compile(r"^\s*(\w+(?:\[\])?)\s+property\s+(\w+)\s*(.*)$", re.I)
RE_STATE = re.compile(r"^\s*(auto\s+)?state\s+(\w+)\s*$", re.I)
RE_VAR = re.compile(r"^\s*(\w+(?:\[\])?)\s+(\w+)\s*(?:=\s*(.+?))?\s*(conditional)?\s*$", re.I)


def split_params(s):
    params = []
    s = s.strip()
    if not s:
        return params
    depth = 0
    cur = ""
    in_str = False
    for ch in s:
        if ch == '"':
            in_str = not in_str
        if ch == "," and not in_str and depth == 0:
            params.append(cur)
            cur = ""
        else:
            cur += ch
    params.append(cur)
    out = []
    for p in params:
        m = re.match(r"^\s*(\w+(?:\[\])?)\s+(\w+)\s*(?:=\s*(.+?))?\s*$", p)
        if m:
            out.append({"type": m.group(1), "name": m.group(2), "default": m.group(3)})
        else:
            out.append({"type": "?", "name": p.strip(), "default": None})
    return out


def parse_psc(path):
    text = read_text(path)
    clean = strip_comments(text)
    info = {"scriptname": None, "extends": None, "flags": [], "imports": [], "properties": [],
            "variables": [], "functions": [], "lines": text.count("\n") + 1}
    state = None
    cur = None          # function/event being read
    cur_prop = None     # full property being read
    for lineno, line in logical_lines(clean):
        s = line.strip()
        if not s:
            continue
        low = s.lower()
        if cur is not None:
            if re.match(r"^end(function|event)\b", low):
                cur["end"] = lineno
                cur["hash"] = body_hash(cur.pop("_body"))
                cur["callees"] = sorted(cur.pop("_callees"))
                info["functions"].append(cur)
                cur = None
            else:
                cur["_body"].append(s)
                nos = STRING_RE.sub('""', s)
                for m in CALL_RE.finditer(nos):
                    name = m.group(1)
                    if name.lower() not in KEYWORDS:
                        cur["_callees"].add(name)
            continue
        m = RE_SCRIPT.match(s)
        if m and info["scriptname"] is None:
            info["scriptname"] = m.group(1)
            info["extends"] = m.group(2)
            info["flags"] = [f.lower() for f in m.group(3).split()]
            continue
        m = RE_IMPORT.match(s)
        if m:
            info["imports"].append(m.group(1))
            continue
        if low.startswith("endproperty"):
            cur_prop = None
            continue
        if low.startswith("endstate"):
            state = None
            continue
        m = RE_STATE.match(s)
        if m:
            state = m.group(2)
            continue
        m = RE_FUNC.match(s)
        if m:
            flags = [f.lower() for f in m.group(4).split()]
            fn = {"name": m.group(2), "kind": "function", "state": state,
                  "returns": m.group(1), "params": split_params(m.group(3)), "flags": flags,
                  "line": lineno, "property": cur_prop}
            if "native" in flags:
                fn["end"] = lineno
                fn["hash"] = body_hash([])
                fn["callees"] = []
                info["functions"].append(fn)
            else:
                fn["_body"] = []
                fn["_callees"] = set()
                cur = fn
            continue
        m = RE_EVENT.match(s)
        if m:
            fn = {"name": m.group(1), "kind": "event", "state": state, "returns": None,
                  "params": split_params(m.group(2)), "flags": [f.lower() for f in m.group(3).split()],
                  "line": lineno, "property": None}
            if "native" in fn["flags"]:
                fn["end"] = lineno
                fn["hash"] = body_hash([])
                fn["callees"] = []
                info["functions"].append(fn)
            else:
                fn["_body"] = []
                fn["_callees"] = set()
                cur = fn
            continue
        m = RE_PROP.match(s)
        if m:
            tail = m.group(3)
            default = None
            dm = re.match(r"^=\s*(.+?)\s*((?:\b(?:auto|autoreadonly|hidden|conditional|mandatory)\b\s*)*)$", tail, re.I)
            if dm:
                default = dm.group(1).strip()
                flagtxt = dm.group(2)
            else:
                flagtxt = tail
            flags = [f.lower() for f in flagtxt.split()]
            prop = {"name": m.group(2), "type": m.group(1), "default": default, "flags": flags,
                    "line": lineno, "auto": ("auto" in flags or "autoreadonly" in flags)}
            info["properties"].append(prop)
            if not prop["auto"]:
                cur_prop = prop["name"]
            continue
        m = RE_VAR.match(s)
        if m and cur_prop is None:
            info["variables"].append({"type": m.group(1), "name": m.group(2), "default": m.group(3),
                                      "conditional": bool(m.group(4)), "line": lineno})
    return info
