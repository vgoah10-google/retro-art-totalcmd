/**
 * Isolated Bun + Playwright driver.
 * Serves the repo root over HTTP, loads browsertest/probe.html in Chromium,
 * injects examples/BEAR.RIP into the real RIPtermJS, and reads the captured
 * F(341,152) pre-fill state + final result that ONLY the browser produces.
 *
 * Run:  bun run probe.ts
 */
import { chromium } from 'playwright';
import { createServer } from 'node:http';
import { readFile } from 'node:fs/promises';
import { extname, join, normalize } from 'node:path';

const ROOT = normalize(join(import.meta.dir, '..')); // repo root
const PORT = 8931;

const MIME: Record<string, string> = {
  '.html': 'text/html', '.js': 'text/javascript', '.css': 'text/css',
  '.png': 'image/png', '.jpg': 'image/jpeg', '.chr': 'application/octet-stream',
  '.rip': 'application/octet-stream', '.svg': 'image/svg+xml', '.json': 'application/json',
};

// Minimal static server rooted at the repo root.
const server = createServer(async (req, res) => {
  try {
    const url = new URL(req.url!, `http://localhost:${PORT}`);
    let p = normalize(decodeURIComponent(url.pathname));
    if (p.endsWith('/')) p += 'index.html';
    const file = join(ROOT, p);
    if (!file.startsWith(ROOT)) { res.writeHead(403); res.end(); return; }
    const data = await readFile(file);
    res.writeHead(200, { 'Content-Type': MIME[extname(file)] ?? 'application/octet-stream' });
    res.end(data);
  } catch {
    res.writeHead(404); res.end('not found');
  }
});
await new Promise<void>(r => server.listen(PORT, () => r()));

const browser = await chromium.launch({ headless: true });
const page = await browser.newPage({ viewport: { width: 900, height: 800 } });

page.on('console', m => { if (m.type() === 'error') console.log('[browser error]', m.text()); });
page.on('pageerror', e => console.log('[pageerror]', e.message));

await page.goto(`http://localhost:${PORT}/browsertest/probe.html`);
await page.waitForFunction(() => typeof (window as any).__runProbe === 'function');

// Load the RIP (argv[2] = path relative to repo root, default examples/BEAR.RIP).
const ripRel = process.argv[2] || 'examples/BEAR.RIP';
const ripPath = join(ROOT, ripRel);
const ripBytes = await readFile(ripPath);
const b64 = ripBytes.toString('base64');

const result = await page.evaluate(async (b64) => {
  const bin = atob(b64);
  const bytes = new Uint8Array(bin.length);
  for (let i = 0; i < bin.length; i++) bytes[i] = bin.charCodeAt(i);
  await (window as any).__runProbe(bytes, 'TEST.RIP');
  return (window as any).__probeResult;
}, b64);

// Always capture the FINAL framebuffer (base64) for exact diff vs my engine.
const finalB64 = await page.evaluate(() => (window as any).__finalFbB64 || null);

console.log('=== BROWSER (real RIPtermJS) RESULT ===');
console.log('captured pre-fill:', result.captured);
console.log('barrier (color-8) total pre-fill:', result.barrierTotalPre);
console.log('cyan (color-11) FINAL in browser:', result.cyanFinal);
console.log('barrier FINAL in browser:', result.barrierFinal);

if (result.preFill) {
  console.log('\n=== BROWSER pre-fill color-8 mask (x=328..358, y=138..160) ===');
  for (const r of result.preFill.mask) {
    console.log(`  y=${String(r.y).padStart(3)} ${r.row}`);
  }
  console.log('\n=== BROWSER color-8 OWNERS near muzzle (the command that drew each barrier px) ===');
  const owners = result.preFill.owners.filter((o: any) => o.x >= 336 && o.x <= 352 && o.y >= 190 && o.y <= 205);
  for (const o of owners) {
    console.log(`  (${o.x},${o.y}) <- [${o.idx}] ${o.cmd}`);
  }
}

// Save full result for offline diffing.
await Bun.write(join(import.meta.dir, 'browser_result.json'), JSON.stringify({ ...result, fullPreFillB64: undefined }, null, 2));
console.log('\nwrote browsertest/browser_result.json');

// Write the browser's FINAL indexed framebuffer for exact diff vs my engine.
if (finalB64) {
  const bin = Buffer.from(finalB64, 'base64');
  const outName = (process.env.RIP_FBOUT || 'browser_final.fbidx');
  await Bun.write(join(ROOT, 'build_out', outName), bin);
  console.log('wrote build_out/' + outName + ' (' + bin.length + ' bytes)');
}

await browser.close();
server.close();
