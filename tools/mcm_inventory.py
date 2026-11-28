"""Phase-0 settings inventory: DOM_MCM.psc options + persisted keys + old framework INI.

Usage: python -I mcm_inventory.py <upstream mod folder> <project folder> [old framework ini]
Writes inventory/settings.json and docs/settings-inventory.md. Read-only on the inputs.
"""
import json
import os
import re
import sys
from collections import Counter, defaultdict

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import psclib  # noqa: E402

ADD_RE = re.compile(r"^(?:(\w+(?:\[[^\]]*\])?)\s*=\s*)?Add(Toggle|Slider|Menu|KeyMap|Text|Input|Color)Option(ST)?\s*\((.*)\)\s*$", re.I)
HEADER_RE = re.compile(r'^AddHeaderOption\s*\(\s*(.*?)\s*(?:,[^,]*)?\)\s*$', re.I)
JGET_RE = re.compile(r'JsonUtil\.Get(Int|Float|String)Value\s*\(\s*fileName\s*,\s*"([^"]+)"\s*(\+\s*\w+)?\s*(?:,\s*(.*?))?\)', re.I)
JSET_RE = re.compile(r'JsonUtil\.Set(Int|Float|String)Value\s*\(\s*fileName\s*,\s*"([^"]+)"\s*(\+\s*\w+)?\s*,\s*(.*)\)\s*$', re.I)
OPT_EQ_RE = re.compile(r"option\s*==\s*(\w+(?:\[[^\]]*\])?)", re.I)
INFO_RE = re.compile(r"SetInfoText\s*\((.*)\)\s*$", re.I)


def split_args(s):
    args = []
    depth = 0
    cur = ""
    in_str = False
    i = 0
    while i < len(s):
        ch = s[i]
        if ch == '"' and (i == 0 or s[i - 1] != "\\"):
            in_str = not in_str
        if not in_str:
            if ch in "([":
                depth += 1
            elif ch in ")]":
                depth -= 1
            elif ch == "," and depth == 0:
                args.append(cur.strip())
                cur = ""
                i += 1
                continue
        cur += ch
        i += 1
    if cur.strip():
        args.append(cur.strip())
    return args


def norm_expr(e):
    e = psclib.STRING_RE.sub("", e).lower()
    e = re.sub(r"\s+", "", e)
    return e


def backing_tokens(expr):
    """Identifiers like domcore.verboseanim or dom_someglobal found in an expression."""
    e = psclib.STRING_RE.sub("", expr)
    toks = re.findall(r"[A-Za-z_]\w*(?:\.[A-Za-z_]\w*)*", e)
    out = []
    for t in toks:
        for suffix in (".getvalue", ".getvalueint", ".setvalue", ".setvalueint"):
            if t.lower().endswith(suffix):
                t = t[:-len(suffix)]
        if t.lower() in ("as", "int", "float", "bool", "string", "true", "false", "value", "self", "none"):
            continue
        out.append(t)
    return out


