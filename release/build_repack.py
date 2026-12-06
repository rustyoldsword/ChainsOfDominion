r"""Build the "DOM Chains of Dominion" repack (FOMOD) from the installed, owner-tested MO2 mods.

python -I release\build_repack.py          -> release\stage\ (FOMOD tree), checks, privacy scan
python -I release\build_repack.py --pack   -> also 7z it to the Desktop

Main = Diary of Mine 8.5.6f as installed by its author's FOMOD (minus the files listed in DOM_SKIP and the optional
plugins), with Chains of Dominion over it (its pex replace Diary of Mine's). Options: the three optional Diary of
Mine plugins. Voice Gaps ships separately, as an additional file of the voice pack page (site 5445).
Re-running rebuilds the stage from scratch.
"""
import hashlib
import os
import re
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)                                     # <MO2>/work/<project>
MODS = os.path.join(os.path.dirname(os.path.dirname(ROOT)), 'mods')
STAGE = os.path.join(HERE, 'stage')
NAME = 'DOM Chains of Dominion'
VERSION = '0.9.0'

DOM = os.path.join(MODS, 'PAH Diary Of Mine')            # Diary of Mine 8.5.6f (author's FOMOD output)
COD = os.path.join(MODS, 'Chains of Dominion')           # what the owner tested

# Diary of Mine files that do not go into the repack (lower-case, relative to the mod folder)
DOM_SKIP_DIRS = ('scripts\\source',)                     # original sources; they do not match our pex
DOM_SKIP_FILES = {
    'meta.ini',
    'scripts\\slavetatsmcmmenu.pex',      # SlaveTats' own MCM script (shows display names); overrides SlaveTats NG
    'interface\\dom_personalitizer.py',   # author's tools
    'interface\\dom_custom_personalities.ods',
    'seq\\dompah.seq',                    # plugins not in the archive we have
    'seq\\paradise_halls_fellglow_slave_camp.seq',
}
# optional Diary of Mine plugins -> FOMOD folder; their files are left out of Main
OPTIONS = {
    '10 Farmhands': ['DOMFarmhands.esp'],
    '11 Sexy Bandit Captives': ['DOMSBC.esp'],
    '12 Farengars Study': ['paradise_halls_farengars_study.esp', r'Seq\paradise_halls_farengars_study.seq'],
}
COD_SKIP = {'meta.ini', 'docs\\chains of dominion__readme.md'}
README_SRC = os.path.join(ROOT, 'docs', NAME + '__README.md')

# never ships: the build machine's private markers, one per line in tools\leak_patterns.txt (not published)
_PATTERNS = os.path.join(ROOT, 'tools', 'leak_patterns.txt')
PRIVATE = [l.strip().encode('ascii') for l in open(_PATTERNS, encoding='ascii') if l.strip()] \
    if os.path.isfile(_PATTERNS) else []


def md5(path):
    h = hashlib.md5()
    with open(path, 'rb') as fh:
        for chunk in iter(lambda: fh.read(1 << 20), b''):
            h.update(chunk)
    return h.hexdigest().upper()


def files(src):
    """(relative path, absolute path) of every file under src"""
    for base, _dirs, names in os.walk(src):
        for n in names:
            p = os.path.join(base, n)
            yield os.path.relpath(p, src), p


def put(src, dst):
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    shutil.copy2(src, dst)


def build():
    if os.path.exists(STAGE):
        shutil.rmtree(STAGE)
    main = os.path.join(STAGE, '00 Main')
    optional = {rel.lower() for lst in OPTIONS.values() for rel in lst}

    # 1. Diary of Mine 8.5.6f
    n_dom = 0
    for rel, p in files(DOM):
        low = rel.lower()
        if low in DOM_SKIP_FILES or low in optional or low.startswith(DOM_SKIP_DIRS):
            continue
        put(p, os.path.join(main, rel))
        n_dom += 1
    for folder, rels in OPTIONS.items():
        for rel in rels:
            put(os.path.join(DOM, rel), os.path.join(STAGE, folder, rel))

    # 2. Chains of Dominion over it
    n_cod = 0
    for rel, p in files(COD):
        if rel.lower() in COD_SKIP:
            continue
        put(p, os.path.join(main, rel))
        n_cod += 1
    put(README_SRC, os.path.join(main, 'docs', NAME + '__README.md'))

    shutil.copytree(os.path.join(HERE, 'fomod'), os.path.join(STAGE, 'fomod'))
    print(f'stage: {n_dom} Diary of Mine files, {n_cod} Chains of Dominion files')


