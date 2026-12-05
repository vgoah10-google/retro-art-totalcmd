"""Golden-master regression test for RetroArtCore rendering.

WHY THIS EXISTS
---------------
A refactor changed the effective cell-height default and silently squashed
SFTIMEUP.RIP from 350px (native fontH=14) to 400px (golden 16). Rendering for
every format must stay stable across refactors unless a change is an
INTENTIONAL feature update.

THE STANDARD
------------
Every file in examples/ (static formats: .nfo .diz .ans .xb .rip .vt) must
render byte-for-byte identically to the committed baseline in
  retrocore/test/golden_renders/<name>.png
using the compiled-in golden defaults (no CLI flags).

PASS  = every render matches its baseline md5.
FAIL  = any render differs -> a feature/output regressed. Do NOT just
        re-baseline to make it green; first prove the change is intended.
REBASE = only after confirming an intentional visual change, run
         `python retrocore/test/regr_render.py --rebase` to refresh the
         committed baseline, and say WHAT changed and WHY in the commit.

USAGE
-----
  python retrocore/test/regr_render.py            # compare (exit 0 pass / 1 fail)
  python retrocore/test/regr_render.py --rebase   # regenerate baseline
"""
import argparse
import hashlib
import os
import subprocess
import sys
import io

sys.stdout = io.TextIOWrapper(sys.stdout.buffer, encoding="utf-8", errors="replace")

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
CLI = os.path.join(ROOT, "retrobin", "build", "retro_render.exe")
EXAMPLES = os.path.join(ROOT, "examples")
BASELINE = os.path.join(ROOT, "retrocore", "test", "golden_renders")

# Static + animation formats under regression protection. .dur (ANSImation)
# is compared at a fixed time (t=0) so the render is deterministic.
EXTS = (".nfo", ".diz", ".ans", ".xb", ".rip", ".vt", ".dur")

def md5(path):
    with open(path, "rb") as f:
        return hashlib.md5(f.read()).hexdigest()

def collect():
    files = [f for f in sorted(os.listdir(EXAMPLES))
             if f.lower().endswith(EXTS) and os.path.isfile(os.path.join(EXAMPLES, f))]
    return files

def render(src, out):
    if os.path.exists(out):
        os.remove(out)
    r = subprocess.run([CLI, src, "--out", out], capture_output=True, text=True)
    return os.path.exists(out), r.returncode

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--rebase", action="store_true",
                    help="regenerate the committed baseline (intentional changes only)")
    args = ap.parse_args()

    if not os.path.exists(CLI):
        print(f"[ERROR] CLI not built: {CLI}")
        print("        Build it first:  cd retrobin && build.bat")
        return 2
    os.makedirs(BASELINE, exist_ok=True)

    files = collect()
    if not files:
        print("[ERROR] no example files found")
        return 2

    failures = []
    missing = []
    for name in files:
        base = os.path.join(BASELINE, name + ".png")
        tmp = os.path.join(BASELINE, name + ".new.png")
        # .dur animations: render at a fixed timestamp (t=0) for determinism.
        extra = ["--time", "0"] if name.lower().endswith(".dur") else None
        cmd = [CLI, os.path.join(EXAMPLES, name), "--out", tmp] + (extra or [])
        if os.path.exists(tmp):
            os.remove(tmp)
        r = subprocess.run(cmd, capture_output=True, text=True)
        ok = os.path.exists(tmp)
        rc = r.returncode
        if not ok:
            failures.append((name, "render failed (rc=%d)" % rc))
            continue
        if args.rebase:
            os.replace(tmp, base)
            print(f"  REBASED {name}")
            continue
        if not os.path.exists(base):
            missing.append(name)
            os.remove(tmp)
            continue
        if md5(tmp) != md5(base):
            failures.append((name, "output differs from baseline"))
        os.remove(tmp)

    if args.rebase:
        print(f"\nRebased {len(files)} baseline(s) in {BASELINE}")
        print("Commit the baseline and describe the intentional change.")
        return 0

    if missing:
        print(f"[WARN] {len(missing)} file(s) have no baseline yet "
              "(run --rebase to create):")
        for m in missing:
            print(f"   {m}")

    if failures:
        print(f"\n[FAIL] {len(failures)} rendering regression(s):")
        for name, why in failures:
            print(f"   {name}: {why}")
        print("\nDo NOT re-base to hide this. Prove the change is an intended")
        print("feature update, then --rebase and document it in the commit.")
        return 1

    print(f"[PASS] {len(files)} format(s) render byte-identical to baseline.")
    return 0

if __name__ == "__main__":
    sys.exit(main())