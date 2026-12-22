r"""Generate CoD "red eyes" face tattoos: reddened, swollen-looking lids after crying, with no tear streaks.

The tears themselves come from Lacrima; these tattoos only add the redness around the eyes. Drawn procedurally
(our own texture), placed on the vanilla female/male head UV that SlaveTats' Face area uses. The lid positions
were measured on that UV (eye centres at about (188, 190) and (309, 190) of 512).

Builds the shipped files under assets\data (a Data tree that tools\deploy.py copies into the mod):
  textures\actors\character\slavetats\ChainsOfDominion.json        section CoDRedEyes, "Red Eyes 1".."Red Eyes 3"
  textures\actors\character\slavetats\CoDRedEyes\red_eyes_N.dds     vanilla / CBBE / HPH head UV
  textures\actors\character\slavetats\UBE\CoDRedEyes\red_eyes_N.dds UBE head UV (SlaveTats NG ++ picks it for UBE races)
The UBE copy is the same texture moved onto the UBE head by work\UBE_tex_convert\remap.py (coordinate remap, colour
and alpha kept). Rerunnable: same output every run.
usage: python gen_red_eyes.py [size]
"""
import json
import math
import os
import shutil
import subprocess
import sys
import tempfile

from PIL import Image, ImageFilter

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MO2 = os.path.dirname(os.path.dirname(ROOT))
TATS = os.path.join(ROOT, "assets", "data", "textures", "actors", "character", "slavetats")
TEXCONV = os.path.join(MO2, "work", "AtelierTexBridge", "app", "bin", "texconv.exe")
REMAP = os.path.join(MO2, "work", "UBE_tex_convert", "remap.py")
SECTION = "CoDRedEyes"

# eye lid ellipses on a 512 UV: centre x, centre y, half width, half height
EYES = ((187.0, 192.0, 40.0, 24.0), (310.0, 192.0, 38.0, 23.0))
# in game (18.12): 150,42,48 at 0.30/0.48/0.66 read as a bruise; 205,95,95 at 0.18/0.28/0.40 as pink make-up.
# A red between the two, kept thin so the skin shows through.
COLOUR = (180, 68, 70)
LEVELS = {1: 0.11, 2: 0.17, 3: 0.24}  # peak opacity per tear level
FALLOFF = 0.35                         # how far the redness spreads past the lid, in lid radii
BELOW, ABOVE = 1.0, 0.55               # the lower lid reddens more than the upper


def strength(x: float, y: float) -> float:
    best = 0.0
    for cx, cy, rx, ry in EYES:
        dx, dy = (x - cx) / rx, (y - cy) / ry
        d = math.hypot(dx, dy)
        v = 1.0 if d <= 1.0 else math.exp(-((d - 1.0) / FALLOFF) ** 2)
        # lower lid more, upper lid less, a little more at the inner corner (towards the nose)
        side = BELOW if dy >= 0 else ABOVE + (BELOW - ABOVE) * max(0.0, 1.0 + dy)
        inner = 1.0 + 0.15 * max(0.0, -dx if cx < 256 else dx)
        best = max(best, min(1.0, v * side * inner))
    return best


def make(size: int, peak: float) -> Image.Image:
    scale = 512.0 / size
    alpha = Image.new("L", (size, size), 0)
    px = alpha.load()
    for y in range(size):
        uy = (y + 0.5) * scale
        if uy < 120 or uy > 270:
            continue
        for x in range(size):
            s = strength((x + 0.5) * scale, uy)
            if s > 0.004:
                px[x, y] = int(round(255 * peak * s))
    alpha = alpha.filter(ImageFilter.GaussianBlur(radius=size / 512 * 2.0))
    out = Image.new("RGBA", (size, size), COLOUR + (0,))
    out.putalpha(alpha)
    return out


def run(args, cwd=None) -> None:
    done = subprocess.run(args, cwd=cwd, capture_output=True, text=True)
    if done.returncode != 0 or "FAILED" in done.stdout:
        sys.exit("failed: %s\n%s%s" % (" ".join(args), done.stdout[-2000:], done.stderr[-2000:]))


def main() -> None:
    size = int(sys.argv[1]) if len(sys.argv) > 1 else 1024
    plain = os.path.join(TATS, SECTION)
    ube = os.path.join(TATS, "UBE", SECTION)
    for d in (plain, ube):
        shutil.rmtree(d, ignore_errors=True)
        os.makedirs(d)
    work = tempfile.mkdtemp(prefix="red_eyes_")
    try:
        names = []
        for level, peak in LEVELS.items():
            name = f"red_eyes_{level}"
            make(size, peak).save(os.path.join(work, name + ".png"))
            names.append(name)
        # texconv takes plain names from its working folder (full paths from Git Bash fail with 8007007b)
        run([TEXCONV, "-nologo", "-y", "-f", "BC3_UNORM", "-o", "."] + [n + ".png" for n in names], cwd=work)
        for n in names:
            shutil.copyfile(os.path.join(work, n + ".DDS"), os.path.join(plain, n + ".dds"))
        run([sys.executable, REMAP, "--type", "head", "--res", str(size), "--out", ube] + [n + ".dds" for n in names], cwd=plain)
    finally:
        shutil.rmtree(work, ignore_errors=True)
    entries = [{"name": f"Red Eyes {level}", "section": SECTION, "texture": f"{SECTION}\\red_eyes_{level}.dds", "area": "Face"}
               for level in LEVELS]
    with open(os.path.join(TATS, "ChainsOfDominion.json"), "w", encoding="ascii", newline="\n") as fh:
        json.dump(entries, fh, indent=2)
        fh.write("\n")
    for d in (plain, ube):
        print(d, sorted(os.listdir(d)))


if __name__ == "__main__":
    main()
