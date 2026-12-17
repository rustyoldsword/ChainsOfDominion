r"""Build the icons of CoD's options in Acheron's Hunter's Pride menu (Enslave, Tie Up, Prosthetics, Regrow, Cut).

Acheron.AddOption takes an icon path relative to Interface\Acheron; without one the menu shows "NO IMG".
The icons are our own panel icons (Interface\ChainsOfDominion\icons\*.png), the same ones CoD's knocked-out menu
shows for these actions, converted to uncompressed RGBA DDS without mips (the format Acheron - Simple Recover ships).

Writes assets\data\Interface\Acheron\cod_<name>.dds (a Data tree that tools\deploy.py copies into the mod).
The names must match the icon paths in src\legacy\AcheronBridge.cpp. Rerunnable: same output every run.
usage: python -I tools\gen_acheron_icons.py
"""
import os
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MO2 = os.path.dirname(os.path.dirname(ROOT))
ICONS = os.path.join(MO2, "mods", "Diary Of Mine Framework", "Interface", "DiaryOfMineFramework", "icons")
OUT = os.path.join(ROOT, "assets", "data", "Interface", "Acheron")
TEXCONV = os.path.join(MO2, "work", "AtelierTexBridge", "app", "bin", "texconv.exe")

# shipped name -> panel icon it is made from
ICON_FOR = {
    "cod_enslave": "chains",
    "cod_tieup": "cmd_tie",
    "cod_prosthetics": "amp_fit",
    "cod_regrow": "amp_heal",
    "cod_cutlimb": "amp_arm_l_2",
}


def main() -> None:
    missing = [p for p in ICON_FOR.values() if not os.path.isfile(os.path.join(ICONS, p + ".png"))]
    if missing or not os.path.isfile(TEXCONV):
        sys.exit("missing: %s" % (missing or TEXCONV))
    os.makedirs(OUT, exist_ok=True)
    work = tempfile.mkdtemp(prefix="acheron_icons_")
    try:
        for name, src in ICON_FOR.items():
            shutil.copyfile(os.path.join(ICONS, src + ".png"), os.path.join(work, name + ".png"))
        # texconv takes plain names from its working folder (full paths from Git Bash fail with 8007007b)
        done = subprocess.run([TEXCONV, "-nologo", "-y", "-f", "B8G8R8A8_UNORM", "-m", "1", "-o", "."]
                              + [n + ".png" for n in ICON_FOR], cwd=work, capture_output=True, text=True)
        if done.returncode != 0 or "FAILED" in done.stdout:
            sys.exit("texconv failed\n%s%s" % (done.stdout[-2000:], done.stderr[-2000:]))
        for name in ICON_FOR:
            shutil.copyfile(os.path.join(work, name + ".DDS"), os.path.join(OUT, name + ".dds"))
    finally:
        shutil.rmtree(work, ignore_errors=True)
    print(OUT, sorted(os.listdir(OUT)))


if __name__ == "__main__":
    main()
