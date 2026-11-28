"""Generate src/MindShims.cpp: one Shim handler per DOM_Mind native that has a C++ member of the same name.

Usage: python -I tools/gen_mind_shims.py   (rerun after a member is added to MindState.h or the shim table changes)
"""
import json, re, sys
import os
ROOT = sys.argv[1] if len(sys.argv) > 1 else os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
hdr = open(os.path.join(ROOT, "src", "MindState.h"), encoding="utf-8").read()
for inl in ("MindMoods.inl", "MindChances.inl", "MindTraining.inl", "MindInteract.inl", "MindLife.inl", "MindSex.inl"):
    hdr += open(os.path.join(ROOT, "src", inl), encoding="utf-8").read()
body = hdr[hdr.index("// ----- part: core (Mind.cpp) -----"):]
methods = {}
decl = re.compile(r'^\s*(?:\[\[nodiscard\]\]\s*)?([\w:<>\*&]+(?:\s*\*)?)\s+(\w+)\((.*?)\)\s*(?:const)?\s*(?:\{.*\})?;?\s*(?://.*)?$')
for line in body.split("\n"):
    m = decl.match(line)
    if not m:
        continue
    ret, name, params = m.groups()
    if ret in ("return",):
        continue
    ps = []
    for p in [x.strip() for x in params.split(",") if x.strip()]:
        p = re.sub(r'\s*=.*$', '', p)
        t = p.rsplit(" ", 1)[0].strip()
        ps.append(t)
    methods.setdefault(name.lower(), []).append((ret.strip(), name, ps))
table = json.load(open(os.path.join(ROOT, "data", "shim-table.json"), encoding="utf-8"))
fns = next(s for s in table["scripts"] if s["name"] == "DOM_Mind")["functions"]
CT = {"int": ("std::int32_t", "int"), "float": ("float", "float"), "bool": ("bool", "bool"), "string": ("std::string", "std::string")}
VT = {"int": "std::int32_t", "float": "float", "string": "std::string"}  # Papyrus arrays as vectors (bool[] stays unhandled)
# array property getters: the field itself, copied (a script that writes into the returned array changes only its copy)
ARRAY_FIELDS = {"hexaco_traits": ("float", "HEXACO_Traits"), "hexaco_base": ("float", "HEXACO_Base"), "hexaco_facets": ("float", "HEXACO_Facets"),
    "hexaco_inversefacets": ("float", "HEXACO_InverseFacets"), "training_stats": ("float", "TRAINING_Stats"), "training_virginity": ("std::int32_t", "TRAINING_Virginity"),
    "training_counter": ("std::int32_t", "TRAINING_Counter"), "next_punishment_reason_slot": ("std::int32_t", "next_punishment_reason_slot_"),
    "next_praise_reason_slot": ("std::int32_t", "next_praise_reason_slot_"), "hidden_kinks_slot": ("std::int32_t", "hidden_kinks_slot"),
    "known_kinks_slot": ("std::int32_t", "known_kinks_slot"), "effect_kinks_slot": ("float", "effect_kinks_slot"), "before_training": ("float", "before_training")}
# the memory_abuse_* getters are Diary.cpp's (the one memory store)
SKIP = {"maketcry", "makecry", "tryremovetears"}  # Bridges.cpp owns them
QUIET = {"onupdate", "onupdategametime", "onload", "onbootstrap", "afterassign", "beforeclear",
    "migratecounters", "migratehexaco", "resetactorref"}  # no save migration (new game only); akRef is bound natively
