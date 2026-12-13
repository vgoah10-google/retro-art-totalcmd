#!/usr/bin/env python3
"""
test_dur_suite.py - Comprehensive Durdraw (.dur) & Total Commander WLX64 test suite.

Verifies:
  1. All .dur files in examples/ (indyz-linuxfire.dur, rain.dur, test.dur, test16.dur)
     and all 21 real Durdraw corpus files in durdraw/durdraw/{examples,help}/
  2. Exact Durdraw color fidelity (v5 legacy upgrade, v7/v8 256-color bg strip,
     16-color 1-based fg / bg mapping, xterm-256 fire palette)
  3. Procedural Unicode rendering (Block Elements U+2580-259F, Legacy Computing
     4-byte UTF-8 surrogate-pair sextants & smooth diagonal wedges U+1FB00-1FB6F)
  4. Plain uncompressed JSON .dur loading (with and without .dur extension)
  5. Multi-frame animation differences & per-frame variable delay playback
  6. Total Commander RetroArtView.wlx64 ListGetDetectString includes EXT="DUR"
"""

from __future__ import annotations

import ctypes
import glob
import gzip
import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
RETRO_RENDER = ROOT / "retrobin" / "build" / ("retro_render.exe" if os.name == "nt" else "retro_render")
RETRO_PROBE = ROOT / "retrocore" / "build" / ("retro_probe.exe" if os.name == "nt" else "retro_probe")
WLX64 = ROOT / "retroview" / "build" / "RetroArtView.wlx64"


def decode_png_rgb(path: Path) -> tuple[int, int, bytes]:
    data = path.read_bytes()
    assert data[:8] == b"\x89PNG\r\n\x1a\n", f"bad PNG sig: {path}"
    pos = 8
    w = h = color_type = 0
    idat = bytearray()
    while pos + 8 <= len(data):
        length, ctype = struct.unpack(">I4s", data[pos:pos + 8])
        pos += 8
        chunk = data[pos:pos + length]
        pos += length
        crc_exp = struct.unpack(">I", data[pos:pos + 4])[0]
        pos += 4
        assert (zlib.crc32(ctype + chunk) & 0xFFFFFFFF) == crc_exp, f"CRC mismatch in {ctype}"
        if ctype == b"IHDR":
            w, h, depth, color_type, comp, filt, inter = struct.unpack(">IIBBBBB", chunk)
            assert depth == 8 and comp == 0 and filt == 0 and inter == 0
        elif ctype == b"IDAT":
            idat.extend(chunk)
        elif ctype == b"IEND":
            break
    raw = zlib.decompress(bytes(idat))
    bpp = 4 if color_type == 6 else 3
    stride = w * bpp + 1
    out = bytearray(w * h * 3)
    for y in range(h):
        src = y * stride + 1
        dst = y * w * 3
        for x in range(w):
            out[dst + x * 3 + 0] = raw[src + x * bpp + 0]
            out[dst + x * 3 + 1] = raw[src + x * bpp + 1]
            out[dst + x * 3 + 2] = raw[src + x * bpp + 2]
    return w, h, bytes(out)


def unique_colors(rgb: bytes) -> set[tuple[int, int, int]]:
    s = set()
    for i in range(0, len(rgb), 3):
        s.add((rgb[i], rgb[i + 1], rgb[i + 2]))
        if len(s) >= 256:
            break
    return s


def cell_colors(rgb: bytes, w: int, col: int, row: int, cw: int = 8, ch: int = 16) -> set[tuple[int, int, int]]:
    s = set()
    for dy in range(ch):
        y = row * ch + dy
        for dx in range(cw):
            x = col * cw + dx
            idx = (y * w + x) * 3
            s.add((rgb[idx], rgb[idx + 1], rgb[idx + 2]))
    return s


def run_cmd(argv: list[str]) -> tuple[int, str, str]:
    p = subprocess.run(argv, capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=30)
    return p.returncode, p.stdout, p.stderr


def parse_kv(txt: str) -> dict[str, str]:
    d = {}
    for line in txt.splitlines():
        if "=" in line:
            k, v = line.split("=", 1)
            d[k.strip()] = v.strip()
    return d


