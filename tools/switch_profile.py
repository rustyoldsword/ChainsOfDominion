"""Switch the MO2 profile from the old Diary of Mine stack to Chains of Dominion (or back).

Usage: python -I tools\\switch_profile.py            dry run: prints what would change, writes nothing
       python -I tools\\switch_profile.py --apply    backs up the profile lists, then writes them
       python -I tools\\switch_profile.py --revert   puts the newest backup made by --apply back

Refuses while ModOrganizer.exe or SkyrimSE.exe runs (MO2 rewrites these lists; project rule 3.6).
What --apply does, in profiles\\Default:
  modlist.txt  - old stack off: Diary Of Mine, Diary Of Mine - Patches, Diary Of Mine Framework (+ its fix folders);
                 PAH Diary Of Mine (8.5.6f: master, voice, meshes, animations) on, moved to where Diary Of Mine was;
                 Chains of Dominion on, directly above PAH Diary Of Mine (standalone mod next to its content, never under
                 the "My patches" separator; it must win the script conflict). Running --apply again only moves it there.
  plugins.txt  - DOMFarmhands.esp and DOMSBC.esp (new in 8.5.6f, optional add-ons) are listed INACTIVE, so MO2 does
                 not switch them on by itself; DiaryOfMine.esm stays where it is.
"""
import datetime
import glob
import os
import shutil
import subprocess
import sys

MO2 = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
PROFILE = os.path.join(MO2, "profiles", "Default")
BACKUPS = os.path.join(MO2, "work", "backups")
FILES = ("modlist.txt", "plugins.txt", "loadorder.txt")
OLD = ["Diary Of Mine Framework", "Diary Of Mine - Patches", "Diary Of Mine", "Diary Of Mine Framework 0.10.0 - Escape Dialogue Fix",
       "Diary Of Mine Framework 0.11.0 - Audit Fixes", "Diary Of Mine - Abduction Follower Fix"]
CONTENT = "PAH Diary Of Mine"
OURS = "Chains of Dominion"
OPTIONAL_PLUGINS = ["DOMFarmhands.esp", "DOMSBC.esp"]


def running(name):
    out = subprocess.run(["tasklist", "/FI", "IMAGENAME eq " + name], capture_output=True, text=True).stdout
    return name.lower() in out.lower()


def read(name):
    with open(os.path.join(PROFILE, name), encoding="utf-8-sig", newline="") as fh:
        text = fh.read()
    eol = "\r\n" if "\r\n" in text else "\n"
    return [line for line in text.split(eol)], eol


def write(name, lines, eol):
    with open(os.path.join(PROFILE, name), "w", encoding="utf-8", newline="") as fh:
        fh.write(eol.join(lines))


def plan():
    lines, eol = read("modlist.txt")
    names = [line[1:] if line[:1] in "+-*" else None for line in lines]
    changes = []

    def index(name):
        return names.index(name) if name in names else -1

    for folder in (CONTENT, OURS):
        if not os.path.isdir(os.path.join(MO2, "mods", folder)):
            sys.exit("mods\\%s does not exist" % folder)
    anchor_content = index("Diary Of Mine")
    anchor_ours = index("Diary Of Mine Framework")
    if anchor_content < 0 or anchor_ours < 0:
        sys.exit("the old Diary of Mine entries were not found in modlist.txt - nothing to switch")
    out = list(lines)
    for name in OLD:
        i = index(name)
        if i >= 0 and out[i].startswith("+"):
            out[i] = "-" + name
            changes.append("off: " + name)
    # remove the two movable entries from where they are, then insert them at the anchors (anchors by name: stable)
    for name in (CONTENT, OURS):
        out = [line for line in out if line[1:] != name or line[:1] not in "+-"]
    pos = next(i for i, line in enumerate(out) if line[1:] == "Diary Of Mine")
    out.insert(pos, "+" + CONTENT)
    changes.append("on:  %s, directly above 'Diary Of Mine' (same place in the conflict order)" % CONTENT)
    # a standalone mod, not one of the owner's patches: it sits right above the content it runs (and wins its scripts)
    pos = next(i for i, line in enumerate(out) if line[1:] == CONTENT)
    out.insert(pos, "+" + OURS)
    changes.append("on:  %s, directly above '%s' (standalone, next to the content it runs; wins every script of it)" % (OURS, CONTENT))
    if next(i for i, line in enumerate(out) if line[1:] == OURS) > next(i for i, line in enumerate(out) if line[1:] == CONTENT):
        sys.exit("unexpected order: %s would lose to %s" % (OURS, CONTENT))

    plugins, peol = read("plugins.txt")
    known = {p.lstrip("*").lower() for p in plugins}
    pout = list(plugins)
    for plugin in OPTIONAL_PLUGINS:
        if plugin.lower() not in known:
            while pout and pout[-1] == "":
                pout.pop()
            pout.append(plugin)
            pout.append("")
            changes.append("plugins.txt: %s listed inactive (optional add-on of 8.5.6f)" % plugin)
    active = "*diaryofmine.esm" in {p.lower() for p in plugins}
    changes.append("plugins.txt: DiaryOfMine.esm is %s" % ("active - unchanged" if active else "NOT ACTIVE - enable it in MO2"))
    return (out, eol), (pout, peol), changes


def main():
    if "--revert" in sys.argv:
        if running("ModOrganizer.exe") or running("SkyrimSE.exe"):
            sys.exit("close Mod Organizer and Skyrim first")
        # the newest backup taken while the OLD stack was still on (a later --apply only moves our entry, its backup
        # already holds the switched profile)
        candidates = []
        for folder in sorted(glob.glob(os.path.join(BACKUPS, "profile_*_chains_of_dominion"))):
            try:
                with open(os.path.join(folder, "modlist.txt"), encoding="utf-8-sig") as fh:
                    if "+Diary Of Mine" in fh.read().splitlines():
                        candidates.append(folder)
            except OSError:
                continue
        if not candidates:
            sys.exit("no backup with the old Diary of Mine stack switched on was found")
        for name in FILES:
            src = os.path.join(candidates[-1], name)
            if os.path.isfile(src):
                shutil.copy2(src, os.path.join(PROFILE, name))
        print("profile lists restored from", candidates[-1])
        return
    (modlist, eol), (plugins, peol), changes = plan()
    for c in changes:
        print(c)
    if "--apply" not in sys.argv:
        print("dry run - nothing written. Add --apply to switch.")
        return
    if running("ModOrganizer.exe") or running("SkyrimSE.exe"):
        sys.exit("close Mod Organizer and Skyrim first - nothing written")
    stamp = datetime.datetime.now().strftime("%Y-%m-%d_%H%M%S")
    backup = os.path.join(BACKUPS, "profile_%s_chains_of_dominion" % stamp)
    os.makedirs(backup)
    for name in FILES:
        shutil.copy2(os.path.join(PROFILE, name), backup)
    write("modlist.txt", modlist, eol)
    write("plugins.txt", plugins, peol)
    print("applied. Backup of the profile lists:", backup)


if __name__ == "__main__":
    main()
