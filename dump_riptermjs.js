/* Headless harness: drive the REFERENCE RIPtermJS BGI.js in Node (no DOM),
 * replay examples/BEAR.RIP, and capture:
 *   1. the pre-fill color-8 mask right before the leaking F(341,152)
 *   2. which RIP command "owns" each color-8 pixel (via _putpixel hook)
 * Usage: node dump_riptermjs.js
 */
const fs = require('fs');
const path = require('path');

// ---- 1. Evaluate BGI.js (it's `class BGI {...}` with the `export` commented out) ----
const bgiSrc = fs.readFileSync(path.join(__dirname, 'RIPtermJS/src/BGI.js'), 'utf8');
const BGI = new Function(bgiSrc + '\nreturn BGI;')();

// ---- 2. Minimal 8-bit-indexed canvas 2D context mock ----
const W = 640, H = 350;
function makeCtx(width, height) {
  const pixels = new Uint8ClampedArray(width * height); // 1 byte per pixel (indexed)
  const imgData = {
    width, height,
    data: pixels,
    // BGI may use these ImageData-ish fields:
    colorSpace: 'srgb',
  };
  const ctx = {
    canvas: { width, height, addEventListener: () => {}, removeEventListener: () => {} },
    pixelFormat: 'A8', // signals indexed 8-bit
    createImageData: (w, h) => ({ width: w, height: h, data: new Uint8ClampedArray(w * h) }),
    getImageData: (x, y, w, h) => imgData,
    putImageData: () => {},
    // stubs for anything BGI might call (not used for indexed drawing):
    fillRect: () => {}, clearRect: () => {}, drawImage: () => {},
    setTransform: () => {}, save: () => {}, restore: () => {},
    beginPath: () => {}, arc: () => {}, fill: () => {}, stroke: () => {},
    set fillStyle(v) {}, get fillStyle() { return ''; },
    set strokeStyle(v) {}, get strokeStyle() { return ''; },
    getContextAttributes() { return { pixelFormat: 'A8' }; },
  };
  return ctx;
}

// ---- 3. Instantiate BGI with mocked ctx ----
const ctx = makeCtx(W, H);
const bgi = new BGI({ ctx, width: W, height: H, fontsPath: 'RIPtermJS/fonts' });
// Force indexed/buffered mode so this.pixels is the 1-byte indexed array.
bgi.isBuffered = true;
if (!(bgi.pixels instanceof Uint8ClampedArray)) {
  bgi.pixels = new Uint8ClampedArray(W * H);
}

// ---- 4. Track color-8 pixel ownership ----
let curCmdIdx = -1;
let curCmdRaw = '';
const ownerMap = new Map(); // "x,y" -> "[idx] CMD args"

const origPutPixelAbs = BGI.prototype._putpixel_abs;
BGI.prototype._putpixel_abs = function (x, y, color, wmode, buf) {
  if (color === 8) {
    const key = `${x},${y}`;
    if (!ownerMap.has(key)) ownerMap.set(key, `[${curCmdIdx}] ${curCmdRaw}`);
  }
  return origPutPixelAbs.apply(this, arguments);
};

// ---- 5. Parse BEAR.RIP into instructions ----
// RIP stream: after a 0x1A, instructions are introduced by '!', terminated by '|'.
const raw = fs.readFileSync(path.join(__dirname, 'examples/BEAR.RIP'), 'latin1');
const start = raw.indexOf('\x1A');
const stream = raw.slice(start + 1);

const instrs = [];
{
  let buf = '';
  let started = false;
  for (const ch of stream) {
    if (ch === '!') { started = true; buf = ''; continue; }
    if (!started) continue;
    if (ch === '|') { instrs.push(buf); buf = ''; }
    else buf += ch;
  }
  if (buf) instrs.push(buf);
}

// base-36 "mega" 2-digit parser (matches parseRIPargs '2' fmt)
function mega2(s) { return parseInt(s, 36); }
function parsePoly(args) {
  // parseRIPpoly: first 2 digits = npoints, then npoints * 2 coords of 2 digits each
  const n = mega2(args.slice(0, 2));
  const pts = [];
  for (let i = 0; i < n; i++) {
    const x = mega2(args.slice(2 + i * 4, 4 + i * 4));
    const y = mega2(args.slice(4 + i * 4, 6 + i * 4));
    pts.push(x, y);
  }
  return [n, pts];
}

