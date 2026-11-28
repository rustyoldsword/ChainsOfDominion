"""Phase-0 table: forms read by conditions in the upstream plugins -> which script functions write them.

Usage: python -I conditions_table.py <upstream mod folder> <project folder>
Needs inventory/esm-conditions.json and esm-vmad.json (tools/esm_dump.py).
Writes inventory/condition-forms.json and docs/dialogue-conditions.md.
"""
import json
import os
import re
import struct
import sys
from collections import Counter, defaultdict

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import esmlib  # noqa: E402
import psclib  # noqa: E402

FUNCS = {
    1: "GetDistance", 14: "GetActorValue", 46: "GetDead", 47: "GetItemCount", 49: "GetSleeping",
    56: "GetQuestRunning", 58: "GetStage", 59: "GetStageDone", 69: "GetIsRace", 70: "GetIsSex",
    71: "GetInFaction", 72: "GetIsID", 73: "GetFactionRank", 74: "GetGlobalValue", 145: "IsTrespassing",
    159: "GetSitting", 214: "HasMagicEffect", 242: "GetUnconscious", 254: "GetIsPlayableRace",
    264: "HasSpell", 286: "IsSneaking", 289: "IsInCombat", 300: "IsInInterior", 329: "IsFleeing",
    353: "IsActor", 359: "GetInCurrentLoc", 365: "IsChild", 372: "IsInList", 403: "GetRelationshipRank",
    426: "GetIsVoiceType", 448: "HasPerk", 535: "GetInfamyNonViolent", 543: "GetQuestCompleted", 560: "HasKeyword",
    566: "GetIsAliasRef", 580: "IsBleedingOut", 613: "IsFurnitureAnimType", 629: "GetVMQuestVariable",
    630: "GetVMScriptVariable", 631: "IsEnteringInteractionQuick", 640: "GetActorValuePercent", 641: "IsUnique",
    682: "WornHasKeyword", 726: "DoesNotExist",
}
FACTION_WRITERS = {"addtofaction", "setfactionrank", "removefromfaction", "modfactionrank", "setcrimefaction"}
GLOBAL_WRITE_RE = re.compile(r"([A-Za-z_]\w*)\s*\.\s*(setvalue|setvalueint|mod)\s*\(", re.I)
IDENT_RE = re.compile(r"[A-Za-z_]\w*")


def fkey(f):
    return "%s|%s" % (f["plugin"], f["id"])


