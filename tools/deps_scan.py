"""Phase-0 soft-dependency scan of the upstream Papyrus sources.

Usage: python -I deps_scan.py <upstream mod folder> <MO2 instance root> <project folder>
Reads (never writes) the MO2 mods folder and profiles/Default lists to tell what the owner has.
Writes inventory/dependencies.json and docs/dependencies.md.
"""
import json
import os
import re
import sys
from collections import Counter, defaultdict

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import psclib  # noqa: E402

PLUGIN_RE = re.compile(r'"([^"\n]+?\.(?:esp|esm|esl))"', re.I)
GFFF_RE = re.compile(r'GetFormFromFile\s*\(\s*(0x[0-9A-Fa-f]+|\d+)\s*,\s*"([^"]+)"', re.I)
MODEVENT_REG_RE = re.compile(r'RegisterForModEvent\s*\(\s*"([^"]+)"\s*,\s*"([^"]+)"', re.I)
MODEVENT_SEND_RE = re.compile(r'(?:SendModEvent|ModEvent\.Create)\s*\(\s*"([^"]+)"', re.I)
API_DOC_RE = re.compile(r"^\s*;\s*(DOMOn\w+)\s*\(([^)]*)\)")
TYPE_CONTEXTS = [
    re.compile(r"\bas\s+(\w+)", re.I),
    re.compile(r"^\s*(\w+)(?:\[\])?\s+(?:property\s+)?\w+\s*(?:=|$|\bauto\b)", re.I | re.M),
    re.compile(r"\b(\w+)\.\w+\s*\(", re.I),
    re.compile(r"^\s*import\s+(\w+)", re.I | re.M),
    re.compile(r"\bextends\s+(\w+)", re.I),
    re.compile(r"[(,]\s*(\w+)(?:\[\])?\s+\w+\s*(?==|,|\))", re.I),
    re.compile(r"^\s*(\w+)(?:\[\])?\s+function\b", re.I | re.M),
]


