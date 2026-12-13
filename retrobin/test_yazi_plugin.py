#!/usr/bin/env python3
"""
test_yazi_plugin.py - Cross-platform (Windows & Linux) end-to-end test framework
for retro-art.yazi, CLI tools, and the self-contained release package lifecycle.

Suites:
  1. CLI --help / --version & option verification (retro_render, retro_probe)
  2. Local Yazi installation & yazi.toml validation (optional via --skip-local-install)
  3. Real LuaJIT Yazi plugin harness (nvim --headless --clean -l test_yazi_lua.lua)
     covering preload, peek, cache hit, cache invalidation, seek, scrolled crop/
     percent/frame modes, unsupported fallback, and error handling
  4. Full supported-format & examples/ rendering matrix (every art file in
     examples/ plus .xbin alias and asciicast v2 .cast fixture), validating
     PNG structure, pixel dimensions, and non-blank visual content
  5. Release package lifecycle (extract -> missing Yazi dir warning -> status
     before install -> install --init -> idempotent upgrade preserving user
     yazi.toml -> status + live self-test -> uninstall preserving user rules ->
     status after uninstall -> idempotent uninstall)

Usage:
  python retrobin/test_yazi_plugin.py
  python retrobin/test_yazi_plugin.py --json report.json
  python retrobin/test_yazi_plugin.py --skip-local-install
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import platform
import shutil
import struct
import subprocess
import sys
import tarfile
import tempfile
import time
import tomllib
import zipfile
import zlib
from pathlib import Path

IS_WINDOWS = os.name == "nt"
EXE_SUFFIX = ".exe" if IS_WINDOWS else ""

ROOT = Path(__file__).resolve().parent.parent
RETRO_RENDER = ROOT / "retrobin" / "build" / f"retro_render{EXE_SUFFIX}"
RETRO_PROBE = ROOT / "retrocore" / "build" / f"retro_probe{EXE_SUFFIX}"
PLUGIN_SRC_DIR = ROOT / "retrobin" / "retro-art.yazi"
LUA_HARNESS = ROOT / "retrobin" / "test_yazi_lua.lua"
CAST_FIXTURE = ROOT / "retrobin" / "fixtures" / "sample.cast"
EXAMPLES_DIR = ROOT / "examples"
VERSION_FILE = ROOT / "VERSION"
DIST_DIR = ROOT / "dist"

SUPPORTED_EXTS = {
    "nfo", "diz", "ans", "xb", "xbin", "rip", "cast", "vt", "dur", "large"
}

FORMAT_NAMES = {
    0: "AUTO",
    1: "NFO",
    2: "ANSI",
    3: "XBIN",
    4: "RIP",
    5: "CAST",
    6: "VT",
    7: "DUR",
}


def find_yazi_exe() -> str | None:
    p = shutil.which("yazi")
    if p:
        return p
    for cand in [Path.home() / ".local" / "bin" / f"yazi{EXE_SUFFIX}", Path.home() / ".cargo" / "bin" / f"yazi{EXE_SUFFIX}"]:
        if cand.exists():
            return str(cand)
    return None


def expected_release_archive() -> Path:
    ver = VERSION_FILE.read_text(encoding="utf-8").strip()
    if IS_WINDOWS:
        return DIST_DIR / f"retro-art-yazi-{ver}-win-x64.zip"
    os_name = "macos" if sys.platform == "darwin" else "linux"
    arch = platform.machine()
    return DIST_DIR / f"retro-art-yazi-{ver}-{os_name}-{arch}.tar.gz"


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def inspect_png(path: Path) -> dict:
    """Zero-dependency PNG validator & pixel content analyzer (RGB/RGBA)."""
    data = path.read_bytes()
    if len(data) < 33 or data[:8] != b"\x89PNG\r\n\x1a\n":
        return {"valid": False, "error": "invalid PNG signature"}

    pos = 8
    width = height = bit_depth = color_type = 0
    idat = bytearray()
    saw_iend = False

    while pos + 8 <= len(data):
        length, ctype = struct.unpack(">I4s", data[pos:pos + 8])
        pos += 8
        chunk = data[pos:pos + length]
        pos += length
        if pos + 4 > len(data):
            return {"valid": False, "error": "truncated chunk CRC"}
        crc_expected = struct.unpack(">I", data[pos:pos + 4])[0]
        pos += 4
        crc_actual = zlib.crc32(ctype + chunk) & 0xFFFFFFFF
        if crc_actual != crc_expected:
            return {"valid": False, "error": f"bad CRC in {ctype!r}"}

        if ctype == b"IHDR":
            width, height, bit_depth, color_type, comp, filt, interlace = struct.unpack(">IIBBBBB", chunk)
            if comp != 0 or filt != 0 or interlace != 0:
                return {"valid": False, "error": "unsupported PNG IHDR flags"}
        elif ctype == b"IDAT":
            idat.extend(chunk)
        elif ctype == b"IEND":
            saw_iend = True
            break

    if not saw_iend or width <= 0 or height <= 0:
        return {"valid": False, "error": "missing IHDR/IEND"}

    raw = zlib.decompress(bytes(idat))
    bpp = 4 if color_type == 6 else (3 if color_type == 2 else 0)
    if bpp == 0 or bit_depth != 8:
        return {"valid": False, "error": f"unsupported color_type={color_type} depth={bit_depth}"}

    stride = width * bpp + 1
    if len(raw) < height * stride:
        return {"valid": False, "error": "short IDAT payload"}

    y_step = max(1, height // 140)
    x_step = max(1, width // 140)
    bg = (raw[1], raw[2], raw[3])
    unique_colors = set()
    sampled = 0
    non_bg = 0

    for y in range(0, height, y_step):
        row_off = y * stride + 1
        for x in range(0, width, x_step):
            p = row_off + x * bpp
            rgb = (raw[p], raw[p + 1], raw[p + 2])
            sampled += 1
            if rgb != bg:
                non_bg += 1
            if len(unique_colors) < 512:
                unique_colors.add(rgb)

    return {
        "valid": True,
        "width": width,
        "height": height,
        "bytes": len(data),
        "unique_colors": len(unique_colors),
        "non_bg_pct": round((non_bg * 100.0) / max(1, sampled), 2),
        "non_blank": len(unique_colors) >= 2 and non_bg > 0,
    }


def run_cmd(argv: list[str], env: dict | None = None, timeout: int = 45, cwd: Path | None = None) -> tuple[int, str, str, float]:
    t0 = time.perf_counter()
    p = subprocess.run(
        argv,
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        env=env,
        timeout=timeout,
        cwd=str(cwd) if cwd else None,
    )
    ms = (time.perf_counter() - t0) * 1000.0
    return p.returncode, p.stdout, p.stderr, ms


def parse_kv(text: str) -> dict[str, str]:
    out = {}
    for line in text.splitlines():
        if "=" in line:
            k, v = line.split("=", 1)
            out[k.strip()] = v.strip()
    return out


class TestRunner:
    def __init__(self) -> None:
        self.results: list[dict] = []

    def check(self, suite: str, case_id: str, name: str, ok: bool, detail: str, extra: dict | None = None) -> None:
        entry = {
            "suite": suite,
            "id": case_id,
            "name": name,
            "ok": bool(ok),
            "detail": detail,
        }
        if extra:
            entry.update(extra)
        self.results.append(entry)
        tag = "PASS" if ok else "FAIL"
        print(f"  [{tag}] {case_id:6s} {name:<48s} | {detail}")


def suite_cli(tr: TestRunner, tmpdir: Path) -> None:
    print("\n=== Suite 1: CLI --help / --version & Options ===")
    expected_ver = VERSION_FILE.read_text(encoding="utf-8").strip()

    for idx, (exe, label, required_tokens) in enumerate([
        (RETRO_RENDER, f"retro_render{EXE_SUFFIX}", ["FEATURES", "USAGE", "OUTPUT OPTIONS", "ANIMATION & PLAYBACK OPTIONS", "EXAMPLES", "--preview", "--percent", "--baud", expected_ver]),
        (RETRO_PROBE, f"retro_probe{EXE_SUFFIX}", ["FEATURES", "USAGE", "OPTIONS", "EXAMPLES", "--text", "--out", expected_ver]),
    ], start=1):
        rc, out, err, _ = run_cmd([str(exe), "--help"])
        missing = [t for t in required_tokens if t not in out]
        tr.check(
            "cli", f"C1.{idx}a", f"{label} --help prints full docs",
            rc == 0 and not missing,
            f"exit={rc}, {len(out)} chars" if not missing else f"exit={rc}, missing={missing}",
        )

        rc_h, out_h, _, _ = run_cmd([str(exe), "-h"])
        tr.check(
            "cli", f"C1.{idx}b", f"{label} -h matches --help",
            rc_h == 0 and out_h == out,
            f"exit={rc_h}, exact match={out_h == out}",
        )

        rc_v, out_v, _, _ = run_cmd([str(exe), "--version"])
        tr.check(
            "cli", f"C1.{idx}c", f"{label} --version prints {expected_ver}",
            rc_v == 0 and expected_ver in out_v,
            f"exit={rc_v}, stdout={out_v.strip()!r}",
        )

        rc_no, _, err_no, _ = run_cmd([str(exe)])
        tr.check(
            "cli", f"C1.{idx}d", f"{label} no-args prints usage & exits 1",
            rc_no == 1 and "USAGE" in err_no,
            f"exit={rc_no}, stderr={len(err_no)} chars",
        )

    out_w = tmpdir / "opt_width.png"
    rc, _, _, _ = run_cmd([str(RETRO_RENDER), str(EXAMPLES_DIR / "BEAR.RIP"), "--width", "320", "--out", str(out_w)])
    info_w = inspect_png(out_w) if out_w.exists() else {"valid": False}
    tr.check(
        "cli", "C1.3", "retro_render --width 320 scales preserving aspect",
        rc == 0 and info_w.get("valid") and info_w.get("width") == 320 and info_w.get("height") == 200 and info_w.get("non_blank"),
        f"{info_w.get('width')}x{info_w.get('height')}, colors={info_w.get('unique_colors')}",
    )

    out_crop = tmpdir / "opt_crop.png"
    rc, _, _, _ = run_cmd([str(RETRO_RENDER), str(EXAMPLES_DIR / "Luciano-6-FreedomTrainGameCities.ans"), "--crop-y", "160", "--crop-h", "320", "--out", str(out_crop)])
    info_c = inspect_png(out_crop) if out_crop.exists() else {"valid": False}
    tr.check(
        "cli", "C1.4", "retro_render --crop-y/--crop-h slices tall ANSI",
        rc == 0 and info_c.get("valid") and info_c.get("height") == 320 and info_c.get("non_blank"),
        f"{info_c.get('width')}x{info_c.get('height')}, colors={info_c.get('unique_colors')}",
    )

    rc, out_txt, _, _ = run_cmd([str(RETRO_RENDER), str(EXAMPLES_DIR / "test1.diz"), "--mode", "text", "--skip", "0", "--lines", "10"])
    tr.check(
        "cli", "C1.5", "retro_render --mode text exports ANSI rows",
        rc == 0 and len(out_txt.strip()) > 0,
        f"exit={rc}, {len(out_txt.splitlines())} lines, {len(out_txt)} bytes",
    )

    out_pct = tmpdir / "opt_rip_50.png"
    rc, _, _, _ = run_cmd([str(RETRO_RENDER), str(EXAMPLES_DIR / "BEAR.RIP"), "--percent", "0.5", "--baud", "115200", "--out", str(out_pct)])
    info_p = inspect_png(out_pct) if out_pct.exists() else {"valid": False}
    tr.check(
        "cli", "C1.6", "retro_render --percent 0.5 --baud 115200 on RIP",
        rc == 0 and info_p.get("valid") and info_p.get("non_blank"),
        f"{info_p.get('width')}x{info_p.get('height')}, colors={info_p.get('unique_colors')}",
    )


def suite_install(tr: TestRunner, yazi_dir: Path | None = None, bin_dir: Path | None = None) -> None:
    print("\n=== Suite 2: Local Yazi Installation & Config ===")
    yazi_exe = find_yazi_exe()
    if yazi_exe:
        rc, out, _, _ = run_cmd([yazi_exe, "--version"])
        tr.check("install", "I2.1", "Yazi CLI installed & runnable", rc == 0, " ".join(out.split()))
    else:
        tr.check("install", "I2.1", "Yazi CLI installed & runnable", False, "yazi not found on PATH")

    if bin_dir is None:
        if IS_WINDOWS:
            bin_dir = Path(os.environ.get("LOCALAPPDATA", "")) / "retro-art" / "bin"
        else:
            bin_dir = Path.home() / ".local" / "bin"
    if yazi_dir is None:
        if os.environ.get("YAZI_CONFIG_HOME"):
            yazi_dir = Path(os.environ["YAZI_CONFIG_HOME"])
        elif IS_WINDOWS:
            yazi_dir = Path(os.environ.get("APPDATA", "")) / "yazi" / "config"
        else:
            yazi_dir = Path(os.environ.get("XDG_CONFIG_HOME", Path.home() / ".config")) / "yazi"

    local_bin = bin_dir / f"retro_render{EXE_SUFFIX}"
    bin_sync = local_bin.exists() and sha256_file(local_bin) == sha256_file(RETRO_RENDER)
    tr.check(
        "install", "I2.2", f"Installed retro_render{EXE_SUFFIX} matches built binary",
        bin_sync,
        f"{local_bin}" if bin_sync else f"missing or stale: {local_bin}",
    )

    plugin_dst = yazi_dir / "plugins" / "retro-art.yazi"
    main_sync = (plugin_dst / "main.lua").exists() and sha256_file(plugin_dst / "main.lua") == sha256_file(PLUGIN_SRC_DIR / "main.lua")
    init_sync = (plugin_dst / "init.lua").exists() and sha256_file(plugin_dst / "init.lua") == sha256_file(PLUGIN_SRC_DIR / "init.lua")
    tr.check(
        "install", "I2.3", "Installed retro-art.yazi/{main,init}.lua in sync",
        main_sync and init_sync,
        f"main.lua={main_sync}, init.lua={init_sync} ({plugin_dst})",
    )

    yazi_toml = yazi_dir / "yazi.toml"
    if not yazi_toml.exists():
        tr.check("install", "I2.4", "yazi.toml valid TOML with url= rules", False, f"missing {yazi_toml}")
        return

    raw_bytes = yazi_toml.read_bytes()
    has_bom = raw_bytes.startswith(b"\xef\xbb\xbf")
    try:
        cfg = tomllib.loads(raw_bytes.decode("utf-8"))
        plugin_tbl = cfg.get("plugin", {})
        prev_rules = [r for r in plugin_tbl.get("prepend_previewers", []) if r.get("run") == "retro-art"]
        prel_rules = [r for r in plugin_tbl.get("prepend_preloaders", []) if r.get("run") == "retro-art"]
        prev_url = prev_rules[0].get("url", "") if prev_rules else ""
        missing_ext = [e for e in sorted(SUPPORTED_EXTS) if e not in prev_url.lower()]
        ok_toml = (not has_bom) and bool(prev_rules) and bool(prel_rules) and (not missing_ext) and all("name" not in r for r in prev_rules)
        tr.check(
            "install", "I2.4", "yazi.toml valid TOML with Yazi 25/26 url= rules",
            ok_toml,
            f"BOM={has_bom}, previewers={len(prev_rules)}, preloaders={len(prel_rules)}, missing_ext={missing_ext}",
        )
    except Exception as e:
        tr.check("install", "I2.4", "yazi.toml valid TOML with Yazi 25/26 url= rules", False, f"TOML parse error: {e}")


def collect_test_files(tmpdir: Path) -> list[dict]:
    files = []
    for p in sorted(EXAMPLES_DIR.iterdir(), key=lambda x: x.name.lower()):
        if not p.is_file():
            continue
        ext = p.suffix.lstrip(".").lower()
        if ext in SUPPORTED_EXTS:
            files.append({"path": str(p), "label": p.name, "ext": ext, "source": "examples"})

    xb_src = EXAMPLES_DIR / "misfit_LetsGoCrazy.xb"
    if xb_src.exists():
        xbin_copy = tmpdir / "misfit_LetsGoCrazy.xbin"
        shutil.copyfile(xb_src, xbin_copy)
        files.append({"path": str(xbin_copy), "label": "misfit_LetsGoCrazy.xbin (alias)", "ext": "xbin", "source": "fixture"})

    if CAST_FIXTURE.exists():
        files.append({"path": str(CAST_FIXTURE), "label": "sample.cast (fixture)", "ext": "cast", "source": "fixture"})

    return files


def suite_lua_harness(tr: TestRunner, tmpdir: Path, files: list[dict]) -> None:
    print("\n=== Suite 3: Yazi Lua Plugin Harness (real main.lua + retro_render) ===")
    nvim = shutil.which("nvim")
    if not nvim:
        tr.check("lua", "L0", "Neovim LuaJIT runtime available", False, "nvim not found on PATH")
        return

    cache_dir = tmpdir / "yazi_cache"
    cache_dir.mkdir(parents=True, exist_ok=True)
    unsupported = tmpdir / "readme.txt"
    unsupported.write_text("plain text file\n", encoding="utf-8")

    manifest = {
        "files": files,
        "unsupported_file": str(unsupported),
        "missing_file": str(tmpdir / "does_not_exist.nfo"),
        "seek_cases": [
            {"path": str(EXAMPLES_DIR / "Luciano-6-FreedomTrainGameCities.ans"), "label": "Luciano-6.ans (skip=2 crop)", "skip": 2, "expect_flag": "--crop-y"},
            {"path": str(EXAMPLES_DIR / "dont-worry.vt"), "label": "dont-worry.vt (skip=10 percent)", "skip": 10, "expect_flag": "--percent"},
            {"path": str(EXAMPLES_DIR / "BEAR.RIP"), "label": "BEAR.RIP (skip=10 percent)", "skip": 10, "expect_flag": "--percent"},
            {"path": str(CAST_FIXTURE), "label": "sample.cast (skip=10 percent)", "skip": 10, "expect_flag": "--percent"},
            {"path": str(EXAMPLES_DIR / "test.dur"), "label": "test.dur (skip=1 frame)", "skip": 1, "expect_flag": "--time"},
        ],
    }
    manifest_path = tmpdir / "manifest.json"
    results_path = tmpdir / "lua_results.json"
    manifest_path.write_text(json.dumps(manifest, indent=2), encoding="utf-8")

    env = os.environ.copy()
    env["RETRO_RENDER"] = str(RETRO_RENDER)

    rc, out, err, ms = run_cmd(
        [nvim, "--headless", "--clean", "-l", str(LUA_HARNESS), str(PLUGIN_SRC_DIR), str(cache_dir), str(manifest_path), str(results_path)],
        env=env,
        timeout=120,
    )
    if not results_path.exists():
        tr.check("lua", "L0", "LuaJIT harness executed", False, f"exit={rc}, stderr={err.strip()}")
        return

    lua_rep = json.loads(results_path.read_text(encoding="utf-8"))
    for c in lua_rep.get("cases", []):
        ok = bool(c["ok"])
        detail = c["detail"]
        extra = {}
        cache_png = c.get("cache_png")
        if ok and cache_png:
            info = inspect_png(Path(cache_png))
            extra["png"] = info
            if not info.get("valid") or not info.get("non_blank"):
                ok = False
                detail += f" | PNG CHECK FAILED: {info}"
            else:
                detail += f" | PNG {info['width']}x{info['height']} ({info['unique_colors']} colors, {info['non_bg_pct']}% fg)"
        tr.check("lua", c["id"], c["name"], ok, detail, extra)


def suite_format_matrix(tr: TestRunner, tmpdir: Path, files: list[dict]) -> list[dict]:
    print("\n=== Suite 4: Full Format & examples/ Matrix (retro_probe + retro_render --preview) ===")
    matrix_rows = []
    out_dir = tmpdir / "matrix_pngs"
    out_dir.mkdir(parents=True, exist_ok=True)

    for idx, item in enumerate(files, start=1):
        src = Path(item["path"])
        label = item["label"]
        ext = item["ext"]

        rc_p, out_p, err_p, _ = run_cmd([str(RETRO_PROBE), str(src)])
        rc_rp, out_rp, _, _ = run_cmd([str(RETRO_RENDER), str(src), "--probe"])
        kv = parse_kv(out_rp)

        png_path = out_dir / f"{idx:02d}_{src.name}.png"
        rc_r, _, err_r, render_ms = run_cmd([str(RETRO_RENDER), str(src), "--preview", "--out", str(png_path)])
        png_info = inspect_png(png_path) if png_path.exists() else {"valid": False, "error": err_r.strip()}

        fmt_id = int(kv.get("format", "0"))
        fmt_name = FORMAT_NAMES.get(fmt_id, str(fmt_id))
        cols = int(kv.get("cols", "0"))
        rows = int(kv.get("rows", "0"))
        animated = int(kv.get("animated", "0"))
        frames = int(kv.get("frames", "0"))
        baud = int(kv.get("baud", "0"))

        ok = (rc_p == 0) and (rc_rp == 0) and (rc_r == 0) and png_info.get("valid", False) and png_info.get("non_blank", False)
        detail = (
            f"fmt={fmt_name} {png_info.get('width', 0)}x{png_info.get('height', 0)} "
            f"anim={animated} frames={frames} colors={png_info.get('unique_colors', 0)} "
            f"fg={png_info.get('non_bg_pct', 0)}% ({render_ms:.1f}ms)"
        )
        row = {
            "label": label,
            "ext": ext,
            "source": item["source"],
            "file_bytes": src.stat().st_size,
            "format": fmt_name,
            "cols": cols,
            "rows": rows,
            "width": png_info.get("width", 0),
            "height": png_info.get("height", 0),
            "animated": animated,
            "frames": frames,
            "baud": baud,
            "png_bytes": png_info.get("bytes", 0),
            "unique_colors": png_info.get("unique_colors", 0),
            "non_bg_pct": png_info.get("non_bg_pct", 0.0),
            "render_ms": round(render_ms, 1),
            "ok": ok,
        }
        matrix_rows.append(row)
        tr.check("matrix", f"M4.{idx:02d}", label, ok, detail, row)

    covered = {r["ext"] for r in matrix_rows if r["ok"]}
    missing = sorted(SUPPORTED_EXTS - covered)
    tr.check(
        "matrix", "M4.ALL", "All 10 supported extensions covered & passed",
        not missing,
        f"covered={len(covered)}/10" if not missing else f"missing={missing}",
    )

    cast_rows = [r for r in matrix_rows if r["ext"] == "cast"]
    cast_ok = bool(cast_rows) and cast_rows[0]["format"] == "CAST" and cast_rows[0]["animated"] == 1 and cast_rows[0]["unique_colors"] >= 4
    tr.check(
        "matrix", "M4.CAST", "asciicast v2 (.cast) detected as animated CAST",
        cast_ok,
        f"fmt={cast_rows[0]['format']} anim={cast_rows[0]['animated']} colors={cast_rows[0]['unique_colors']}" if cast_rows else "missing cast fixture",
    )
    return matrix_rows


def suite_release_package(tr: TestRunner, tmpdir: Path, archive: Path) -> None:
    print(f"\n=== Suite 5: Release Package Lifecycle ({archive.name}) ===")
    expected_ver = VERSION_FILE.read_text(encoding="utf-8").strip()

    if not archive.exists():
        tr.check("package", "P5.1", "Release archive exists & extracts cleanly", False, f"missing {archive}")
        return

    extract_root = tmpdir / "pkg_extract"
    extract_root.mkdir(parents=True, exist_ok=True)
    if archive.suffix == ".zip":
        with zipfile.ZipFile(archive, "r") as zf:
            zf.extractall(extract_root)
    else:
        with tarfile.open(archive, "r:gz") as tf:
            tf.extractall(extract_root)

    pkg_dirs = [p for p in extract_root.iterdir() if p.is_dir()]
    pkg_dir = pkg_dirs[0] if pkg_dirs else extract_root

    required = [
        pkg_dir / "VERSION",
        pkg_dir / "README.txt",
        pkg_dir / "bin" / f"retro_render{EXE_SUFFIX}",
        pkg_dir / "bin" / f"retro_probe{EXE_SUFFIX}",
        pkg_dir / "plugin" / "retro-art.yazi" / "main.lua",
        pkg_dir / "plugin" / "retro-art.yazi" / "init.lua",
        pkg_dir / "plugin" / "retro-art.yazi" / "VERSION",
        pkg_dir / "samples" / "sample.ans",
        pkg_dir / "samples" / "sample.cast",
    ]
    if IS_WINDOWS:
        required += [pkg_dir / "install.bat", pkg_dir / "status.bat", pkg_dir / "uninstall.bat", pkg_dir / "yazi_manage.ps1"]
    else:
        required += [pkg_dir / "install.sh", pkg_dir / "status.sh", pkg_dir / "uninstall.sh", pkg_dir / "yazi_manage.sh"]

    missing_files = [str(p.relative_to(pkg_dir)) for p in required if not p.exists()]
    tr.check(
        "package", "P5.1", "Release archive extracts with all required files",
        not missing_files,
        f"{archive.stat().st_size} bytes, root={pkg_dir.name}" if not missing_files else f"missing={missing_files}",
    )
    if missing_files:
        return

    def pkg_cmd(script: str, extra_args: list[str]) -> tuple[int, str, str, float]:
        if IS_WINDOWS:
            return run_cmd(["cmd", "/c", str(pkg_dir / f"{script}.bat"), *extra_args], cwd=pkg_dir)
        return run_cmd([str(pkg_dir / f"{script}.sh"), *extra_args], cwd=pkg_dir)

    sandbox_yazi = tmpdir / "sandbox_yazi_missing"
    sandbox_bin = tmpdir / "sandbox_bin"
    common = ["--yazi-dir", str(sandbox_yazi), "--bin-dir", str(sandbox_bin)]
    no_path = ["--no-path"] if IS_WINDOWS else []

    # P5.2: Missing Yazi dir produces friendly warning and exits 2 without writing files
    rc, out, err, _ = pkg_cmd("install", [*common, *no_path])
    combined = out + "\n" + err
    ok_miss = (rc == 2) and ("not found" in combined.lower()) and ("--init" in combined) and (not sandbox_yazi.exists()) and (not sandbox_bin.exists())
    tr.check(
        "package", "P5.2", "install warns cleanly when Yazi dir is missing",
        ok_miss,
        f"exit={rc}, has --init hint={'--init' in combined}, created_dir={sandbox_yazi.exists()}",
    )

    # P5.3: status before install reports NOT INSTALLED (exit 3)
    rc, out, _, _ = pkg_cmd("status", common)
    tr.check(
        "package", "P5.3", "status before install reports NOT INSTALLED",
        rc == 3 and "NOT INSTALLED" in out,
        f"exit={rc}",
    )

    # P5.4: install --init creates Yazi dir and installs cleanly
    rc, out, err, _ = pkg_cmd("install", [*common, "--init", *no_path])
    ok_init = (rc == 0) and (sandbox_yazi / "yazi.toml").exists() and (sandbox_yazi / "plugins" / "retro-art.yazi" / "main.lua").exists() and (sandbox_bin / f"retro_render{EXE_SUFFIX}").exists()
    tr.check(
        "package", "P5.4", "install --init initializes Yazi dir & installs all",
        ok_init,
        f"exit={rc}, toml={(sandbox_yazi / 'yazi.toml').exists()}",
    )

    # P5.5: Idempotent upgrade against existing yazi.toml with other plugins & legacy rule
    (sandbox_yazi / "yazi.toml").write_text(
        '# existing user config\n'
        '[mgr]\n'
        'show_hidden = true\n\n'
        '[plugin]\n'
        'prepend_previewers = [\n'
        '  { mime = "{audio,video}/*", run = "mediainfo" },\n'
        '  { name = "*.nfo", run = "retro-art" },\n'
        ']\n',
        encoding="utf-8",
    )
    rc, out, err, _ = pkg_cmd("install", [*common, *no_path])
    cfg = tomllib.loads((sandbox_yazi / "yazi.toml").read_text(encoding="utf-8"))
    prev = cfg.get("plugin", {}).get("prepend_previewers", [])
    prel = cfg.get("plugin", {}).get("prepend_preloaders", [])
    has_mediainfo = any(r.get("run") == "mediainfo" for r in prev)
    retro_prev = [r for r in prev if r.get("run") == "retro-art"]
    retro_prel = [r for r in prel if r.get("run") == "retro-art"]
    no_legacy = all("name" not in r for r in retro_prev)
    ok_upg = (rc == 0) and cfg.get("mgr", {}).get("show_hidden") is True and has_mediainfo and len(retro_prev) == 1 and len(retro_prel) == 1 and no_legacy
    tr.check(
        "package", "P5.5", "upgrade merges yazi.toml & replaces legacy rules",
        ok_upg,
        f"exit={rc}, mgr_kept={cfg.get('mgr', {}).get('show_hidden')}, mediainfo={has_mediainfo}, retro_prev={len(retro_prev)}, retro_prel={len(retro_prel)}",
    )

    # P5.6: status + live rendering self-test passes with installed version
    rc, out, err, _ = pkg_cmd("status", common)
    ok_stat = (rc == 0) and ("INSTALLED & HEALTHY" in out) and (expected_ver in out) and ("sample.ans" in out) and ("sample.cast" in out)
    tr.check(
        "package", "P5.6", f"status verifies v{expected_ver} & bundled sample renders",
        ok_stat,
        f"exit={rc}, healthy={'INSTALLED & HEALTHY' in out}",
    )

    # P5.7: uninstall removes plugin, binaries & retro-art rules while preserving user config
    rc, out, err, _ = pkg_cmd("uninstall", [*common, *no_path])
    cfg_after = tomllib.loads((sandbox_yazi / "yazi.toml").read_text(encoding="utf-8"))
    prev_after = cfg_after.get("plugin", {}).get("prepend_previewers", [])
    prel_after = cfg_after.get("plugin", {}).get("prepend_preloaders", [])
    still_retro = any(r.get("run") == "retro-art" for r in prev_after + prel_after)
    still_media = any(r.get("run") == "mediainfo" for r in prev_after)
    plugin_gone = not (sandbox_yazi / "plugins" / "retro-art.yazi").exists()
    bins_gone = (not (sandbox_bin / f"retro_render{EXE_SUFFIX}").exists()) and (not (sandbox_bin / f"retro_probe{EXE_SUFFIX}").exists())
    ok_uninst = (rc == 0) and plugin_gone and bins_gone and (not still_retro) and still_media and (cfg_after.get("mgr", {}).get("show_hidden") is True)
    tr.check(
        "package", "P5.7", "uninstall cleans plugin/bins/rules & keeps user cfg",
        ok_uninst,
        f"exit={rc}, plugin_gone={plugin_gone}, bins_gone={bins_gone}, user_kept={still_media}",
    )

    # P5.8: status after uninstall reports NOT INSTALLED
    rc, out, _, _ = pkg_cmd("status", common)
    tr.check(
        "package", "P5.8", "status after uninstall reports NOT INSTALLED",
        rc == 3 and "NOT INSTALLED" in out,
        f"exit={rc}",
    )

    # P5.9: uninstall is idempotent when already clean
    rc, _, _, _ = pkg_cmd("uninstall", [*common, *no_path])
    tr.check(
        "package", "P5.9", "repeated uninstall is idempotent",
        rc == 0,
        f"exit={rc}",
    )


def main() -> int:
    ap = argparse.ArgumentParser(description="Cross-platform Yazi retro-art plugin & release package test framework")
    ap.add_argument("--json", dest="json_out", help="Write full JSON test report to this path")
    ap.add_argument("--keep-artifacts", dest="keep_dir", help="Keep rendered PNGs and temp files in this directory")
    ap.add_argument("--skip-local-install", action="store_true", help="Skip checking real local Yazi install (Suite 2)")
    ap.add_argument("--yazi-dir", dest="yazi_dir", help="Override Yazi dir for Suite 2 check")
    ap.add_argument("--bin-dir", dest="bin_dir", help="Override bin dir for Suite 2 check")
    ap.add_argument("--archive", dest="archive", help="Path to release archive for Suite 5 (auto-detected if omitted)")
    args = ap.parse_args()

    if args.keep_dir:
        tmpdir = Path(args.keep_dir)
        tmpdir.mkdir(parents=True, exist_ok=True)
        cleanup = False
    else:
        tmpdir = Path(tempfile.mkdtemp(prefix="yazi_retro_test_"))
        cleanup = True

    tr = TestRunner()
    try:
        files = collect_test_files(tmpdir)
        suite_cli(tr, tmpdir)
        if not args.skip_local_install:
            suite_install(
                tr,
                yazi_dir=Path(args.yazi_dir) if args.yazi_dir else None,
                bin_dir=Path(args.bin_dir) if args.bin_dir else None,
            )
        suite_lua_harness(tr, tmpdir, files)
        matrix_rows = suite_format_matrix(tr, tmpdir, files)
        archive = Path(args.archive) if args.archive else expected_release_archive()
        suite_release_package(tr, tmpdir, archive)

        passed = sum(1 for r in tr.results if r["ok"])
        failed = sum(1 for r in tr.results if not r["ok"])
        print(f"\n=== SUMMARY ({platform.system()} {platform.machine()}): {passed} PASSED, {failed} FAILED (total {len(tr.results)}) ===")

        if args.json_out:
            Path(args.json_out).write_text(
                json.dumps(
                    {
                        "platform": f"{platform.system()} {platform.machine()}",
                        "passed": passed,
                        "failed": failed,
                        "total": len(tr.results),
                        "results": tr.results,
                        "matrix": matrix_rows,
                    },
                    indent=2,
                ),
                encoding="utf-8",
            )
        return 0 if failed == 0 else 1
    finally:
        if cleanup:
            shutil.rmtree(tmpdir, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
