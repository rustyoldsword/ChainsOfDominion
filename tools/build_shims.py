#!/usr/bin/env python
"""Generate, compile, scrub and leak-check the Diary of Mine shims.

usage:  python -I build_shims.py [upstream Scripts folder] [version]
                                [--shims DIR] [--table shim-table.json] [--compiler EXE] [--flags NAME]
                                [--vanilla DIR ...] [--scrubber pex_scrub.py] [--all-native]

Two kinds of output (see gen_shims.py):
  core scripts (quest, alias, library, mcm, widget, object)   -> all-native shim
  fragment / magic-effect scripts                             -> ORIGINAL source ("passthrough") when it
                                                                 compiles against the shims, else native shim

Steps (exit code 1 on the first failed step). Imports are ONLY the shim sources and the vanilla / SKSE
sources; every compile runs from an empty temp folder (the compiler also searches its cwd):
  1. pass 1: generate all native shims, compile the core ones                       (staging, temp folder)
  2. pass 2: compile every passthrough candidate from its original source against the shims; a script
     that fails is retried alone against the native shims of the other failures; what still fails
     falls back to its native shim and is recorded with the compiler's first error  (staging)
  3. write shims/passthrough.json, run the generator -> shims/src + shim-table.json
  4. final proof: empty shims/pex, then two batches over copies of shims/src -> shims/pex, one fresh pex
     per source: the native shims with shims/src + vanilla / SKSE only, the passthrough sources with the
     passthrough-only imports added at the end (default: PapyrusUtil SE, a hard requirement of the mod;
     --passthrough-imports with no folder turns that off). Native shims never see those folders.
     (a passthrough script that fails only here is demoted to native and steps 3-4 repeat)
  5. pex_scrub (work/SLS_Repack/tools/pex_scrub.py): source path -> bare file name, user / machine -> neutral
  6. scan src/*.psc, pex/*.pex and shim-table.json for this machine's user / machine name and paths
The compiler output of all passes goes to shims/compile.log.
"""
import argparse
import importlib.util
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
if HERE not in sys.path:
    sys.path.insert(0, HERE)
import gen_shims as G  # noqa: E402

ROOT = G.ROOT
# the .pex of the mod; its .psc are read from <upstream>\Source, or from the backup copy (gen_shims.source_dir_for)
DEFAULT_UPSTREAM = os.path.join(ROOT, "mods", "PAH Diary Of Mine", "Scripts")
DEFAULT_SHIMS = os.path.join(HERE, "..", "shims")
DEFAULT_COMPILER = os.path.join(ROOT, "basegame", "Papyrus Compiler", "PapyrusCompiler.exe")
_PU = os.path.join(ROOT, "mods", "PapyrusUtil SE - Modders Scripting Utility Functions")
_PU_BACKUP = os.path.join(G.BACKUP_PSC_ROOT, "PapyrusUtil SE - Modders Scripting Utility Functions")  # sources moved 17.12
DEFAULT_PASSTHROUGH_IMPORTS = [os.path.join(_PU, "Scripts", "Source"), os.path.join(_PU, "Source", "Scripts"),
                               os.path.join(_PU_BACKUP, "Scripts", "Source"), os.path.join(_PU_BACKUP, "Source", "Scripts")]
DEFAULT_SCRUBBER =os.path.join(ROOT, "work", "SLS_Repack", "tools", "pex_scrub.py")
NEUTRAL_NAME = b"ChainsOfDominion"     # written into the pex header instead of user and machine

# byte patterns that must not ship (compared case-insensitively, both slash directions)
LEAK_PATTERNS = [line.strip().lower().encode("ascii") for line in open(  # one per line; the file is not published
    os.path.join(HERE, "leak_patterns.txt"), encoding="ascii").read().splitlines() if line.strip()] \
    if os.path.isfile(os.path.join(HERE, "leak_patterns.txt")) else []


def leak_scan(paths):
    """-> [(path, pattern, count)] for every file that contains one of LEAK_PATTERNS (also as UTF-16)."""
    hits = []
    for path in paths:
        with open(path, "rb") as f:
            data = f.read().lower()
        for pat in LEAK_PATTERNS:
            n = data.count(pat) + data.count(pat.decode("ascii").encode("utf-16-le"))
            if n:
                hits.append((path, pat.decode("ascii"), n))
    return hits


