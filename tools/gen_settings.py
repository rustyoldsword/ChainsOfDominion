"""Generate data/settings-schema.json from the phase-0 settings inventory.

Usage: python -I gen_settings.py <project folder> <upstream version>
Reads inventory/settings.json (tools/mcm_inventory.py), data/forms.json (tools/gen_forms.py) and
inventory/esm-forms.json. One entry per persisted Diary of Mine setting: the key stays DoM's own Settings.json key,
so a player's old settings file can be imported and the C++ reads a value by the name the original code used.
"""
import json
import os
import re
import sys

# settings of features this mod does not have: kept in the schema (so an imported file is not "unknown"), hidden
DROPPED = {
    "cloneuniquemode": "no clones: the captive stays the same NPC",
    "clonespawnmode": "no clones: the captive stays the same NPC",
    "renametoggle": "no clones: nobody is renamed at capture",
    "settransfernodetoggle": "no clones: nothing to transfer",
    "setobodypresettogglef": "no clones: nothing to transfer",
    "setobodypresettogglem": "no clones: nothing to transfer",
}


# settings whose value conditions read through a global that the MCM set by hand (not through the load code), and
# defaults this mod changes on purpose
GLOBAL_OVERRIDES = {
    # the "Abduct [DoM]" / "Recruit (DoM)" activation choices on a downed NPC duplicate the abduction key:
    # off by default (owner's decision, old framework 0.16.1); the menu turns them on
    "activatecombatabduction": ("DOM_ActivateCombatAbduction", 0),
    "activatecombatrecruit": ("DOM_ActivateCombatRecruit", 0),
    # DOM_MCM DoGenderPage 4645 / 6966: the topic toggles are mirrored into the globals 79 / 105 INFOs read; without the
    # link the menu toggles changed nothing in the dialogue (16.12). DoM defaults.
    "oppositesextoggle": ("DOM_OppositeSexTopics", 1),
    "samesextoggle": ("DOM_SameSexTopics", 0),
}

# "Activate" toggles that DOM_MCM mirrored by hand into a "Deactivate" global (OnOptionSelect 5138, 5684, 5689):
# the global holds the opposite of the toggle. Value = the toggle's default here.
INVERTED_GLOBALS = {
    # owner 07.12: "Let's have a serious chat" on every NPC is off by default (DoM: on)
    "activatedialoguefornpc": ("DOM_DeactivateDialogueForNPC", 0),
    "activatedialoguefollow": ("DOM_DeactivateDialogueFollow", 1),
    "activatedialoguefordom": ("DOM_DeactivateDialogueForDOM", 1),
}

# plain defaults this mod changes on purpose (no global involved)
DEFAULT_OVERRIDES = {
    # owner 26.11: untying a slave takes the ropes off - cuffs and gag go with it (DoM: both off)
    "removecuffstoggle": 1,
    "removegagtoggle": 1,
    # owner 07.12: the player's ledger is not handed out on its own (not immersive); the menu turns it on
    "playerledgertoggle": 0,
    # owner 18.12: a captured bandit / necromancer leaves its enemy faction, or soldiers and guards keep attacking the
    # slave (DoM: off)
    "cleanextrafaction": 1,
}


# MCM options DoM kept only in a DOM_Core property and never wrote to Settings.json (no persisted key): they are still
# settings of DoM's menu and the port reads them, so they get an entry under the property's own name. state -> key.
UNPERSISTED_OPTIONS = {
    # DOM_Core 381 "int Property MaxNumberOfFriends = 5", slider DOM_MCM 1280-1293 / 3679 (Personality, 0-16 step 1);
    # read by DOM_Actor.TryMakeFriend (ActorExtras.cpp). Without the entry it read as 0 and a slave had 1 friend.
    "PUN_MaxNumberOfFriends": "MaxNumberOfFriends",
}


def number(text):
    if text is None:
        return None
    t = str(text).strip()
    m = re.match(r"^-?\d+(\.\d+)?$", t)
    if m:
        return float(t) if "." in t else int(t)
    if t.lower() in ("true", "false"):
        return 1 if t.lower() == "true" else 0
    return None