def main():
    upstream, mo2, project = sys.argv[1], sys.argv[2], sys.argv[3]
    src = os.path.join(upstream, "Scripts", "Source")
    upstream_name = os.path.basename(os.path.normpath(upstream))
    mods_dir = os.path.join(mo2, "mods")

    # ---- owner's setup (read only)
    enabled = {}
    with open(os.path.join(mo2, "profiles", "Default", "modlist.txt"), encoding="utf-8-sig") as fh:
        for line in fh:
            line = line.rstrip("\r\n")
            if line[:1] in "+-":
                enabled[line[1:].lower()] = line[0] == "+"
    active_plugins = set()
    with open(os.path.join(mo2, "profiles", "Default", "plugins.txt"), encoding="utf-8-sig") as fh:
        for line in fh:
            line = line.strip()
            if line.startswith("*"):
                active_plugins.add(line[1:].lower())

    plugin_mods = defaultdict(list)
    script_mods = defaultdict(list)
    for mod in os.listdir(mods_dir):
        mp = os.path.join(mods_dir, mod)
        if not os.path.isdir(mp) or mod == upstream_name:
            continue
        try:
            entries = os.listdir(mp)
        except OSError:
            continue
        for e in entries:
            el = e.lower()
            if el.endswith((".esp", ".esm", ".esl")):
                plugin_mods[el].append(mod)
            elif el == "scripts":
                try:
                    for s in os.listdir(os.path.join(mp, e)):
                        if s.lower().endswith(".pex"):
                            script_mods[s[:-4].lower()].append(mod)
                except OSError:
                    pass
    game_data = os.path.join(mo2, "basegame", "Data")
    vanilla_plugins = {f.lower() for f in os.listdir(game_data) if f.lower().endswith((".esp", ".esm", ".esl"))}
    vanilla_scripts = set()
    for sub in (("Source", "Scripts"), ("Scripts", "Source")):
        d = os.path.join(game_data, *sub)
        if os.path.isdir(d):
            vanilla_scripts |= {f[:-4].lower() for f in os.listdir(d) if f.lower().endswith(".psc")}

    own_pex = {f[:-4].lower() for f in os.listdir(os.path.join(upstream, "Scripts")) if f.lower().endswith(".pex")}
    own_plugins = {f.lower() for f in os.listdir(upstream) if f.lower().endswith((".esp", ".esm", ".esl"))}
    foreign_names = {f[:-4].lower() for f in os.listdir(src)
                     if f.lower().endswith(".psc") and f[:-4].lower() not in own_pex}

    def mod_state(mods):
        on = [m for m in mods if enabled.get(m.lower())]
        return on, [m for m in mods if m not in on]

    # ---- scan (only DoM's own scripts; sources of other mods shipped as compile headers are skipped)
    plugins = {}
    scripts_ext = {}
    ev_listen = defaultdict(lambda: defaultdict(set))
    ev_send = defaultdict(set)
    # the public events are sent through wrappers with a variable name; upstream documents the
    # list in the header comments of DOM_API.psc, which is what other mods are written against
    api_events = []
    implemented = True
    api_path = os.path.join(src, "DOM_API.psc")
    if os.path.isfile(api_path):
        for raw in psclib.read_text(api_path).splitlines():
            if "NOT IMPLEMENTED" in raw:
                implemented = False
            m = API_DOC_RE.match(raw)
            if m:
                api_events.append({"event": m.group(1), "args": m.group(2).strip(), "implemented": implemented})
    for f in sorted(os.listdir(src)):
        if not f.lower().endswith(".psc"):
            continue
        name = f[:-4]
        if name.lower() not in own_pex:
            continue
        clean = psclib.strip_comments(psclib.read_text(os.path.join(src, f)))
        for m in PLUGIN_RE.finditer(clean):
            p = m.group(1).strip()
            d = plugins.setdefault(p.lower(), {"name": p, "refs": 0, "scripts": Counter(), "forms": set()})
            d["refs"] += 1
            d["scripts"][name] += 1
        for m in GFFF_RE.finditer(clean):
            p = m.group(2).strip().lower()
            if p in plugins:
                v = m.group(1)
                plugins[p]["forms"].add(int(v, 16) if v.lower().startswith("0x") else int(v))
        for m in MODEVENT_REG_RE.finditer(clean):
            ev_listen[m.group(1)][name].add(m.group(2))
        for m in MODEVENT_SEND_RE.finditer(clean):
            ev_send[m.group(1)].add(name)
        nos = psclib.STRING_RE.sub('""', clean)
        found = Counter()
        for rx in TYPE_CONTEXTS:
            for m in rx.finditer(nos):
                t = m.group(1).lower()
                if t in own_pex or t in vanilla_scripts:
                    continue
                if t in script_mods or t in foreign_names:
                    found[t] += 1
        for t, n in found.items():
            d = scripts_ext.setdefault(t, {"refs": 0, "scripts": Counter()})
            d["refs"] += n
            d["scripts"][name] += n

    foreign_stubs = sorted(f[:-4] for f in os.listdir(src)
                           if f.lower().endswith(".psc") and f[:-4].lower() not in own_pex)

    out_plugins = []
    for key, d in plugins.items():
        if key in own_plugins:
            kind = "own"
        elif key in vanilla_plugins:
            kind = "game"
        else:
            kind = "mod"
        on, off = mod_state(plugin_mods.get(key, []))
        out_plugins.append({
            "plugin": d["name"], "kind": kind, "refs": d["refs"], "forms": len(d["forms"]),
            "scripts": dict(d["scripts"].most_common()),
            "installed_enabled_in": on, "installed_disabled_in": off,
            "active_in_plugins_txt": key in active_plugins,
        })
    out_plugins.sort(key=lambda x: (-x["refs"], x["plugin"].lower()))

    out_scripts = []
    for key, d in scripts_ext.items():
        on, off = mod_state(script_mods.get(key, []))
        out_scripts.append({"script": key, "refs": d["refs"], "scripts": dict(d["scripts"].most_common()),
                            "provided_enabled_by": on, "provided_disabled_by": off,
                            "header_shipped_with_dom": key in foreign_names})
    out_scripts.sort(key=lambda x: (-x["refs"], x["script"]))

    result = {
        "plugins": out_plugins, "external_scripts": out_scripts, "foreign_stub_sources": foreign_stubs,
        "mod_events_listened": {e: {s: sorted(h) for s, h in d.items()} for e, d in sorted(ev_listen.items())},
        "mod_events_sent": {e: sorted(s) for e, s in sorted(ev_send.items())},
        "api_events_documented": api_events,
    }
    inv = os.path.join(project, "inventory")
    os.makedirs(inv, exist_ok=True)
    with open(os.path.join(inv, "dependencies.json"), "w", encoding="utf-8", newline="\n") as fh:
        json.dump(result, fh, ensure_ascii=False, indent=1)

    # ---- markdown
    def status(p):
        if p["kind"] == "game":
            return "игра / CC"
        if p["active_in_plugins_txt"]:
            return "**стоит, включён**"
        if p["installed_enabled_in"]:
            return "мод включён, плагин не активен"
        if p["installed_disabled_in"]:
            return "есть, выключен"
        return "нет"

    L = []
    L.append("# Diary of Mine 8.5.6f — мягкие зависимости (фаза 0)")
    L.append("")
    L.append("Сгенерировано `tools\\deps_scan.py` по собственным скриптам DoM (`Scripts\\Source\\*.psc`, у которых есть "
             "`.pex`) и по профилю MO2 `Default` (только чтение). Не править руками — перезапустить скрипт.")
    L.append("")
    L.append("Колонка «у владельца»: **стоит, включён** = плагин активен в `plugins.txt`; «есть, выключен» = папка мода "
             "есть в `mods\\`, но не включена; «нет» = плагина нет ни в одном моде.")
    L.append("Колонка «решение» пустая — заполняется после ответа владельца: держим / заглушка / выкидываем.")
    L.append("")
    L.append("## 1. Плагины, к которым обращаются скрипты (`GetFormFromFile`, `GetModByName`, `IsPluginInstalled`)")
    L.append("")
    L.append("| Плагин | Обращений | Разных форм | Скрипты DoM (топ) | У владельца | Где лежит | Решение |")
    L.append("|---|---:|---:|---|---|---|---|")
    for p in out_plugins:
        if p["kind"] == "own":
            continue
        top = ", ".join("%s %d" % kv for kv in list(p["scripts"].items())[:4])
        where = "; ".join(p["installed_enabled_in"][:2] + ["(выкл) " + m for m in p["installed_disabled_in"][:2]])
        L.append("| `%s` | %d | %d | %s | %s | %s | |" % (p["plugin"], p["refs"], p["forms"], top, status(p), where))
    L.append("")
    L.append("## 2. Чужие скрипты, которые DoM вызывает напрямую (нужен адаптер или C++-интерфейс)")
    L.append("")
    L.append("Имя скрипта найдено в `.pex` других модов сборки или среди заголовков, приложенных к DoM; ванильные и "
             "SKSE-скрипты исключены. «Поставщик» — моды сборки, в которых лежит этот `.pex`. Пустой поставщик = "
             "такого скрипта в сборке нет.")
    L.append("")
    L.append("| Скрипт | Обращений | Скрипты DoM (топ) | Поставщик (включён) | Поставщик (выключен) |")
    L.append("|---|---:|---|---|---|")
    for s in out_scripts:
        top = ", ".join("%s %d" % kv for kv in list(s["scripts"].items())[:4])
        L.append("| `%s` | %d | %s | %s | %s |" % (s["script"], s["refs"], top,
                                                "; ".join(s["provided_enabled_by"][:3]),
                                                "; ".join(s["provided_disabled_by"][:3])))
    L.append("")
    L.append("## 3. Исходники чужих модов, приложенные к DoM только для компиляции (%d)" % len(foreign_stubs))
    L.append("")
    L.append("У них нет `.pex` в DoM — это заголовки чужих API. Если такого мода нет в сборке и скрипт упомянут как тип "
             "свойства, Papyrus отлинкует весь скрипт DoM (урок §7 CLAUDE.md) — в NG эти типы из заглушек убираются.")
    L.append("")
    L.append(", ".join("`%s`" % s for s in foreign_stubs))
    L.append("")
    L.append("## 4. ModEvent: что DoM слушает")
    L.append("")
    L.append("| Событие | Кто слушает (скрипт: обработчик) |")
    L.append("|---|---|")
    for e, d in sorted(ev_listen.items(), key=lambda kv: kv[0].lower()):
        L.append("| `%s` | %s |" % (e, "; ".join("%s: %s" % (s, ", ".join(sorted(h))) for s, h in sorted(d.items()))))
    L.append("")
    L.append("## 5. ModEvent с постоянным именем, которые DoM отправляет")
    L.append("")
    L.append("| Событие | Откуда |")
    L.append("|---|---|")
    for e, s in sorted(ev_send.items(), key=lambda kv: kv[0].lower()):
        L.append("| `%s` | %s |" % (e, ", ".join(sorted(s))))
    L.append("")
    L.append("## 6. События DoM для чужих модов (`DOM_SendEvt`: `DOMOn<имя>` / `DOMOn<имя><FormID>`)")
    L.append("")
    L.append("Имена передаются через обёртки переменной, поэтому список взят из документации в шапке `DOM_API.psc` — "
             "по ней пишут чужие моды. NG обязан отправлять те же имена с теми же аргументами (M17). "
             "Каждое событие бывает общим (`DOMOn<имя>`) и на актёра (`DOMOn<имя><FormID hex>`).")
    L.append("")
    L.append("| Событие | Аргументы | В 8.5.6f |")
    L.append("|---|---|---|")
    for e in api_events:
        L.append("| `%s` | `%s` | %s |" % (e["event"], e["args"], "есть" if e["implemented"] else "не реализовано"))
    L.append("")
    docs = os.path.join(project, "docs")
    os.makedirs(docs, exist_ok=True)
    with open(os.path.join(docs, "dependencies.md"), "w", encoding="utf-8", newline="\n") as fh:
        fh.write("\n".join(L))
    print("plugins:", len(out_plugins), "external scripts:", len(out_scripts), "foreign stubs:", len(foreign_stubs),
          "events listened:", len(ev_listen), "sent:", len(ev_send), "api events:", len(api_events))


if __name__ == "__main__":
    main()