// ---- 6. Hook _floodfill to freeze at the leaking fill ----
const origFloodFill = BGI.prototype._floodfill;
BGI.prototype._floodfill = function (x0, y0, border) {
  if (x0 === 341 && y0 === 152 && border === 8) {
    // Dump the FULL reference framebuffer as a compact indexed hex file + PPM-like text.
    const fs2 = require('fs');
    const buf = Buffer.alloc(W * H);
    for (let i = 0; i < W * H; i++) buf[i] = bgi.pixels[i] & 15;
    fs2.writeFileSync('build_out/ref_prefill.fbidx', buf);
    console.log(`wrote build_out/ref_prefill.fbidx (${W}x${H} indexed, ${W*H} bytes)`);
    // also dump a region around the seed for eyeballing
    console.log('=== REFERENCE pre-fill color-8 mask (hit F 341,152 border=8) ===');
    const x0c = 333, x1c = 354, y0r = 142, y1r = 156;
    let header = '     ';
    for (let c = x0c; c <= x1c; c++) header += (c % 10);
    console.log(header);
    for (let r = y0r; r <= y1r; r++) {
      let line = String(r).padStart(3) + ': ';
      for (let c = x0c; c <= x1c; c++) {
        const px = bgi.getpixel(c, r);
        line += (px === 8) ? '#' : (px === 11 ? 'B' : '.');
      }
      console.log(line);
    }
    process.exit(0);
  }
  return origFloodFill.apply(this, arguments);
};

// ---- 7. Replay instructions through the reference BGI ----
for (let i = 0; i < instrs.length; i++) {
  let inst = instrs[i];
  curCmdIdx = i;
  curCmdRaw = inst;
  if (!inst) continue;
  // strip leading level digit(s): '1'..'9' prefix (Level N). Level-0 has none.
  let cmd = inst[0];
  let args = inst.slice(1);
  if (cmd >= '1' && cmd <= '9') { cmd = inst[1]; args = inst.slice(2); }
  if (!cmd) continue;

  switch (cmd) {
    case 'c': bgi.setcolor(mega2(args.slice(0, 2))); break;               // set fg color
    case 'S': {                                                            // fill style
      const pat = mega2(args.slice(0, 2));
      const col = mega2(args.slice(2, 4));
      bgi.setfillstyle(pat, col);
      break;
    }
    case '=': {                                                            // line style
      const style = mega2(args.slice(0, 2));
      // user_pat is 4 digits
      const upat = mega2(args.slice(2, 6));
      const thick = mega2(args.slice(6, 8));
      bgi.setlinestyle(style, upat, thick);
      break;
    }
    case 'L': {                                                            // line
      const x0 = mega2(args.slice(0, 2)), y0 = mega2(args.slice(2, 4));
      const x1 = mega2(args.slice(4, 6)), y1 = mega2(args.slice(6, 8));
      bgi.line(x0, y0, x1, y1);
      break;
    }
    case 'B': {                                                            // bar
      const x0 = mega2(args.slice(0, 2)), y0 = mega2(args.slice(2, 4));
      const x1 = mega2(args.slice(4, 6)), y1 = mega2(args.slice(6, 8));
      bgi.bar(x0, y0, x1, y1);
      break;
    }
    case 'Z': {                                                            // bezier
      const nums = [];
      for (let k = 0; k < 18; k += 2) nums.push(mega2(args.slice(k, k + 2)));
      const cnt = nums.pop();
      bgi.drawbezier(cnt, nums);
      break;
    }
    case 'P': {                                                            // polygon outline
      const [n, pts] = parsePoly(args);
      bgi.drawpoly(n, pts);
      break;
    }
    case 'p': {                                                            // filled polygon
      const [n, pts] = parsePoly(args);
      bgi.fillpoly(n, pts);
      break;
    }
    case 'l': {                                                            // polyline
      const [n, pts] = parsePoly(args);
      bgi.drawpolyline(n, pts);
      break;
    }
    case 'F': {                                                            // flood fill
      const x = mega2(args.slice(0, 2)), y = mega2(args.slice(2, 4));
      const border = mega2(args.slice(4, 6));
      bgi.floodfill(x, y, border);
      break;
    }
    default:
      // skip text ('@'), buttons, etc. -- not needed for the muzzle barrier
      break;
  }
}
console.log('Finished replay without hitting F(341,152).');