def main():
    project, version = sys.argv[1], sys.argv[2]
    with open(os.path.join(project, "inventory", "settings.json"), encoding="utf-8") as fh:
        inv = json.load(fh)
    with open(os.path.join(project, "data", "forms.json"), encoding="utf-8") as fh:
        forms = json.load(fh)
    with open(os.path.join(project, "inventory", "esm-forms.json"), encoding="utf-8") as fh:
        esm = json.load(fh)

    by_id = {}
    for plugin, d in forms["forms"].items():
        for edid, fid in d.items():
            by_id[(plugin, fid)] = edid
    mcm_bind = {}
    for script, props in forms["bindings"].items():
        if script.lower() == "dom_mcm":  # script names in VMAD are case-insensitive
            mcm_bind = {k.lower(): v for k, v in props.items()}

    def global_of(member):
        b = mcm_bind.get((member or "").lower())
        if isinstance(b, list) and len(b) >= 2:
            edid = by_id.get((b[0], b[1]))
            rec = esm.get("%s|%s" % (b[0], b[1]), {})
            if rec.get("sig") == "GLOB":
                return edid, rec.get("value")
        return None, None

    first_option = {}
    for o in inv["options"]:
        for k in o.get("keys", []):
            first_option.setdefault(k, o)

    persisted = list(inv["persisted"])
    for o in inv["options"]:
        key = UNPERSISTED_OPTIONS.get(o.get("state") or "")
        if key and key.lower() not in first_option:
            first_option[key.lower()] = o
            d = number(o.get("default"))
            persisted.append({"key": key, "type": "float" if isinstance(d, float) and d != int(d) else "int",
                              "default": str(int(d)) if isinstance(d, float) and d == int(d) else o.get("default"),
                              "backing": o.get("backing") or {}})

    out = []
    for p in persisted:
        key = p["key"]
        if "<N>" in key:
            continue  # per-kink filter loops: handled by the kink module, not a plain setting
        low = key.lower()
        o = first_option.get(low)
        kind = o["kind"] if o else None
        backing = p.get("backing") or {}
        default = number(p.get("default"))
        glob, glob_value = (None, None)
        if backing.get("owner") == "GlobalVariable":
            glob, glob_value = global_of(backing.get("member"))
        entry = {"key": key, "page": (o or {}).get("page") or "Hidden", "section": (o or {}).get("section") or "",
                 "label": (o or {}).get("label") or key, "info": ((o or {}).get("info") or "").strip('"'),
                 "owner": backing.get("owner"), "member": backing.get("member")}
        if kind == "toggle":
            entry["type"] = "bool"
        elif kind == "keymap":
            entry["type"] = "key"
        elif kind == "input" or p.get("type") == "string":
            entry["type"] = "string"
        elif kind == "color":
            entry["type"] = "color"
        elif p.get("type") == "float":
            entry["type"] = "float"
        else:
            entry["type"] = "int"
        if o and o.get("range"):
            parts = [number(x) for x in o["range"].split(",")]
            if len(parts) == 2 and None not in parts:
                entry["min"], entry["max"] = parts
            step = number(o.get("interval"))
            if step:
                entry["step"] = step
            slider_default = number(o.get("default"))
            if default is None and slider_default is not None:
                default = slider_default
        if glob:
            entry["global"] = glob
            # the global itself is what conditions read: its plugin value is the real default
            if glob_value is not None:
                default = glob_value
        if entry["type"] == "string":
            d = p.get("default")
            entry["default"] = d.strip('"') if isinstance(d, str) and d.startswith('"') else ""
        else:
            entry["default"] = default if default is not None else 0
        if low in GLOBAL_OVERRIDES:
            entry["global"], entry["default"] = GLOBAL_OVERRIDES[low]
        if low in INVERTED_GLOBALS:
            entry["global"], entry["default"] = INVERTED_GLOBALS[low]
            entry["invert"] = True
        if low in DEFAULT_OVERRIDES:
            entry["default"] = DEFAULT_OVERRIDES[low]
        if low in DROPPED:
            entry["dropped"] = DROPPED[low]
        out.append(entry)

    pages = []
    for e in out:
        if e["page"] not in pages:
            pages.append(e["page"])
    path = os.path.join(project, "data", "settings-schema.json")
    with open(path, "w", encoding="utf-8", newline="\n") as fh:
        json.dump({"upstream": version, "pages": pages, "settings": out}, fh, ensure_ascii=False, indent=0)
    types = {}
    for e in out:
        types[e["type"]] = types.get(e["type"], 0) + 1
    print("settings:", len(out), types, "pages:", len(pages), "global-backed:", sum(1 for e in out if e.get("global")),
          "dropped:", sum(1 for e in out if e.get("dropped")))


if __name__ == "__main__":
    main()