def main():
    upstream, project = sys.argv[1], sys.argv[2]
    old_ini = sys.argv[3] if len(sys.argv) > 3 else None
    src = os.path.join(upstream, "Scripts", "Source")
    mcm_path = os.path.join(src, "DOM_MCM.psc")
    info = psclib.parse_psc(mcm_path)
    prop_type = {p["name"].lower(): p["type"] for p in info["properties"]}
    clean = psclib.strip_comments(psclib.read_text(mcm_path))
    lines = list(psclib.logical_lines(clean))

    # function / state ranges
    funcs = sorted(((f["line"], f["end"], f["name"], f["state"]) for f in info["functions"]))

    def func_at(n):
        for a, b, name, st in funcs:
            if a <= n <= b:
                return name, st
        return None, None

    # ---- pages: order of names in OnConfigOpen <-> order of Update*Page calls in OnPageReset
    page_names = []
    page_calls = []
    for n, raw in lines:
        s = raw.strip()
        fn, _ = func_at(n)
        if fn and fn.lower() == "onconfigopen":
            m = re.match(r'^pageNames\[[^\]]+\]\s*=\s*(.+)$', s, re.I)
            if m:
                page_names.append(m.group(1).strip())
        elif fn and fn.lower() == "onpagereset":
            m = re.match(r"^(Update\w+Page\w*)\s*\(", s, re.I)
            if m:
                page_calls.append(m.group(1))
    page_of_func = {}
    for name, call in zip(page_names, page_calls):
        page_of_func.setdefault(call.lower(), name.strip('"').lstrip("$"))
    for call in page_calls[:1]:
        page_of_func[call.lower()] = "DOM (main page)"
    page_of_func.update({
        "updateactorinfopage": "Per-actor page: slave / slaver / player (opened from a roster)",
        "updatenpcinfopage": "Per-actor page: follower / family member (opened from a roster)",
        "addtextoptionforactortraining": "Roster rows (one text option per actor)",
        "addtextoptionforactortraining2": "Roster rows (one text option per actor)",
    })

    # conditions in the plugins that read a global directly (dialogue, packages, effects)
    cond_globals = Counter()
    cpath = os.path.join(project, "inventory", "esm-conditions.json")
    if os.path.isfile(cpath):
        with open(cpath, encoding="utf-8") as fh:
            for rec in json.load(fh):
                for c in rec["conditions"]:
                    for k in ("p1_form", "value_form"):
                        f = c.get(k)
                        if f and f.get("sig") == "GLOB" and f.get("edid"):
                            cond_globals[f["edid"].lower()] += 1

    # ---- options
    options = []
    section = None
    last_fn = None
    for n, raw in lines:
        s = raw.strip()
        fn, st = func_at(n)
        if fn != last_fn:
            section = None
            last_fn = fn
        m = HEADER_RE.match(s)
        if m:
            section = m.group(1).strip().strip('"').lstrip("$")
            continue
        m = ADD_RE.match(s)
        if not m:
            continue
        args = split_args(m.group(4))
        if m.group(3):
            state = args[0].strip('"') if args else None
            label = args[1] if len(args) > 1 else ""
            value = args[2] if len(args) > 2 else ""
            oid = None
        else:
            state = None
            label = args[0] if args else ""
            value = args[1] if len(args) > 1 else ""
            oid = m.group(1)
        options.append({"line": n, "func": fn, "page": page_of_func.get((fn or "").lower(), fn),
                        "section": section, "kind": m.group(2).lower(), "oid": oid, "state": state,
                        "label": label.strip().strip('"').lstrip("$"), "label_expr": label, "value_expr": value})

    # ---- info texts for OID options (OnOptionHighLight) and state blocks
    oid_info = {}
    pending = None
    for n, raw in lines:
        s = raw.strip()
        fn, st = func_at(n)
        if not fn or fn.lower() != "onoptionhighlight":
            continue
        m = OPT_EQ_RE.search(s)
        if m and re.match(r"^(else)?if\b", s, re.I):
            pending = [x.lower() for x in OPT_EQ_RE.findall(s)]
            continue
        m = INFO_RE.match(s)
        if m and pending:
            for p in pending:
                oid_info.setdefault(re.sub(r"\[.*\]", "[]", p), m.group(1))
            pending = None

    states = {}
    cur_state = None
    cur_event = None
    for n, raw in lines:
        s = raw.strip()
        m = re.match(r"^(?:auto\s+)?state\s+(\w+)\s*$", s, re.I)
        if m:
            cur_state = states.setdefault(m.group(1), {"default": None, "range": None, "interval": None,
                                                        "info": None, "accept": [], "menu": None})
            continue
        if re.match(r"^endstate\b", s, re.I):
            cur_state = None
            continue
        if cur_state is None:
            continue
        m = re.match(r"^event\s+(\w+)", s, re.I)
        if m:
            cur_event = m.group(1).lower()
            continue
        if re.match(r"^endevent\b", s, re.I):
            cur_event = None
            continue
        m = re.match(r"^SetSliderDialogDefaultValue\s*\((.*)\)$", s, re.I)
        if m:
            cur_state["default"] = m.group(1)
        m = re.match(r"^SetSliderDialogRange\s*\((.*)\)$", s, re.I)
        if m:
            cur_state["range"] = m.group(1)
        m = re.match(r"^SetSliderDialogInterval\s*\((.*)\)$", s, re.I)
        if m:
            cur_state["interval"] = m.group(1)
        m = re.match(r"^SetMenuDialogOptions\s*\((.*)\)$", s, re.I)
        if m:
            cur_state["menu"] = m.group(1)
        m = re.match(r"^SetMenuDialogDefaultIndex\s*\((.*)\)$", s, re.I)
        if m and cur_state["default"] is None:
            cur_state["default"] = m.group(1)
        m = INFO_RE.match(s)
        if m and cur_event == "onhighlightst":
            cur_state["info"] = m.group(1)
        if cur_event in ("onslideracceptst", "onmenuacceptst", "onselectst", "oninputacceptst",
                         "onkeymapchangest", "oncoloracceptst"):
            cur_state["accept"].append(s)

    # ---- persisted settings (LoadSettingsFromFile / SaveSettingsToFile)
    persisted = {}
    order = []
    for n, raw in lines:
        s = raw.strip()
        fn, _ = func_at(n)
        if not fn:
            continue
        fl = fn.lower()
        if fl == "loadsettingsfromfile":
            for m in JGET_RE.finditer(s):
                key = m.group(2) + ("<N>" if m.group(3) else "")
                head = s[:m.start()]
                target = None
                tm = re.match(r"^(.*?)\s*=\s*$", head)
                if tm:
                    target = tm.group(1).strip()
                else:
                    tm = re.match(r"^(.*?)\(\s*$", head)
                    if tm:
                        target = tm.group(1).strip()
                    else:
                        target = head.strip()
                d = persisted.setdefault(key.lower(), {"key": key})
                if key.lower() not in order:
                    order.append(key.lower())
                d.update({"type": m.group(1).lower(), "default": (m.group(4) or "").strip() or None,
                          "load_target": target, "load_line": n})
        elif fl == "savesettingstofile":
            m = JSET_RE.search(s)
            if m:
                key = m.group(2) + ("<N>" if m.group(3) else "")
                d = persisted.setdefault(key.lower(), {"key": key})
                if key.lower() not in order:
                    order.append(key.lower())
                d.setdefault("type", m.group(1).lower())
                d["save_expr"] = m.group(4).strip()
                d["save_line"] = n

    # ---- readers: where the backing member is used outside DOM_MCM
    sources = {}
    for f in os.listdir(src):
        if f.lower().endswith(".psc") and f.lower() != "dom_mcm.psc":
            sources[f[:-4]] = psclib.strip_comments(psclib.read_text(os.path.join(src, f))).lower()
    reader_cache = {}

    def readers(member):
        member = member.lower()
        if member in reader_cache:
            return reader_cache[member]
        rx = re.compile(r"\b%s\b" % re.escape(member))
        c = Counter()
        for name, text in sources.items():
            k = len(rx.findall(text))
            if k:
                c[name] = k
        reader_cache[member] = c
        return c

    def resolve_backing(tokens):
        """Pick the token that names the stored value: Alias.member or a global property."""
        best = None
        for t in tokens:
            parts = t.split(".")
            head = parts[0].lower()
            if head in prop_type and len(parts) >= 2:
                return {"owner": prop_type[head], "member": parts[-1], "expr": t}
            if head in prop_type and prop_type[head].lower() == "globalvariable":
                best = best or {"owner": "GlobalVariable", "member": parts[0], "expr": t}
        if best:
            return best
        for t in tokens:
            if "." not in t and t.lower() not in ("filename",):
                return {"owner": "DOM_MCM", "member": t, "expr": t}
        return None

    for d in persisted.values():
        toks = backing_tokens(d.get("load_target") or "") or backing_tokens(d.get("save_expr") or "")
        d["backing"] = resolve_backing(toks)
        if d["backing"]:
            rc = readers(d["backing"]["member"])
            d["readers"] = dict(rc.most_common(5))
            d["reader_total"] = sum(rc.values())

    # ---- join options with persisted keys
    by_member = defaultdict(list)
    for k, d in persisted.items():
        if d.get("backing"):
            by_member[d["backing"]["expr"].lower()].append(k)
            by_member[d["backing"]["member"].lower()].append(k)
    used_keys = set()
    for o in options:
        st = states.get(o["state"] or "")
        exprs = [o["value_expr"]]
        if st:
            exprs += st["accept"]
            o["default"] = st["default"]
            o["range"] = st["range"]
            o["interval"] = st["interval"]
            o["info"] = st["info"]
        else:
            o["info"] = oid_info.get(re.sub(r"\[.*\]", "[]", (o["oid"] or "").lower()))
        keys = []
        toks = []
        for e in exprs:
            toks += backing_tokens(e)
        for t in toks:
            for k in by_member.get(t.lower(), []) + by_member.get(t.lower().split(".")[-1], []):
                if k not in keys:
                    keys.append(k)
        if not keys:
            base = re.sub(r"_oid$", "", re.sub(r"\[.*\]", "", (o["oid"] or o["state"] or "").lower()))
            base = re.sub(r"^pun_", "", base)
            if base in persisted:
                keys.append(base)
        o["keys"] = keys
        used_keys.update(keys)
        o["backing"] = resolve_backing(toks)
        if o["backing"]:
            rc = readers(o["backing"]["member"])
            o["readers"] = dict(rc.most_common(5))
            o["reader_total"] = sum(rc.values())

    hidden = [persisted[k] for k in order if k not in used_keys]

    # ---- old framework INI
    ini = []
    if old_ini and os.path.isfile(old_ini):
        sec = None
        comment = []
        for raw in psclib.read_text(old_ini).splitlines():
            s = raw.strip()
            if not s:
                comment = []
                continue
            if s[0] in ";#":
                comment.append(s.lstrip(";# ").strip())
                continue
            m = re.match(r"^\[(.+)\]$", s)
            if m:
                sec = m.group(1)
                comment = []
                continue
            m = re.match(r"^([^=]+?)\s*=\s*(.*)$", s)
            if m:
                ini.append({"section": sec, "key": m.group(1), "value": m.group(2), "comment": " ".join(comment)})
                comment = []

    inv = os.path.join(project, "inventory")
    os.makedirs(inv, exist_ok=True)
    with open(os.path.join(inv, "settings.json"), "w", encoding="utf-8", newline="\n") as fh:
        json.dump({"pages": [p.strip('"') for p in page_names], "options": options,
                   "persisted": [persisted[k] for k in order], "persisted_without_option": [h["key"] for h in hidden],
                   "old_framework_ini": ini}, fh, ensure_ascii=False, indent=1)

    # ---- markdown
    def cell(v):
        if v is None:
            return ""
        return str(v).replace("|", "\\|").replace("\n", " ")

    def slug(s):
        s = re.sub(r"[^A-Za-z0-9]+", " ", s or "").strip().split()
        return (s[0].lower() + "".join(w.capitalize() for w in s[1:])) if s else "misc"

    def ng_type(kind, ptype):
        if kind == "toggle":
            return "bool"
        if kind == "keymap":
            return "key"
        if kind == "color":
            return "color"
        if kind == "menu":
            return "enum"
        if kind in ("input",):
            return "string"
        if kind == "slider":
            return "float" if ptype != "int" else "int"
        return ptype or "action"

    def readers_txt(o):
        r = o.get("readers") or {}
        parts = ["%s %d" % kv for kv in r.items()]
        b = o.get("backing")
        if b and b["owner"] == "GlobalVariable" and cond_globals.get(b["member"].lower()):
            parts.append("условия ESM %d" % cond_globals[b["member"].lower()])
        if not parts:
            return "никто (кроме MCM)" if b else ""
        return ", ".join(parts)

    L = []
    L.append("# Diary of Mine 8.5.6f — инвентаризация настроек (фаза 0)")
    L.append("")
    L.append("Сгенерировано `tools\\mcm_inventory.py` из `DOM_MCM.psc` (страницы и опции MCM, сохранение/загрузка "
             "`Settings.json`) и INI старого фреймворка. Не править руками — перезапустить скрипт. "
             "Машиночитаемая копия: `inventory\\settings.json`.")
    L.append("")
    kinds = Counter(o["kind"] for o in options)
    L.append("Итого: страниц MCM **%d**, опций **%d** (%s), сохраняемых ключей `Settings.json` **%d**, "
             "из них без видимой опции **%d**, ключей INI старого фреймворка **%d**." % (
                 len(page_names), len(options), ", ".join("%s %d" % kv for kv in kinds.most_common()),
                 len(persisted), len(hidden), len(ini)))
    L.append("")
    L.append("Ключи вида `FilterKinkFemale<N>` / `FilterKinkMale<N>` — циклы по 126 кинкам (страницы «Kinks for "
             "females/males»). Приложенный к моду `Settings.json` устарел относительно кода 8.5.6f (часть ключей "
             "код уже не читает, части новых в файле нет) — значения по умолчанию берутся из `LoadSettingsFromFile`.")
    L.append("")
    L.append("Колонки: **Ключ DoM** — имя в `Settings.json` DoM (пусто = не сохраняется: кнопка-действие, страница "
             "одного раба или служебное); **Хранится** — скрипт.поле или глобал, где лежит значение; **Кто читает** — "
             "скрипты, где это поле встречается (число упоминаний), кроме самого MCM; **Ключ NG** — предлагаемое имя "
             "в `DiaryOfMineNG\\Settings.json`; колонка «Решение» заполняется на фазе 1 "
             "(перенести / выбросить / заменить).")
    L.append("")
    L.append("## 1. Опции MCM по страницам")
    pages_order = []
    for o in options:
        if o["page"] not in pages_order:
            pages_order.append(o["page"])
    idx = 0
    for page in pages_order:
        popts = [o for o in options if o["page"] == page]
        L.append("")
        L.append("### %s (%d)" % (page, len(popts)))
        L.append("")
        L.append("| # | Раздел | Опция | Тип | Ключ DoM | Хранится | По умолч. | Диапазон | Кто читает | Ключ NG | Подсказка |")
        L.append("|---:|---|---|---|---|---|---|---|---|---|---|")
        for o in popts:
            idx += 1
            keys = o["keys"]
            p0 = persisted.get(keys[0]) if keys else None
            default = o.get("default")
            if default is None and p0:
                default = p0.get("default")
            b = o.get("backing")
            stored = ("%s.%s" % (b["owner"], b["member"])) if b else ""
            rng = ""
            if o.get("range"):
                rng = "%s шаг %s" % (o["range"], o.get("interval") or "?")
            ng = ""
            if keys:
                ng = "%s.%s" % (slug(page), p0["key"][0].lower() + p0["key"][1:])
            elif b and o["kind"] in ("toggle", "slider", "menu", "keymap", "color", "input"):
                ng = "%s.%s" % (slug(page), b["member"])
            L.append("| %d | %s | %s | %s | %s | %s | %s | %s | %s | %s | %s |" % (
                idx, cell(o["section"]), cell(o["label"] or o["label_expr"]),
                ng_type(o["kind"], p0.get("type") if p0 else None),
                cell(", ".join(persisted[k]["key"] for k in keys)), cell(stored), cell(default), cell(rng),
                cell(readers_txt(o)), cell(ng), cell((o.get("info") or "").strip('"')[:160])))
    L.append("")
    L.append("## 2. Ключи `Settings.json`, у которых нет видимой опции (%d)" % len(hidden))
    L.append("")
    L.append("Сохраняются и загружаются `DOM_MCM.SaveSettingsToFile` / `LoadSettingsFromFile`, но не привязаны к "
             "опции на страницах (скрытые, служебные или найденные только по другому имени).")
    L.append("")
    L.append("| Ключ DoM | Тип | По умолч. | Хранится | Кто читает |")
    L.append("|---|---|---|---|---|")
    for h in hidden:
        b = h.get("backing")
        L.append("| %s | %s | %s | %s | %s |" % (
            h["key"], h.get("type", ""), cell(h.get("default")),
            cell(("%s.%s" % (b["owner"], b["member"])) if b else (h.get("load_target") or h.get("save_expr"))),
            cell(readers_txt(h))))
    L.append("")
    L.append("## 3. INI старого фреймворка (`DiaryOfMineFramework.ini`, %d ключей)" % len(ini))
    L.append("")
    L.append("Наши собственные настройки 0.1–0.20.10. В NG переезжают в SMF-меню вместе с модулем, которому "
             "принадлежат (M3, M16, M18).")
    L.append("")
    L.append("| Секция | Ключ | Значение | Комментарий |")
    L.append("|---|---|---|---|")
    for i in ini:
        L.append("| %s | %s | %s | %s |" % (i["section"], i["key"], cell(i["value"]), cell(i["comment"][:200])))
    L.append("")
    docs = os.path.join(project, "docs")
    with open(os.path.join(docs, "settings-inventory.md"), "w", encoding="utf-8", newline="\n") as fh:
        fh.write("\n".join(L))
    print("pages", len(page_names), "page funcs", len(page_calls), "options", len(options), dict(kinds))
    print("persisted", len(persisted), "hidden", len(hidden), "ini", len(ini))
    print("options with key:", sum(1 for o in options if o["keys"]), "with info:", sum(1 for o in options if o.get("info")))
    print("unmapped pages:", sorted({o["func"] for o in options if o["page"] == o["func"]}))


if __name__ == "__main__":
    main()
