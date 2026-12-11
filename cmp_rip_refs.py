#!/usr/bin/env python3
"""Compare my RIP engine output against the bundled RIPtermJS reference PNGs.
Renders each bundled .RIP with retro_render and scores pixel similarity vs the
reference .png (both native 640x350)."""
import io, os, sys, subprocess, struct, zlib

sys.stdout = io.TextIOWrapper(sys.stdout.buffer, encoding='utf-8', errors='replace')
ROOT = os.path.dirname(os.path.abspath(__file__))
CLI = os.path.join(ROOT, 'retrobin', 'build', 'retro_render.exe')
RIPS = os.path.join(ROOT, 'RIPtermJS', 'rips')


def read_png(p):
    d = open(p, 'rb').read()
    pos = 8; w = h = 0; idat = b''; ct = 0; pal = None
    trns = None
    while pos < len(d):
        ln = struct.unpack('>I', d[pos:pos+4])[0]
        typ = d[pos+4:pos+8]; data = d[pos+8:pos+8+ln]
        if typ == b'IHDR':
            w, h, bd, ct = struct.unpack('>IIBB', data[:10])
        elif typ == b'PLTE':
            pal = [(data[i], data[i+1], data[i+2]) for i in range(0, len(data), 3)]
        elif typ == b'tRNS':
            trns = data
        elif typ == b'IDAT':
            idat += data
        pos += 12 + ln
    raw = zlib.decompress(idat)
    ch = {0:1, 2:3, 3:1, 4:2, 6:4}[ct]
    stride = w * ch
    rows = []
    prev = bytearray(stride); i = 0
    for y in range(h):
        f = raw[i]; i += 1
        line = bytearray(raw[i:i+stride]); i += stride
        for x in range(stride):
            a = line[x-ch] if x >= ch else 0
            b = prev[x]; c = prev[x-ch] if x >= ch else 0
            if f == 1: line[x] = (line[x] + a) & 255
            elif f == 2: line[x] = (line[x] + b) & 255
            elif f == 3: line[x] = (line[x] + (a+b)//2) & 255
            elif f == 4:
                pp = a+b-c; pa, pb, pc = abs(pp-a), abs(pp-b), abs(pp-c)
                pr = a if (pa <= pb and pa <= pc) else (b if pb <= pc else c)
                line[x] = (line[x] + pr) & 255
        prev = line; rows.append(bytes(line))
    def px(x, y):
        o = x*ch
        row = rows[y]
        if ct == 3:
            idx = row[o]
            r,g,b = pal[idx] if idx < len(pal) else (0,0,0)
            # approximate transparency as background; ignore alpha
            return (r,g,b)
        if ct == 0:
            v = row[o]; return (v,v,v)
        if ct == 4:
            v = row[o]; return (v,v,v)
        return (row[o], row[o+1], row[o+2])
    return w, h, px


def render(rip):
    out = os.path.join(ROOT, 'build_out', '_cmp.png')
    if os.path.exists(out): os.remove(out)
    r = subprocess.run([CLI, rip, '--out', out], capture_output=True)
    if not os.path.exists(out): return None
    return out


def score(rip, ref, legacy_row_map=False):
    # My engine outputs 640x400 (stretched via sy = myy * 350 // 400).
    # Reference is 640x350.  The exact inverse of floor(myy * rh / mh) == y is
    # ceil(y * mh / rh) = (y * mh + rh - 1) // rh (0/350 row mismatches, vs
    # 300/350 rows shifted by -1 under floor(y * mh / rh)).
    my = render(rip)
    if not my: return None, 'render failed'
    mw, mh, mp = read_png(my)
    rw, rh, rp = read_png(ref)
    total = 0; diff = 0
    for y in range(rh):
        if legacy_row_map:
            myy = min(mh - 1, y * mh // rh)
        else:
            myy = min(mh - 1, (y * mh + rh - 1) // rh)
        for x in range(0, rw, 2):  # sample every 2nd px for speed
            a = rp(x, y); b = mp(x, myy)
            d = abs(a[0]-b[0]) + abs(a[1]-b[1]) + abs(a[2]-b[2])
            total += 765
            diff += d
    return (1.0 - diff/total) if total else None, None


def main():
    import glob
    legacy_row_map = ('--legacy-row-map' in sys.argv[1:])
    dirs = ['set1','set2','set3','bugs','test']
    results = []
    for dname in dirs:
        ddir = os.path.join(RIPS, dname)
        if not os.path.isdir(ddir): continue
        for rip in sorted(glob.glob(os.path.join(ddir, '*.RIP'))):
            base = os.path.splitext(rip)[0]
            ref = base + '.png'
            if not os.path.exists(ref): continue
            s, err = score(rip, ref, legacy_row_map=legacy_row_map)
            name = os.path.basename(rip)
            if s is None:
                results.append((name, -1, err))
            else:
                results.append((name, s, None))
    results.sort(key=lambda r: -r[1])
    print(f"{'file':<20} {'similarity':>10}")
    print('-'*32)
    for name, s, err in results:
        if s < 0:
            print(f"{name:<20} {'ERR':>10} {err}")
        else:
            print(f"{name:<20} {s*100:>9.1f}%")
    good = sum(1 for _,s,_ in results if s >= 0.90)
    print(f"\n{good}/{len(results)} files >= 90% similar")

if __name__ == '__main__':
    main()
