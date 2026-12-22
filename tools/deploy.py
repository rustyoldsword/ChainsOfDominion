"""Assemble the MO2 mod folder "Chains of Dominion" from the build outputs. Idempotent: rerun after every build.

Usage: python -I tools\\deploy.py [--check-only]
- refuses while SkyrimSE.exe runs (its DLL and scripts are locked);
- backs up a DLL it is about to replace into work\\backups\\ChainsOfDominion_<date>;
- privacy check of everything it ships (DLL strings in ASCII and UTF-16, pex, json): must find none of the markers;
- prints MD5 of the installed DLL and the file counts. Never touches MO2's profile files.
"""
import datetime
import hashlib
import os
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MO2 = os.path.dirname(os.path.dirname(ROOT))
MOD = os.path.join(MO2, "mods", "Chains of Dominion")
OLD_FRAMEWORK = os.path.join(MO2, "mods", "Diary Of Mine Framework")
# strings that must never ship (build machine names, local paths): one per line in tools\leak_patterns.txt (not published)
_PATTERNS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "leak_patterns.txt")
MARKERS = [line.strip().encode("ascii") for line in open(_PATTERNS, encoding="ascii").read().splitlines()
           if line.strip()] if os.path.isfile(_PATTERNS) else []


def md5(path):
    h = hashlib.md5()
    with open(path, "rb") as fh:
        for chunk in iter(lambda: fh.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest().upper()


def game_running():
    out = subprocess.run(["tasklist", "/FI", "IMAGENAME eq SkyrimSE.exe"], capture_output=True, text=True).stdout
    return "SkyrimSE.exe" in out


def newest_dll():
    best = None
    for base, _dirs, files in os.walk(os.path.join(ROOT, "build")):
        for f in files:
            if f == "ChainsOfDominion.dll":
                p = os.path.join(base, f)
                if best is None or os.path.getmtime(p) > os.path.getmtime(best):
                    best = p
    return best


def leaks(path):
    with open(path, "rb") as fh:
        data = fh.read()
    low = data.lower()
    found = []
    for m in MARKERS:
        wide = m.decode("ascii").encode("utf-16-le")
        if m.lower() in low or wide.lower() in low:
            found.append(m.decode("ascii"))
    return found


def copy(src, dst):
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    if os.path.isfile(dst) and md5(src) == md5(dst):
        return False
    shutil.copy2(src, dst)
    return True


def main():
    check_only = "--check-only" in sys.argv
    dll = newest_dll()
    if not dll:
        sys.exit("no ChainsOfDominion.dll under build\\ - run tools\\build.ps1 first")
    pex_dir = os.path.join(ROOT, "shims", "pex")
    pex = sorted(f for f in os.listdir(pex_dir) if f.lower().endswith(".pex")) if os.path.isdir(pex_dir) else []
    data = ["shim-table.json", "forms.json", "settings-schema.json", "anchors.json"]

    # mandatory static checks: a failure installs nothing (check_runtime covers what the owner met in game on 19.12)
    for script in ("check_handlers.py", "check_runtime.py"):
        r = subprocess.run([sys.executable, "-I", os.path.join(ROOT, "tools", script)], capture_output=True, text=True)
        if r.returncode != 0:
            print(r.stdout[-6000:], r.stderr[-2000:])
            sys.exit("%s failed - nothing was installed" % script)
        print("%s: OK" % script)

    bad = {}
    for p in [dll] + [os.path.join(pex_dir, f) for f in pex] + [os.path.join(ROOT, "data", f) for f in data]:
        hit = leaks(p)
        if hit:
            bad[p] = hit
    if bad:
        for p, hit in list(bad.items())[:20]:
            print("PRIVACY LEAK", os.path.relpath(p, ROOT), hit)
        sys.exit("privacy check failed: %d file(s) - nothing was installed" % len(bad))
    print("privacy check: 0 hits in the DLL, %d pex, %d data files" % (len(pex), len(data)))
    if check_only:
        return
    if game_running():
        sys.exit("SkyrimSE.exe is running - install after the game is closed")

    target_dll = os.path.join(MOD, "SKSE", "Plugins", "ChainsOfDominion.dll")
    if os.path.isfile(target_dll) and md5(target_dll) != md5(dll):
        stamp = datetime.datetime.now().strftime("%Y-%m-%d_%H%M%S")
        backup = os.path.join(MO2, "work", "backups", "ChainsOfDominion_" + stamp)
        os.makedirs(backup, exist_ok=True)
        shutil.copy2(target_dll, backup)
        print("backup of the replaced DLL:", backup)
    changed = 0
    changed += copy(dll, target_dll)
    for f in data:
        changed += copy(os.path.join(ROOT, "data", f), os.path.join(MOD, "SKSE", "Plugins", "ChainsOfDominion", f))
    for f in pex:
        changed += copy(os.path.join(pex_dir, f), os.path.join(MOD, "Scripts", f))
    # stale scripts from an earlier generator run
    scripts_dir = os.path.join(MOD, "Scripts")
    stale = [f for f in os.listdir(scripts_dir) if f.lower().endswith(".pex") and f not in pex] if os.path.isdir(scripts_dir) else []
    for f in stale:
        os.remove(os.path.join(scripts_dir, f))
    # our own struggle voice clips (made for the old framework), copied once
    sounds = os.path.join(OLD_FRAMEWORK, "Sound", "fx", "DiaryOfMine", "Struggle")
    dst_sounds = os.path.join(MOD, "Sound", "fx", "DiaryOfMine", "Struggle")
    if os.path.isdir(sounds) and not os.path.isdir(dst_sounds):
        shutil.copytree(sounds, dst_sounds)
        changed += 1
    # our own UI assets made for the old framework: the slave panel's icons and its font (copied when missing or changed)
    assets = [(os.path.join(OLD_FRAMEWORK, "Interface", "DiaryOfMineFramework", "icons"), os.path.join(MOD, "Interface", "ChainsOfDominion", "icons")),
              (os.path.join(OLD_FRAMEWORK, "SKSE", "Plugins", "Fonts"), os.path.join(MOD, "SKSE", "Plugins", "Fonts"))]
    for src_dir, dst_dir in assets:
        if not os.path.isdir(src_dir):
            print("  WARNING: asset folder missing:", src_dir)
            continue
        for f in sorted(os.listdir(src_dir)):
            src_file = os.path.join(src_dir, f)
            if os.path.isfile(src_file):
                if leaks(src_file):
                    sys.exit("privacy check failed in asset " + src_file)
                changed += copy(src_file, os.path.join(dst_dir, f))
    # our own Data files made by tools (assets\data is a Data tree: red eyes tattoos from tools\gen_red_eyes.py)
    data_tree = os.path.join(ROOT, "assets", "data")
    for base, _dirs, names in os.walk(data_tree):
        for f in names:
            src_file = os.path.join(base, f)
            if leaks(src_file):
                sys.exit("privacy check failed in asset " + src_file)
            changed += copy(src_file, os.path.join(MOD, os.path.relpath(src_file, data_tree)))
    readme = os.path.join(ROOT, "docs", "Chains of Dominion__README.md")
    if os.path.isfile(readme):
        changed += copy(readme, os.path.join(MOD, "docs", "Chains of Dominion__README.md"))
    print("installed to", MOD)
    print("  DLL MD5 build %s / installed %s" % (md5(dll), md5(target_dll)))
    print("  %d script(s), %d stale removed, %d file(s) changed this run" % (len(pex), len(stale), changed))


if __name__ == "__main__":
    main()