def main():
    upstream, project = sys.argv[1], sys.argv[2]
    inv = os.path.join(project, "inventory")
    src = os.path.join(upstream, "Scripts", "Source")
    with open(os.path.join(inv, "esm-conditions.json"), encoding="utf-8") as fh:
        cond_recs = json.load(fh)
    with open(os.path.join(inv, "esm-vmad.json"), encoding="utf-8") as fh:
        vmad = json.load(fh)

    # ---- form lists of the main plugin (membership of factions / globals)
    esm = os.path.join(upstream, "DiaryOfMine.esm")
    masters, _ = esmlib.read_header(esm)
    own_index = len(masters)
    flst_members = defaultdict(list)   # member key -> [formlist edid]
    own_edid = {}
    recs = list(esmlib.iter_records(esm))
    for rec in recs:
        if rec.sig != b"TES4":
            own_edid[rec.formid & 0xFFFFFF] = rec.edid()
    for rec in recs:
        if rec.sig == b"FLST":
            ed = rec.edid()
            for sig, data in rec.subrecords():
                if sig == b"LNAM":
                    fid = struct.unpack("<I", data[:4])[0]
                    idx = fid >> 24
                    plugin = "DiaryOfMine.esm" if idx >= own_index else masters[idx]
                    flst_members["%s|%06X" % (plugin, fid & 0xFFFFFF)].append(ed)

    # ---- aggregate conditions per form
    forms = {}

    def form_entry(f):
        k = fkey(f)
        e = forms.get(k)
        if e is None:
            e = forms[k] = {"form": f, "by_sig": Counter(), "tests": Counter(), "run_on": Counter(),
                            "records": [], "writers": Counter(), "bindings": set(), "via_array": set()}
        return e

    func_count = Counter()
    func_by_sig = defaultdict(Counter)
    vm_vars = Counter()
    stage_tests = defaultdict(Counter)
    total = 0
    for rec in cond_recs:
        rsig = rec["record"]["sig"]
        for c in rec["conditions"]:
            total += 1
            fname = FUNCS.get(c["func"], "func#%d" % c["func"])
            func_count[fname] += 1
            func_by_sig[fname][rsig] += 1
            val = c["value"]
            if c.get("use_global") and c.get("value_form"):
                e = form_entry(c["value_form"])
                e["by_sig"][rsig] += 1
                e["tests"]["(сравнение с этим глобалом в %s)" % fname] += 1
                val = c["value_form"].get("edid") or "global"
            if fname in ("GetVMQuestVariable", "GetVMScriptVariable"):
                q = c.get("p1_form") or {}
                vm_vars[(fname, q.get("edid") or q.get("id") or "?", c.get("s2") or c.get("s1") or "?")] += 1
            if fname in ("GetStage", "GetStageDone", "GetQuestRunning", "GetQuestCompleted"):
                q = c.get("p1_form") or {}
                stage_tests[q.get("edid") or q.get("id") or "?"]["%s %s %s" % (fname, c["op"], val)] += 1
            f = c.get("p1_form")
            if not f:
                continue
            e = form_entry(f)
            e["by_sig"][rsig] += 1
            vtxt = ("%g" % val) if isinstance(val, (int, float)) else str(val)
            e["tests"]["%s %s %s" % (fname, c["op"], vtxt)] += 1
            e["run_on"][c["run_on"]] += 1
            if len(e["records"]) < 400:
                e["records"].append(rec["record"].get("edid") or rec["record"]["id"])

    # ---- property bindings from VMAD: script -> prop name -> [form keys]
    bind = defaultdict(lambda: defaultdict(list))
    name_to_forms = defaultdict(set)   # lowercase prop name -> form keys (any script)

    def add_scripts(scripts):
        for s in scripts:
            sn = s["name"].lower()
            for p in s["props"]:
                v = p["value"]
                vals = v if isinstance(v, list) else [v]
                for x in vals:
                    if isinstance(x, dict) and x.get("form"):
                        k = fkey(x["form"])
                        if k not in bind[sn][p["name"].lower()]:
                            bind[sn][p["name"].lower()].append(k)
                        name_to_forms[p["name"].lower()].add(k)
    for item in vmad:
        add_scripts(item["vmad"]["scripts"])
        for a in item["vmad"]["aliases"]:
            add_scripts(a["scripts"])

    edid_to_key = {}
    all_forms_path = os.path.join(inv, "esm-forms.json")
    with open(all_forms_path, encoding="utf-8") as fh:
        all_forms = json.load(fh)
    for k, v in all_forms.items():
        if v.get("edid") and "|override:" not in k:
            edid_to_key[v["edid"].lower()] = k
    for k, e in forms.items():
        if e["form"].get("edid"):
            edid_to_key.setdefault(e["form"]["edid"].lower(), k)

    def sig_of(k):
        e = forms.get(k)
        if e:
            return e["form"]["sig"]
        return (all_forms.get(k) or {}).get("sig")

    # ---- scan sources
    own_pex = {f[:-4].lower() for f in os.listdir(os.path.join(upstream, "Scripts")) if f.lower().endswith(".pex")}
    parsed = {}
    for f in sorted(os.listdir(src)):
        if not f.lower().endswith(".psc") or f[:-4].lower() not in own_pex:
            continue
        path = os.path.join(src, f)
        info = psclib.parse_psc(path)
        clean = psclib.strip_comments(psclib.read_text(path))
        lines = {n: psclib.STRING_RE.sub('""', t) for n, t in psclib.logical_lines(clean)}
        parsed[f[:-4]] = (info, lines)

    # helper functions that write a Faction parameter (fixpoint over names)
    writers = set(FACTION_WRITERS)
    changed = True
    while changed:
        changed = False
        for name, (info, lines) in parsed.items():
            for fn in info["functions"]:
                if fn["name"].lower() in writers:
                    continue
                fparams = [p["name"].lower() for p in fn["params"] if p["type"].lower() == "faction"]
                if not fparams:
                    continue
                for n in range(fn["line"] + 1, fn.get("end", fn["line"])):
                    t = lines.get(n)
                    if not t:
                        continue
                    low = t.lower()
                    for w in writers:
                        m = re.search(r"\b%s\s*\(([^\n]*)" % re.escape(w), low)
                        if m and any(re.search(r"\b%s\b" % re.escape(p), m.group(1)) for p in fparams):
                            writers.add(fn["name"].lower())
                            changed = True
                            break
                    if fn["name"].lower() in writers:
                        break
    helper_writers = sorted(writers - FACTION_WRITERS)
    writer_rx = re.compile(r"\b(%s)\s*\(" % "|".join(sorted(map(re.escape, writers), key=len, reverse=True)), re.I)

    generic_writers = Counter()   # functions that write a faction held in a variable (not attributable)
    flst_users = defaultdict(Counter)
    for name, (info, lines) in parsed.items():
        local = bind.get(name.lower(), {})
        for fn in info["functions"]:
            where = "%s.%s" % (name, fn["name"])
            params = {p["name"].lower() for p in fn["params"]}
            for n in range(fn["line"] + 1, fn.get("end", fn["line"])):
                t = lines.get(n)
                if not t:
                    continue
                low = t.lower()
                # formlist mentions (for "written through a list")
                for ident in set(IDENT_RE.findall(low)):
                    for k in local.get(ident, []) or ([edid_to_key[ident]] if ident in edid_to_key else []):
                        if sig_of(k) == "FLST":
                            flst_users[(all_forms.get(k) or {}).get("edid", k)][where] += 1
                targets = []
                if writer_rx.search(low):
                    args = low[writer_rx.search(low).start():]
                    idents = IDENT_RE.findall(args)
                    hit = False
                    for ident in idents:
                        keys = list(local.get(ident, []))
                        via_array = len(keys) > 1
                        if not keys and ident in edid_to_key:
                            keys = [edid_to_key[ident]]
                        if not keys and len(name_to_forms.get(ident, ())) == 1:
                            keys = list(name_to_forms[ident])
                        for k in keys:
                            if sig_of(k) == "FACT":
                                targets.append((k, via_array, ident))
                                hit = True
                    if not hit and fn["name"].lower() not in writers:
                        generic_writers[where] += 1
                for m in GLOBAL_WRITE_RE.finditer(low):
                    ident = m.group(1)
                    keys = list(local.get(ident, []))
                    if not keys and ident in edid_to_key:
                        keys = [edid_to_key[ident]]
                    if not keys and len(name_to_forms.get(ident, ())) == 1:
                        keys = list(name_to_forms[ident])
                    for k in keys:
                        if sig_of(k) == "GLOB":
                            targets.append((k, False, ident))
                for k, via_array, ident in targets:
                    e = forms.get(k)
                    if e is None:
                        f = all_forms.get(k) or {}
                        plugin, fid = k.split("|")[:2]
                        e = forms[k] = {"form": {"plugin": plugin, "id": fid, "sig": f.get("sig"), "edid": f.get("edid")},
                                        "by_sig": Counter(), "tests": Counter(), "run_on": Counter(), "records": [],
                                        "writers": Counter(), "bindings": set(), "via_array": set()}
                    e["writers"][where] += 1
                    if via_array:
                        e["via_array"].add(ident)

    for sn, props in bind.items():
        for pn, keys in props.items():
            for k in keys:
                if k in forms:
                    forms[k]["bindings"].add("%s.%s" % (sn, pn))

    # ---- output json
    out = {}
    for k, e in forms.items():
        out[k] = {"form": e["form"], "conditions_by_record_type": dict(e["by_sig"]),
                  "tests": dict(e["tests"].most_common()), "run_on": dict(e["run_on"]),
                  "records": e["records"], "writers": dict(e["writers"].most_common()),
                  "via_array": sorted(e["via_array"]), "in_formlists": flst_members.get(k, []),
                  "bound_properties": len(e["bindings"])}
    with open(os.path.join(inv, "condition-forms.json"), "w", encoding="utf-8", newline="\n") as fh:
        json.dump({"forms": out, "faction_writer_helpers": helper_writers,
                   "generic_faction_writers": dict(generic_writers.most_common()),
                   "formlist_users": {k: dict(v.most_common(8)) for k, v in flst_users.items()}},
                  fh, ensure_ascii=False, indent=1, sort_keys=True)

    # ---- markdown
    def name(e):
        f = e["form"]
        return "`%s`" % f["edid"] if f.get("edid") else "`%s:%s`" % (f["plugin"], f["id"])

    def group(edid):
        m = re.match(r"^DOM_?([A-Z][a-z]+)", edid or "")
        return m.group(1) if m else ""

    def writers_txt(e, limit=5):
        w = e["writers"].most_common()
        parts = ["%s×%d" % kv if kv[1] > 1 else kv[0] for kv in w[:limit]]
        if len(w) > limit:
            parts.append("…ещё %d" % (len(w) - limit))
        s = ", ".join(parts)
        lists = flst_members.get(fkey(e["form"]), [])
        if lists:
            s += ("; " if s else "") + "списки: " + ", ".join(lists[:3])
        if e["via_array"]:
            s += " (массив %s)" % ", ".join(sorted(e["via_array"]))
        return s or "**не найдено**"

    def tests_txt(e, limit=3):
        t = e["tests"].most_common()
        s = ", ".join("%s ×%d" % kv for kv in t[:limit])
        if len(t) > limit:
            s += ", …ещё %d" % (len(t) - limit)
        return s

    def sig_counts(e):
        b = e["by_sig"]
        other = sum(v for k, v in b.items() if k not in ("INFO", "PACK"))
        return b.get("INFO", 0), b.get("PACK", 0), other

    L = []
    L.append("# Diary of Mine 8.5.6f — что читают условия и кто это пишет (фаза 0)")
    L.append("")
    L.append("Сгенерировано `tools\\conditions_table.py` из `DiaryOfMine.esm` + 3 доп. плагинов (условия CTDA всех "
             "записей, привязки свойств VMAD) и исходников Papyrus. Не править руками — перезапустить скрипт. "
             "Полные данные (включая список записей на каждую форму): `inventory\\condition-forms.json`.")
    L.append("")
    L.append("Зачем: реплики, пакеты и эффекты DoM выбираются движком по этим фракциям, рангам и глобалам. "
             "В NG источник правды — реестр в DLL, а эти формы выставляются **из** реестра одной нативной функцией. "
             "Колонка «Кто пишет» показывает, какую логику DoM надо перенести, чтобы значение было тем же; "
             "колонка «Поле реестра» заполняется по мере переноса (фазы 2–7).")
    L.append("")
    by_rec = Counter()
    for rec in cond_recs:
        by_rec[rec["record"]["sig"]] += len(rec["conditions"])
    L.append("Всего условий: **%d** в %d записях (%s)." % (
        total, len(cond_recs), ", ".join("%s %d" % kv for kv in by_rec.most_common())))
    L.append("")
    L.append("## 1. Функции условий")
    L.append("")
    L.append("| Функция | Всего | По типам записей |")
    L.append("|---|---:|---|")
    for fn, n in func_count.most_common():
        L.append("| %s | %d | %s |" % (fn, n, ", ".join("%s %d" % kv for kv in func_by_sig[fn].most_common())))
    L.append("")

    facts = [e for e in forms.values() if e["form"]["sig"] == "FACT"]
    used = sorted([e for e in facts if sum(e["by_sig"].values())], key=lambda e: -sum(e["by_sig"].values()))
    groups = Counter()
    for e in used:
        groups[group(e["form"].get("edid")) or "(ванильные и прочие)"] += 1
    L.append("## 2. Фракции в условиях (%d)" % len(used))
    L.append("")
    L.append("Группы по имени: %s." % ", ".join("%s %d" % kv for kv in groups.most_common()))
    L.append("")
    L.append("Функции-помощники, через которые DoM пишет фракции (найдены автоматически, считаются «писателями»): "
             + ", ".join("`%s`" % h for h in helper_writers) + ".")
    L.append("")
    L.append("| Фракция | INFO | PACK | Проч. | Как проверяется | На ком | Кто пишет (скрипт.функция) | Поле реестра |")
    L.append("|---|---:|---:|---:|---|---|---|---|")
    for e in used:
        i, p, o = sig_counts(e)
        L.append("| %s | %d | %d | %d | %s | %s | %s | |" % (
            name(e), i, p, o, tests_txt(e), ", ".join("%s %d" % kv for kv in e["run_on"].most_common(2)),
            writers_txt(e)))
    L.append("")
    nowriter = [e for e in used if not e["writers"]]
    L.append("### 2a. Фракции из условий, для которых писатель в скриптах не найден (%d)" % len(nowriter))
    L.append("")
    L.append("Либо значение задаёт сама запись NPC/движок (ванильные фракции), либо запись идёт через список "
             "(FormList, `SaveFactions.json`) или переменную — разобрать вручную при переносе модуля.")
    L.append("")
    L.append(", ".join("%s (%d)" % (name(e), sum(e["by_sig"].values())) for e in nowriter))
    L.append("")
    unused = sorted([e for e in facts if not sum(e["by_sig"].values())], key=lambda e: e["form"].get("edid") or "")
    L.append("### 2b. Фракции, которые скрипты пишут, но ни одно условие не читает (%d)" % len(unused))
    L.append("")
    L.append("Кандидаты на «хранить только числом в реестре» (их читает только Papyrus DoM). Проверять по коду "
             "перед тем, как выбросить: часть читается скриптами как хранилище.")
    L.append("")
    L.append(", ".join(name(e) for e in unused))
    L.append("")

    globs = sorted([e for e in forms.values() if e["form"]["sig"] == "GLOB"],
                   key=lambda e: -sum(e["by_sig"].values()))
    L.append("## 3. Глобалы (%d)" % len(globs))
    L.append("")
    L.append("| Глобал | INFO | PACK | Проч. | Как проверяется | Кто пишет |")
    L.append("|---|---:|---:|---:|---|---|")
    for e in globs:
        i, p, o = sig_counts(e)
        L.append("| %s | %d | %d | %d | %s | %s |" % (name(e), i, p, o, tests_txt(e), writers_txt(e)))
    L.append("")
    L.append("## 4. Условия, читающие переменные Papyrus (`GetVMQuestVariable` / `GetVMScriptVariable`)")
    L.append("")
    L.append("Движок читает свойство прямо из скрипта квеста. В заглушке это свойство обязано остаться настоящим "
             "(`Conditional`) и обновляться из DLL — иначе реплика перестанет выбираться.")
    L.append("")
    L.append("| Функция | Квест | Переменная | Условий |")
    L.append("|---|---|---|---:|")
    for (fn, q, var), n in vm_vars.most_common():
        L.append("| %s | `%s` | `%s` | %d |" % (fn, q, var, n))
    L.append("")
    L.append("## 5. Условия по стадиям и состоянию квестов")
    L.append("")
    L.append("| Квест | Проверки |")
    L.append("|---|---|")
    for q, c in sorted(stage_tests.items(), key=lambda kv: -sum(kv[1].values())):
        L.append("| `%s` | %s |" % (q, ", ".join("%s ×%d" % kv for kv in c.most_common(8))))
    L.append("")
    others = sorted([e for e in forms.values() if e["form"]["sig"] not in ("FACT", "GLOB", "QUST")
                     and sum(e["by_sig"].values())], key=lambda e: (e["form"]["sig"] or "", -sum(e["by_sig"].values())))
    L.append("## 6. Прочие формы в условиях (%d)" % len(others))
    L.append("")
    L.append("| Тип | Форма | Условий | Как проверяется |")
    L.append("|---|---|---:|---|")
    for e in others:
        L.append("| %s | %s | %d | %s |" % (e["form"]["sig"], name(e), sum(e["by_sig"].values()), tests_txt(e, 2)))
    L.append("")
    L.append("## 7. Функции, которые пишут фракцию из переменной (нельзя привязать автоматически)")
    L.append("")
    L.append("Здесь фракция приходит аргументом, из массива или из списка. Топ по числу таких строк:")
    L.append("")
    L.append(", ".join("`%s` %d" % kv for kv in generic_writers.most_common(40)))
    L.append("")
    with open(os.path.join(project, "docs", "dialogue-conditions.md"), "w", encoding="utf-8", newline="\n") as fh:
        fh.write("\n".join(L))
    print("conditions", total, "forms", len(forms), "factions used", len(used), "no writer", len(nowriter),
          "written-only factions", len(unused), "globals", len(globs), "helpers", len(helper_writers))
    print("vm vars", len(vm_vars), "stage quests", len(stage_tests))


if __name__ == "__main__":
    main()