def verify():
    """the stage must be what the owner tested: every Chains of Dominion file byte-equal, every pex ours"""
    bad = []
    main = os.path.join(STAGE, '00 Main')
    for rel, p in files(COD):
        if rel.lower() in COD_SKIP:
            continue
        if md5(p) != md5(os.path.join(main, rel)):
            bad.append(rel)
    cod_pex = {f.lower() for f in os.listdir(os.path.join(COD, 'Scripts')) if f.lower().endswith('.pex')}
    stage_pex = {f.lower() for f in os.listdir(os.path.join(main, 'Scripts')) if f.lower().endswith('.pex')}
    foreign = sorted(stage_pex - cod_pex)
    if foreign:
        bad.append('pex not from Chains of Dominion: ' + ', '.join(foreign))
    for need in ('DiaryOfMine.esm', r'SKSE\Plugins\ChainsOfDominion.dll',
                 r'SKSE\Plugins\StorageUtilData\Diary Of Mine\Animations.json',
                 r'meshes\actors\character\animations\DiaryOfMine\FNIS_DiaryOfMine_List.txt'):
        if not os.path.isfile(os.path.join(main, need)):
            bad.append('missing ' + need)
    # the shipped DLL must be the newest build of the work tree (so the source on hand is the one released)
    built = [os.path.join(b, f) for b, _d, fs in os.walk(os.path.join(ROOT, 'build')) for f in fs
             if f == 'ChainsOfDominion.dll']
    if built:
        newest = max(built, key=os.path.getmtime)
        if md5(newest) != md5(os.path.join(main, r'SKSE\Plugins\ChainsOfDominion.dll')):
            print('WARNING: the installed DLL is not the newest work-tree build', newest)
    print(f'verify: {len(stage_pex)} pex, all from Chains of Dominion' if not bad else 'verify FAILED')
    for b in bad:
        print('  ', b)
    return not bad


def _found(marker, data):
    """marker (lower-case bytes) in data (lower-case) as ASCII or UTF-16. A marker that is one plain word counts only
    as a whole word (an account name must not match inside an ordinary English word); any other marker (a path, an
    address) counts anywhere."""
    wide = marker.decode().encode('utf-16-le')
    if not re.fullmatch(rb'[a-z0-9]+', marker):
        return marker in data or wide in data
    return bool(re.search(rb'(?<![a-z])' + re.escape(marker) + rb'(?![a-z])', data)
                or re.search(rb'(?<![a-z]\x00)' + re.escape(wide) + rb'(?![a-z]\x00)', data))


def _pex_header_names(data):
    """user and computer name recorded in a compiled script's header (empty when scrubbed)"""
    try:
        i = 16                                   # magic, version, game id, compile time
        names = []
        for _ in range(3):                       # source file, user, computer
            n = int.from_bytes(data[i:i + 2], 'big')
            names.append(data[i + 2:i + 2 + n])
            i += 2 + n
        return names[1:]
    except (IndexError, ValueError):
        return []


def scan():
    bad = 0
    for rel, p in files(STAGE):
        if os.path.getsize(p) > 64 * 1024 * 1024:
            continue
        raw = open(p, 'rb').read()
        data = raw.lower()
        hits = [w.decode() for w in PRIVATE if _found(w.lower(), data)]
        if rel.lower().endswith('.pex'):
            hits += [f'pex header {n.decode(errors="replace")}' for n in _pex_header_names(raw)
                     if any(w.lower() == n.lower() for w in PRIVATE)]
        if hits:
            bad += 1
            print('PRIVATE', rel, hits)
    print('privacy scan:', 'clean' if not bad else f'{bad} file(s) to fix')
    return bad == 0


def pack():
    out = os.path.join(os.path.expanduser('~'), 'Desktop', f'{NAME} {VERSION}.7z')
    if os.path.exists(out):
        os.remove(out)
    seven = r'C:\Program Files\7-Zip\7z.exe'
    subprocess.run([seven, 'a', '-t7z', '-mx=5', '-mmt=on', out, os.path.join(STAGE, '*')], check=True,
                   stdout=subprocess.DEVNULL)
    print('packed', out, os.path.getsize(out) // (1024 * 1024), 'MB, MD5', md5(out))


if __name__ == '__main__':
    build()
    ok = verify() & scan()
    if '--pack' in sys.argv:
        if not ok:
            sys.exit('not packing: checks failed')
        pack()
    elif not ok:
        sys.exit(1)