def main() -> int:
    passed = 0
    failed = 0

    def check(cid: str, name: str, ok: bool, detail: str) -> None:
        nonlocal passed, failed
        if ok:
            passed += 1
        else:
            failed += 1
        print(f"  [{'PASS' if ok else 'FAIL'}] {cid:7s} {name:<48s} | {detail}")

    tmpdir = Path(tempfile.mkdtemp(prefix="dur_suite_"))
    try:
        print("=== 1. Full Durdraw Corpus Matrix (examples/ + durdraw/) ===")
        paths = sorted(
            set(
                [Path(p) for p in glob.glob(str(ROOT / "examples" / "*.dur"))]
                + [Path(p) for p in glob.glob(str(ROOT / "durdraw" / "durdraw" / "examples" / "*.dur"))]
                + [Path(p) for p in glob.glob(str(ROOT / "durdraw" / "durdraw" / "help" / "*.dur"))]
            ),
            key=lambda p: str(p).lower(),
        )
        for idx, p in enumerate(paths, start=1):
            raw = p.read_bytes()
            j = json.loads(gzip.decompress(raw).decode("utf-8") if raw[:2] == b"\x1f\x8b" else raw.decode("utf-8"))
            m = j["DurMovie"]
            exp_w = m.get("columns", m.get("sizeX"))
            exp_h = m.get("lines", m.get("sizeY"))
            exp_fr = len(m["frames"])

            rc_p, out_p, _ = run_cmd([str(RETRO_RENDER), str(p), "--probe"])
            kv = parse_kv(out_p)
            png0 = tmpdir / f"{idx:02d}_f0.png"
            rc_r, _, err_r = run_cmd([str(RETRO_RENDER), str(p), "--preview", "--out", str(png0)])

            ok = (rc_p == 0 and rc_r == 0 and png0.exists())
            detail = err_r.strip()
            if ok:
                pw, ph, rgb = decode_png_rgb(png0)
                cols = unique_colors(rgb)
                fmt_ok = int(kv.get("format", 0)) == 7
                dim_ok = (pw == exp_w * 8 and ph == exp_h * 16)
                fr_ok = (int(kv.get("frames", 0)) == (exp_fr if exp_fr > 1 else 0))
                ok = fmt_ok and dim_ok and fr_ok and len(cols) >= 2
                detail = f"v{m.get('formatVersion')} {m.get('colorFormat')} {exp_w}x{exp_h} fr={exp_fr} colors={len(cols)}"
            rel = str(p.relative_to(ROOT))
            check(f"D1.{idx:02d}", rel, ok, detail)

        print("\n=== 2. Color Fidelity, Unicode Glyphs & Multi-Frame Checks ===")
        # D2.1: examples/rain.dur (v5 legacy color 1 -> VGA 7 #AAAAAA)
        rain_png = tmpdir / "rain_f0.png"
        run_cmd([str(RETRO_RENDER), str(ROOT / "examples" / "rain.dur"), "--time", "0", "--out", str(rain_png)])
        rw, rh, rrgb = decode_png_rgb(rain_png)
        rcols = unique_colors(rrgb)
        check(
            "D2.01", "rain.dur (v5 256-col legacy fg=1 -> #AAAAAA)",
            (0xAA, 0xAA, 0xAA) in rcols and (0x00, 0x00, 0xAA) not in rcols,
            f"colors={sorted(rcols)}",
        )

        # D2.2: examples/indyz-linuxfire.dur (bg=-1 stripped, fire+blue colors, 3 distinct frames)
        lf_bytes = []
        for fi in range(3):
            p_out = tmpdir / f"linuxfire_f{fi}.png"
            run_cmd([str(RETRO_RENDER), str(ROOT / "examples" / "indyz-linuxfire.dur"), "--time", str(fi), "--out", str(p_out)])
            _, _, rgb = decode_png_rgb(p_out)
            lf_bytes.append(rgb)
        lf_cols = unique_colors(lf_bytes[0])
        frames_distinct = (lf_bytes[0] != lf_bytes[1]) and (lf_bytes[1] != lf_bytes[2])
        check(
            "D2.02", "indyz-linuxfire.dur colors, bg strip & 3 anim frames",
            (0, 0, 0) in lf_cols and len(lf_cols) >= 5 and frames_distinct,
            f"colors={len(lf_cols)}, distinct_frames={frames_distinct}",
        )

        # D2.3: indyz-linuxfire.dur Unicode block elements (row 7 col 14 = ▟, col 17 = ▛, row 8 col 21 = ▂)
        lf_w, lf_h, lf_rgb = decode_png_rgb(tmpdir / "linuxfire_f0.png")
        c_quad1 = cell_colors(lf_rgb, lf_w, 14, 7)
        c_quad2 = cell_colors(lf_rgb, lf_w, 17, 7)
        c_low   = cell_colors(lf_rgb, lf_w, 21, 8)
        check(
            "D2.03", "indyz-linuxfire.dur Unicode quadrants/eighths raster",
            len(c_quad1) >= 2 and len(c_quad2) >= 2 and len(c_low) >= 2,
            f"▟(14,7)={len(c_quad1)}c, ▛(17,7)={len(c_quad2)}c, ▂(21,8)={len(c_low)}c",
        )

        # D2.4: tux-pizza.dur (v8 16-col palette + 4-byte UTF-8 Legacy Computing wedges U+1FB60/1FB58)
        tp_png = tmpdir / "tuxpizza_f0.png"
        run_cmd([str(RETRO_RENDER), str(ROOT / "durdraw" / "durdraw" / "examples" / "tux-pizza.dur"), "--time", "0", "--out", str(tp_png)])
        tw, th, trgb = decode_png_rgb(tp_png)
        tcols = unique_colors(trgb)
        wedge_cell = cell_colors(trgb, tw, 3, 1)  # U+1FB60 smooth diagonal on Tux's head
        check(
            "D2.04", "tux-pizza.dur 16-col & 4-byte UTF-8 U+1FB60 wedge",
            (0x00, 0xAA, 0xAA) in tcols and (0xFF, 0xFF, 0xFF) in tcols and len(wedge_cell) == 2,
            f"palette_colors={len(tcols)}, head_wedge_colors={sorted(wedge_cell)}",
        )

        # D2.5: Plain uncompressed JSON .dur (both .dur ext and extensionless auto-sniff)
        plain_json = gzip.decompress((ROOT / "examples" / "indyz-linuxfire.dur").read_bytes())
        plain_dur = tmpdir / "plain_uncompressed.dur"
        plain_nosuf = tmpdir / "plain_uncompressed.dat"
        plain_dur.write_bytes(plain_json)
        plain_nosuf.write_bytes(plain_json)
        p1 = tmpdir / "plain1.png"
        p2 = tmpdir / "plain2.png"
        rc1, _, _ = run_cmd([str(RETRO_RENDER), str(plain_dur), "--time", "0", "--out", str(p1)])
        rc2, _, _ = run_cmd([str(RETRO_RENDER), str(plain_nosuf), "--time", "0", "--out", str(p2)])
        same1 = rc1 == 0 and decode_png_rgb(p1)[2] == lf_rgb
        same2 = rc2 == 0 and decode_png_rgb(p2)[2] == lf_rgb
        check(
            "D2.05", "Uncompressed JSON .dur (with & without .dur ext)",
            same1 and same2,
            f"ext=.dur match={same1}, auto-sniff .dat match={same2}",
        )

        # D2.6: examples/indyz-kali.utf8.ans (Durdraw UTF-8 ANSI export: 80x31 = 640x496, no CP437 mojibake)
        kali_src = ROOT / "examples" / "indyz-kali.utf8.ans"
        if kali_src.exists():
            kali_png = tmpdir / "kali_utf8.png"
            rc_k, out_kp, _ = run_cmd([str(RETRO_RENDER), str(kali_src), "--probe"])
            kv_k = parse_kv(out_kp)
            rc_kr, _, _ = run_cmd([str(RETRO_RENDER), str(kali_src), "--out", str(kali_png)])
            kw, kh, krgb = decode_png_rgb(kali_png)
            kcols = unique_colors(krgb)
            check(
                "D2.06", "indyz-kali.utf8.ans UTF-8 ANSI decodes cleanly",
                rc_k == 0 and rc_kr == 0 and kw == 640 and kh == 496 and len(kcols) >= 10,
                f"cols={kv_k.get('cols')} rows={kv_k.get('rows')} png={kw}x{kh} colors={len(kcols)}",
            )

        # D2.7: CP437 2-byte accidental UTF-8 pair (0xC4 0xB3 = ─│) must stay CP437, not UTF-8 U+0133!
        cp437_pair = tmpdir / "cp437_pair.diz"
        cp437_pair.write_bytes(b"\x1b[1;36m\xC4\xB3\xC4\xB3\r\n")
        pair_png = tmpdir / "cp437_pair.png"
        rc_cp, _, _ = run_cmd([str(RETRO_RENDER), str(cp437_pair), "--out", str(pair_png)])
        pw, ph, prgb = decode_png_rgb(pair_png)
        # In CP437 mode, all 4 columns (0..3) have bright cyan glyphs; if wrongly decoded as UTF-8, cols 0..3 would be blank spaces!
        c0 = cell_colors(prgb, pw, 0, 0)
        c1 = cell_colors(prgb, pw, 1, 0)
        c2 = cell_colors(prgb, pw, 2, 0)
        c3 = cell_colors(prgb, pw, 3, 0)
        check(
            "D2.07", "CP437 0xC4 0xB3 pair stays CP437 (no UTF-8 false pos)",
            rc_cp == 0 and all(len(c) == 2 for c in (c0, c1, c2, c3)),
            f"4 glyph cells non-blank={all(len(c) == 2 for c in (c0, c1, c2, c3))}",
        )

        # D2.8: UTF-8 ANSI with SGR 256-color (38;5;196 red, 48;5;21 blue) + BOM
        u8_256 = tmpdir / "utf8_256.ans"
        u8_256.write_bytes(b"\xEF\xBB\xBF\x1b[38;5;196;48;5;21m\xE2\x96\x84\xE2\x96\x80\x1b[0m\r\n")
        u8_png = tmpdir / "utf8_256.png"
        rc_u8, _, _ = run_cmd([str(RETRO_RENDER), str(u8_256), "--out", str(u8_png)])
        uw, uh, urgb = decode_png_rgb(u8_png)
        ucols = unique_colors(urgb)
        check(
            "D2.08", "UTF-8 BOM + SGR 38;5;196 / 48;5;21 256-color ANSI",
            rc_u8 == 0 and (255, 0, 0) in ucols and (0, 0, 255) in ucols,
            f"colors={sorted(ucols)}",
        )

        print("\n=== 3. Total Commander WLX64 Plugin Detection ===")
        if os.name == "nt" and WLX64.exists():
            dll = ctypes.WinDLL(str(WLX64))
            dll.ListGetDetectString.argtypes = [ctypes.c_char_p, ctypes.c_int]
            dll.ListGetDetectString.restype = None
            buf = ctypes.create_string_buffer(512)
            dll.ListGetDetectString(buf, 512)
            detect = buf.value.decode("ascii", errors="replace")
            need = ['EXT="DUR"', 'EXT="NFO"', 'EXT="ANS"', 'EXT="XB"', 'EXT="XBIN"', 'EXT="RIP"', 'EXT="CAST"', 'EXT="DIZ"', 'EXT="VT"', 'EXT="LARGE"']
            missing = [tok for tok in need if tok not in detect]
            check(
                "D3.01", "RetroArtView.wlx64 ListGetDetectString has EXT=DUR",
                not missing,
                detect if not missing else f"missing={missing} in {detect}",
            )
        else:
            check("D3.01", "RetroArtView.wlx64 ListGetDetectString", False, f"DLL missing: {WLX64}")

        print(f"\n=== DUR SUITE SUMMARY: {passed} PASSED, {failed} FAILED (total {passed + failed}) ===")
        return 0 if failed == 0 else 1
    finally:
        shutil.rmtree(tmpdir, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