def list_files(folder, ext):
    try:
        return sorted(os.path.join(folder, f) for f in os.listdir(folder) if f.lower().endswith(ext))
    except OSError:
        return []


def stems(folder, ext):
    return {os.path.splitext(os.path.basename(f))[0].lower() for f in list_files(folder, ext)}


class Compiler:
    def __init__(self, exe, flags, vanilla, log):
        self.exe = exe
        self.flags = flags
        self.vanilla = [os.path.abspath(d) for d in vanilla]
        self.log = log
        self.last_cmd = ""

    def run(self, folder, imports, out, title, keep_log=True, tail=()):
        """compile every .psc of a folder. imports = folders in front of the vanilla sources, tail = folders
        behind them (they cannot shadow a shim or a vanilla script). -> output text"""
        os.makedirs(out, exist_ok=True)
        cmd = [self.exe, folder, "-all", "-f=" + self.flags,
               "-i=" + ";".join(list(imports) + self.vanilla + list(tail)), "-o=" + out]
        with tempfile.TemporaryDirectory(prefix="shimcwd_") as neutral:
            proc = subprocess.run(cmd, cwd=neutral, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        text = proc.stdout.decode("cp1252", "replace").replace("\r\n", "\n")
        self.last_cmd = subprocess.list2cmdline(cmd)
        if keep_log:
            self.log.write("==== %s\ncommand: %s\n\n%s\n" % (title, self.last_cmd, text))
            self.log.flush()
        return text


def first_error(text):
    for ln in text.split("\n"):
        m = re.search(r"([^\\/]+\.psc\(\d+,\d+\): .*)$", ln)
        if m:
            return m.group(1).strip()
    for ln in text.split("\n"):
        if "error" in ln.lower() and "0 error" not in ln.lower():
            return ln.strip()
    return "no pex written, no error line in the compiler output"


def main(argv=None):
    ap = argparse.ArgumentParser(description="Generate, compile, scrub and leak-check the Diary of Mine shims.")
    ap.add_argument("upstream", nargs="?", default=DEFAULT_UPSTREAM, help="upstream Scripts folder")
    ap.add_argument("version", nargs="?", default=None, help="upstream version (default: from shim-table.json)")
    ap.add_argument("--shims", default=DEFAULT_SHIMS, help="output folder (src/, pex/, reports)")
    ap.add_argument("--table", default=G.DEFAULT_TABLE, help="shim-table.json to write")
    ap.add_argument("--compiler", default=DEFAULT_COMPILER)
    ap.add_argument("--flags", default="TESV_Papyrus_Flags.flg", help="flags file (found through the imports)")
    ap.add_argument("--vanilla", nargs="+", default=G.DEFAULT_VANILLA, help="vanilla / SKSE source folders")
    ap.add_argument("--scrubber", default=DEFAULT_SCRUBBER, help="pex_scrub.py to use")
    ap.add_argument("--all-native", action="store_true", help="no passthrough: every script is a native shim")
    ap.add_argument("--passthrough-imports", nargs="*", default=None,
                    help="extra source folders for PASSTHROUGH scripts only (default: PapyrusUtil SE, a hard "
                         "requirement of the mod). Native shims never see them.")
    a = ap.parse_args(argv)

    shims = os.path.abspath(a.shims)
    src = os.path.join(shims, "src")
    pex = os.path.join(shims, "pex")
    decisions_path = os.path.join(shims, "passthrough.json")
    os.makedirs(shims, exist_ok=True)
    version = a.version
    if not version:
        try:
            with open(a.table, encoding="utf-8") as f:
                version = json.load(f)["upstream"]
        except (OSError, ValueError, KeyError):
            print("no version given and no shim-table.json to take it from")
            return 1

    pt_imports = a.passthrough_imports
    if pt_imports is None:
        pt_imports = [d for d in DEFAULT_PASSTHROUGH_IMPORTS if os.path.isdir(d)][:1]
    pt_imports = [os.path.abspath(d) for d in pt_imports]
    print("passthrough-only imports:", "; ".join(pt_imports) or "none")

    log = open(os.path.join(shims, "compile.log"), "w", encoding="utf-8", newline="\n")
    cc = Compiler(a.compiler, a.flags, a.vanilla, log)

    # ---- passes 1 and 2 in a staging folder -----------------------------------------------------
    gen = G.Generator(a.upstream, version, a.vanilla, None, G.DEFAULT_VMAD, None, False, G.DEFAULT_EXTRAS,
                      G.DEFAULT_PORT_MAP, None)
    if not gen.generate():
        for e in gen.errors:
            print("ERROR:", e)
        return 1
    fname = {k: os.path.splitext(gen.pex_files[k])[0] + ".psc" for k in gen.own}
    candidates = [] if a.all_native else list(gen.candidates)
    core = [k for k in gen.own if k not in set(candidates)]
    ok, failed = [], {}
    with tempfile.TemporaryDirectory(prefix="shimstage_") as stage:
        native_src = os.path.join(stage, "native_src")
        core_src = os.path.join(stage, "core_src")
        pt_src = os.path.join(stage, "pt_src")
        for d in (native_src, core_src, pt_src):
            os.makedirs(d)
        for k in gen.own:
            with open(os.path.join(native_src, fname[k]), "wb") as f:
                f.write(gen.blobs[k])
        for k in core:
            shutil.copyfile(os.path.join(native_src, fname[k]), os.path.join(core_src, fname[k]))
        out = cc.run(core_src, [core_src, native_src], os.path.join(stage, "core_pex"), "pass 1: core native shims")
        done = stems(os.path.join(stage, "core_pex"), ".pex")
        bad = [gen.own_name[k] for k in core if k not in done]
        print("pass 1: %d core scripts as native shims -> %d compiled, %d failed"
              % (len(core), len(core) - len(bad), len(bad)))
        if bad:
            print("  failed:", ", ".join(bad[:20]))
            print("  first error:", first_error(out))
            log.close()
            return 1

        if candidates:
            for k in candidates:
                with open(os.path.join(pt_src, fname[k]), "wb") as f:
                    f.write(gen.passthrough_blob(k))
            pt_pex = os.path.join(stage, "pt_pex")
            cc.run(pt_src, [pt_src, native_src], pt_pex, "pass 2: passthrough candidates (original sources)",
                   tail=pt_imports)
            done = stems(pt_pex, ".pex")
            ok = [k for k in candidates if k in done]
            retry = [k for k in candidates if k not in done]
            # the failures leave the folder, so the next compiles see their native shims instead
            hold = os.path.join(stage, "pt_failed")
            os.makedirs(hold)
            for k in retry:
                shutil.move(os.path.join(pt_src, fname[k]), os.path.join(hold, fname[k]))
            rescued = 0
            for k in retry:
                one = os.path.join(stage, "one")
                shutil.rmtree(one, ignore_errors=True)
                os.makedirs(one)
                shutil.copyfile(os.path.join(hold, fname[k]), os.path.join(one, fname[k]))
                one_pex = os.path.join(stage, "one_pex")
                shutil.rmtree(one_pex, ignore_errors=True)
                text = cc.run(one, [one, pt_src, native_src], one_pex,
                              "pass 2 retry: %s alone" % gen.own_name[k], tail=pt_imports)
                if k in stems(one_pex, ".pex"):
                    ok.append(k)
                    rescued += 1
                else:
                    failed[gen.own_name[k]] = first_error(text)
            print("pass 2: %d passthrough candidates -> %d compile from the original source "
                  "(%d of them only when retried alone), %d fall back to native"
                  % (len(candidates), len(ok), rescued, len(failed)))

    # ---- final sources, final batch --------------------------------------------------------------
    gen_args = [a.upstream, shims, version, "--table", a.table, "--vanilla"] + list(a.vanilla)
    if a.all_native:
        gen_args.append("--all-native")
    for attempt in range(1, 5):
        if not a.all_native:
            data = {"upstream": version, "ok": sorted((gen.own_name[k] for k in ok), key=str.lower),
                    "failed": dict(sorted(failed.items(), key=lambda kv: kv[0].lower()))}
            G.write_if_changed(decisions_path, (json.dumps(data, indent=1) + "\n").encode("utf-8"))
        rc = G.main(gen_args)
        if rc:
            log.close()
            return 1
        sources = list_files(src, ".psc")
        for f in list_files(pex, ".pex"):          # a failed compile must not leave an old pex behind
            os.remove(f)
        # the final files are compiled in two batches so that only passthrough scripts can see the
        # passthrough-only imports: native shims get shims/src + vanilla / SKSE and nothing else
        ok_files = {fname[k].lower() for k in ok}
        summary_re = r"Batch compile of (\d+) files finished\. (\d+) succeeded, (\d+) failed"
        with tempfile.TemporaryDirectory(prefix="shimfinal_") as fin:
            nat_dir = os.path.join(fin, "native")
            pt_dir = os.path.join(fin, "passthrough")
            os.makedirs(nat_dir)
            os.makedirs(pt_dir)
            for s in sources:
                dest = pt_dir if os.path.basename(s).lower() in ok_files else nat_dir
                shutil.copy2(s, os.path.join(dest, os.path.basename(s)))
            out = cc.run(nat_dir, [nat_dir, src], pex, "final batch %d, native shims -> shims/pex" % attempt)
            m = re.search(summary_re, out)
            print("final command (native shims):", cc.last_cmd)
            print("final batch, native shims: %s" % (m.group(0) if m else "no batch summary"))
            total_failed = int(m.group(3)) if m else 1
            if os.listdir(pt_dir):
                out2 = cc.run(pt_dir, [pt_dir, src], pex,
                              "final batch %d, passthrough sources -> shims/pex" % attempt, tail=pt_imports)
                m2 = re.search(summary_re, out2)
                print("final command (passthrough):", cc.last_cmd)
                print("final batch, passthrough: %s" % (m2.group(0) if m2 else "no batch summary"))
                total_failed += int(m2.group(3)) if m2 else 1
                out = out + "\n" + out2
        have = {os.path.basename(f).lower(): f for f in list_files(pex, ".pex")}
        missing = []
        for s in sources:
            want = os.path.splitext(os.path.basename(s))[0] + ".pex"
            got = have.get(want.lower())
            if not got or os.path.getmtime(got) < os.path.getmtime(s):
                missing.append(os.path.splitext(want)[0])
            elif os.path.basename(got) != want:
                os.rename(got, os.path.join(pex, want))
        extra = sorted(set(have) - {os.path.splitext(os.path.basename(s))[0].lower() + ".pex" for s in sources})
        print("pex: %d of %d sources compiled, %d missing or stale, %d unexpected"
              % (len(sources) - len(missing), len(sources), len(missing), len(extra)))
        if not missing and not extra and total_failed == 0:
            break
        ok_names = {gen.own_name[k].lower(): k for k in ok}
        demote = [n for n in missing if n.lower() in ok_names]
        if not demote or len(demote) != len(missing) or extra:
            print("COMPILE FAILED - see", os.path.join(shims, "compile.log"))
            print("  missing:", missing[:20], "unexpected:", extra[:20])
            print("  first error:", first_error(out))
            log.close()
            return 1
        for n in demote:
            ok.remove(ok_names[n.lower()])
            failed[gen.own_name[ok_names[n.lower()]]] = "failed in the final batch: " + first_error(out)
        print("  %d passthrough scripts failed only in the final batch, demoted to native: %s"
              % (len(demote), ", ".join(demote)))
    else:
        print("COMPILE FAILED - passthrough set did not settle")
        log.close()
        return 1
    log.close()

    # ---- scrub the identity strings of every pex header ------------------------------------------
    spec = importlib.util.spec_from_file_location("pex_scrub", a.scrubber)
    scrubber = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(scrubber)
    scrubber.NEUTRAL = NEUTRAL_NAME
    pex_files = list_files(pex, ".pex")
    changed = sum(1 for f in pex_files if scrubber.scrub(f))
    print("scrubbed %d of %d pex headers with %s (neutral name '%s')"
          % (changed, len(pex_files), a.scrubber, NEUTRAL_NAME.decode("ascii")))

    # ---- nothing local may be left in what ships ---------------------------------------------------
    scan = sources + pex_files + ([a.table] if os.path.isfile(a.table) else [])
    hits = leak_scan(scan)
    print("leak scan: %d files, patterns %s -> %d hits"
          % (len(scan), "/".join(p.decode("ascii") for p in LEAK_PATTERNS), len(hits)))
    for path, pat, n in hits[:40]:
        print("  %s: '%s' x%d" % (path, pat, n))
    if hits:
        return 1
    print("BUILD OK: %d native shims (%d core + %d fallback), %d passthrough"
          % (len(core) + len(failed), len(core), len(failed), len(ok)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