out, quiet, skipped = [], [], []
for f in fns:
    src, kind = f["source"], f["kind"]
    lname = src.lower()
    if kind == "event" or lname in QUIET:
        if lname in QUIET:
            quiet.append(src)
        continue
    if lname in SKIP:
        continue
    key = ("set_" + lname) if kind == "setter" else lname
    if kind == "getter" and lname in ARRAY_FIELDS:
        vt, field = ARRAY_FIELDS[lname]
        out.append(f'		M("get:{src}", [](C& c) {{ if (auto* m = Self(c)) {{ c.Return(std::vector<{vt}>(m->{field}.begin(), m->{field}.end())); }} }});')
        continue
    cands = methods.get(key)
    if not cands:
        skipped.append(src + "/" + kind); continue
    ret, cname, cps = cands[0]
    # parameters
    args, ok = [], True
    if len(f["params"]) != len(cps):
        skipped.append(src + " (params)"); continue
    for i, (p, ct) in enumerate(zip(f["params"], cps)):
        t = p
        if t["array"]:
            if t["type"] in VT and "vector" in ct:
                args.append(f"c.Arg<std::vector<{VT[t['type']]}>>({i})")
                continue
            ok = False; break
        if t["type"] in CT:
            args.append(f"c.Arg<{CT[t['type']][0]}>({i})")
        elif t["type"] == "object" and t["native_class"] == "Actor" and "Actor" in ct and "Mind" not in ct:
            args.append(f"c.Arg<RE::Actor*>({i})")
        elif t["type"] == "object" and t["native_class"] == "Faction" and "TESFaction" in ct:
            args.append(f"c.Arg<RE::TESFaction*>({i})")
        elif t["type"] == "object" and t["native_class"] == "Form" and "TESForm" in ct:
            args.append(f"c.Arg<RE::TESForm*>({i})")
        elif t["type"] == "object" and t["class"] in ("DOM_Actor", "DOM_Mind") and "RE::Actor" in ct:
            args.append(f"ScriptActor(c, {i})")  # the actor in the alias the script object sits on
        elif t["type"] == "object" and t["class"] in ("DOM_Actor", "DOM_Mind") and ct.startswith("Mind"):
            args.append(f"Other(c, {i})")
        else:
            ok = False; break
    if not ok:
        skipped.append(src + " (types)"); continue
    call = f"m->{cname}({', '.join(args)})"
    rt = f["returns"]
    accessor = ("get:" if kind == "getter" else "set:" if kind == "setter" else "") + src
    if rt["type"] == "none" or kind == "setter":
        line = f'M("{accessor}", [](C& c) {{ if (auto* m = Self(c)) {{ {call}; }} }});'
    elif rt["array"]:
        if rt["type"] in VT and "vector" in ret:
            line = f'M("{accessor}", [](C& c) {{ if (auto* m = Self(c)) {{ c.Return(std::vector<{VT[rt["type"]]}>({call})); }} }});'
        else:
            skipped.append(src + " (array return)"); continue
    elif ret == "Mood":
        line = f'M("{accessor}", [](C& c) {{ if (auto* m = Self(c)) {{ c.Return(std::string(MoodName({call}))); }} }});'
    elif rt["type"] in CT:
        line = f'M("{accessor}", [](C& c) {{ if (auto* m = Self(c)) {{ c.Return(static_cast<{CT[rt["type"]][0]}>({call})); }} }});'
    else:
        skipped.append(src + " (return)"); continue
    out.append("\t\t" + line)
src = '''#include "Mind.h"
#include "MindState.h"

#include "Shim.h"

// The DOM_Mind natives of the shim table that have a member of the same name in Mind: generated from MindState.h and
// data/shim-table.json (one line per native; property accessors as get:/set:). A captive without a mind answers the
// type's default. MakeCry / TryRemoveTears stay with Bridges.cpp. Not handled here: handleOnSexStart (Sex.cpp: its
// argument is a SexLab controller), the scene events (Sex.cpp's mod event sink) and the bool[] property getters. The
// memory_abuse_* getters are Diary.cpp's (the one memory store; gen_mind_shims.py must not list them in ARRAY_FIELDS).
namespace CoD::Mind
{
	namespace
	{
		Mind* Self(Shim::Call& a_call) { return Find(a_call.SelfActor()); }

		// a DOM_Actor / DOM_Mind argument: the actor in the alias the script object sits on
		RE::Actor* ScriptActor(Shim::Call& a_call, std::size_t a_index)
		{
			auto& var = a_call.ArgVar(a_index);
			if (!var.IsObject()) {
				return nullptr;
			}
			auto  object = var.GetObject();
			auto* policy = a_call.vm.GetObjectHandlePolicy();
			if (!object || !policy) {
				return nullptr;
			}
			auto* alias = static_cast<RE::BGSRefAlias*>(policy->GetObjectForHandle(RE::BGSRefAlias::VMTYPEID, object->GetHandle()));
			return alias ? alias->GetActorReference() : nullptr;
		}

		Mind* Other(Shim::Call& a_call, std::size_t a_index) { return Find(ScriptActor(a_call, a_index)); }
	}

	void Define()
	{
		using C = Shim::Call;
		// the alias's own events are driven natively: AfterAssign / BeforeClear by Captivity, OnUpdate /
		// OnUpdateGameTime by Mind::Tick; OnLoad / OnBootstrap have nothing left to do
'''
for q in quiet:
    src += f'\t\tShim::Quiet("DOM_Mind", "{q}");\n'
src += '''		const auto M = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Mind", a_fn, std::move(a_handler)); };
'''
src += "\n".join(out) + "\n\t}\n}\n"
open(os.path.join(ROOT, "src", "MindShims.cpp"), "w", encoding="utf-8", newline="\n").write(src)
print("handlers", len(out), "quiet", len(quiet), "skipped", len(skipped))
print(" ".join(skipped))
