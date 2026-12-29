#!/usr/bin/env node
// Clean-room V8 WebAssembly end-to-end verification test for ClassicMac Web.
// Usage: node web/verify_wasm.mjs [--dist-dir /path/to/dist] [--out-dir /tmp/dir] [--test-file /path/to/app.sit]

import fs from 'node:fs';
import path from 'node:path';
import zlib from 'node:zlib';
import { createRequire } from 'node:module';
import { fileURLToPath } from 'node:url';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const require = createRequire(import.meta.url);

function parseArgs(argv) {
  const opts = { distDir: path.join(__dirname, 'dist'), outDir: null, testFile: null };
  for (let i = 2; i < argv.length; ++i) {
    if (argv[i] === '--dist-dir' && argv[i + 1]) opts.distDir = argv[++i];
    else if (argv[i] === '--out-dir' && argv[i + 1]) opts.outDir = argv[++i];
    else if (argv[i] === '--test-file' && argv[i + 1]) opts.testFile = argv[++i];
  }
  return opts;
}

function crc32(buf) {
  let c = 0xFFFFFFFF;
  for (let i = 0; i < buf.length; ++i) {
    c ^= buf[i];
    for (let k = 0; k < 8; ++k) c = (c & 1) ? (0xEDB88320 ^ (c >>> 1)) : (c >>> 1);
  }
  return (c ^ 0xFFFFFFFF) >>> 0;
}

function pngChunk(type, data) {
  const len = Buffer.alloc(4);
  len.writeUInt32BE(data.length, 0);
  const t = Buffer.from(type, 'ascii');
  const crc = Buffer.alloc(4);
  crc.writeUInt32BE(crc32(Buffer.concat([t, data])), 0);
  return Buffer.concat([len, t, data, crc]);
}

function writeRGBAtoPNG(outPath, w, h, rgba) {
  const stride = w * 4;
  const raw = Buffer.alloc((stride + 1) * h);
  for (let y = 0; y < h; ++y) {
    raw[y * (stride + 1)] = 0; // filter None
    Buffer.from(rgba.buffer, rgba.byteOffset + y * stride, stride).copy(raw, y * (stride + 1) + 1);
  }
  const ihdr = Buffer.alloc(13);
  ihdr.writeUInt32BE(w, 0);
  ihdr.writeUInt32BE(h, 4);
  ihdr[8] = 8; // 8-bit
  ihdr[9] = 6; // RGBA
  const idat = zlib.deflateSync(raw, { level: 6 });
  const sig = Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]);
  const png = Buffer.concat([sig, pngChunk('IHDR', ihdr), pngChunk('IDAT', idat), pngChunk('IEND', Buffer.alloc(0))]);
  fs.writeFileSync(outPath, png);
}

function framebufferStats(mod) {
  const w = mod._cm_fb_width();
  const h = mod._cm_fb_height();
  const ptr = mod._cm_fb_ptr();
  if (!ptr || w <= 0 || h <= 0) throw new Error('Invalid framebuffer');
  const rgba = new Uint8Array(mod.HEAPU8.buffer, ptr, w * h * 4);
  const colors = new Set();
  const step = Math.max(1, Math.floor((w * h) / 4096));
  for (let i = 0; i < w * h; i += step) {
    const o = i * 4;
    colors.add((rgba[o] << 16) | (rgba[o + 1] << 8) | rgba[o + 2]);
  }
  return { w, h, rgba, uniqueSampledColors: colors.size };
}

function assert(cond, msg) {
  if (!cond) throw new Error(`ASSERTION FAILED: ${msg}`);
}

function withCStr(mod, str, fn) {
  const len = mod.lengthBytesUTF8(str) + 1;
  const ptr = mod._malloc(len);
  try {
    mod.stringToUTF8(str, ptr, len);
    return fn(ptr);
  } finally {
    mod._free(ptr);
  }
}

async function main() {
  const opts = parseArgs(process.argv);
  const DIST_DIR = path.resolve(opts.distDir);
  if (opts.outDir) fs.mkdirSync(opts.outDir, { recursive: true });

  const createClassicMacModule = require(path.join(DIST_DIR, 'classicmac.js'));
  const mod = await createClassicMacModule({
    locateFile: (p) => path.join(DIST_DIR, p)
  });

  // Load wallpapers & external mac_apps into Emscripten MEMFS
  mod.FS.mkdirTree('/wallpapers');
  mod.FS.mkdirTree('/mac_apps');
  mod.FS.mkdirTree('/drops');

  const wpDir = path.join(DIST_DIR, 'wallpapers');
  if (fs.existsSync(wpDir)) {
    for (const f of fs.readdirSync(wpDir)) {
      mod.FS.writeFile(`/wallpapers/${f}`, fs.readFileSync(path.join(wpDir, f)));
    }
  }
  const icPef = path.join(DIST_DIR, 'mac_apps', 'IronCrusade_40K.pef');
  if (fs.existsSync(icPef)) {
    mod.FS.writeFile('/mac_apps/IronCrusade_40K.pef', fs.readFileSync(icPef));
  }

  // 1. Standalone Direct-App Mode (ZERO VM boot!)
  const tInit = performance.now();
  assert(mod._cm_init_standalone(640, 500, 1) === 1, 'cm_init_standalone failed');
  const initMs = performance.now() - tInit;
  assert(mod._cm_is_single_app_mode() === 1, 'Expected single-app mode enabled');
  assert(mod._cm_did_single_app_exit() === 0, 'Expected singleAppExited == 0 initially');
  assert(mod._cm_get_ram_mb() === 8, `Expected 8 MB idle RAM, got ${mod._cm_get_ram_mb()}`);

  if (fs.existsSync(icPef)) {
    const ok = withCStr(mod, '/mac_apps/IronCrusade_40K.pef', (p) => mod._cm_mount_file(p, 1));
    assert(ok === 1, 'Failed to launch IronCrusade_40K.pef in standalone mode');
    const t0 = performance.now();
    for (let i = 0; i < 45; ++i) mod._cm_tick();
    const dtMs = performance.now() - t0;
    const ic = framebufferStats(mod);
    const ramMb = mod._cm_get_ram_mb();
    assert(mod._cm_is_single_app_mode() === 1, 'Expected single-app mode preserved');
    assert(mod._cm_is_app_running() === 2, 'Expected PPC app running');
    assert(mod._cm_is_fullscreen_app() === 1, 'Expected fullscreen app flag == 1');
    assert(ramMb >= 72, `Expected >=72 MB PPC RAM, got ${ramMb}`);
    assert(ic.uniqueSampledColors >= 12, `Iron Crusade looks blank (${ic.uniqueSampledColors} colors)`);
    console.log(`[PASS] Standalone Iron Crusade 40K (PPC): init=${initMs.toFixed(1)}ms, ${ic.w}x${ic.h}, colors=${ic.uniqueSampledColors}, ram=${ramMb}MB, 45f in ${dtMs.toFixed(0)}ms`);
    if (opts.outDir) writeRGBAtoPNG(path.join(opts.outDir, 'wasm_standalone_iron_crusade_ppc.png'), ic.w, ic.h, ic.rgba);
  }

  // Stop standalone app -> verify clean exit callback & 8 MB restoration
  mod._cm_stop_app();
  assert(mod._cm_did_single_app_exit() === 1, 'Expected singleAppExited == 1 after cm_stop_app()');
  assert(mod._cm_is_app_running() === 0, 'Expected app stopped after cm_stop_app()');
  assert(mod._cm_get_ram_mb() === 8, `Expected 8 MB RAM restored after stop, got ${mod._cm_get_ram_mb()}`);
  const exitedName = mod.UTF8ToString(mod._cm_get_last_exited_app());
  mod._cm_clear_single_app_exit();
  assert(mod._cm_did_single_app_exit() === 0, 'Expected singleAppExited cleared');
  console.log(`[PASS] Standalone clean exit (${exitedName || 'app'}) -> 8 MB restored & exit flag verified`);

  // 2. Full Mac OS 7.5.5 Desktop Mode + verify framebuffer, hardware cursor, dirty-only idle & Web Audio chime
  assert(mod._cm_init(1024, 684, 1, 1) === 1, 'cm_init failed');
  assert(mod._cm_is_single_app_mode() === 0, 'Expected single-app mode disabled in Desktop mode');
  mod._cm_set_software_cursor(0);
  mod._cm_play_chime();
  assert(mod._cm_audio_is_active() === 1, 'Expected audio active during chime');
  for (let i = 0; i < 6; ++i) mod._cm_tick();

  // Verify idle desktop ticks skip redundant framebuffer rebuilds when nothing changes
  const seqIdleStart = mod._cm_frame_seq();
  for (let i = 0; i < 20; ++i) {
    mod._cm_mouse_move(120 + i * 3, 120 + i * 2, 0);
    mod._cm_tick();
  }
  const seqIdleEnd = mod._cm_frame_seq();
  assert(seqIdleEnd === seqIdleStart, `Idle desktop should skip rebuilds (seq ${seqIdleStart} -> ${seqIdleEnd})`);
  assert(mod._cm_cursor_visible() === 1, 'Expected hardware cursor visible on desktop');
  const curPtr = mod._cm_cursor_rgba_ptr();
  const curBytes = new Uint8Array(mod.HEAPU8.buffer, curPtr, 16 * 16 * 4);
  let opaqueCurPx = 0;
  for (let i = 3; i < curBytes.length; i += 4) if (curBytes[i] > 0) opaqueCurPx++;
  assert(opaqueCurPx >= 24, `Expected valid 16x16 hardware cursor bitmap (got ${opaqueCurPx} opaque px)`);
  mod._cm_set_software_cursor(1);

  const desk = framebufferStats(mod);
  assert(desk.w === 1024 && desk.h === 684, `Unexpected desktop size ${desk.w}x${desk.h}`);
  assert(desk.uniqueSampledColors >= 6, `Desktop looks blank (${desk.uniqueSampledColors} colors)`);
  assert(mod._cm_get_ram_mb() === 8, `Expected 8 MB desktop RAM, got ${mod._cm_get_ram_mb()}`);

  const audioPtr = mod._malloc(2048 * 4);
  mod._cm_audio_mix(audioPtr, 2048);
  const samples = new Float32Array(mod.HEAPF32.buffer, audioPtr, 2048);
  let sumSq = 0;
  for (let i = 0; i < samples.length; ++i) sumSq += samples[i] * samples[i];
  const chimeRms = Math.sqrt(sumSq / samples.length);
  mod._free(audioPtr);
  assert(chimeRms > 0.02, `Startup chime RMS too low (${chimeRms})`);
  console.log(`[PASS] Desktop 1024x684: colors=${desk.uniqueSampledColors}, ram=${mod._cm_get_ram_mb()}MB, chimeRMS=${chimeRms.toFixed(3)}`);
  if (opts.outDir) writeRGBAtoPNG(path.join(opts.outDir, 'wasm_desktop.png'), desk.w, desk.h, desk.rgba);

  // 3. Launch built-in Raytracer (PPC) showcase inside Desktop Mode
  const rtOk = withCStr(mod, 'raytrace-ppc', (p) => mod._cm_launch_ppc_demo(p));
  assert(rtOk === 1, 'Failed to launch raytrace-ppc');
  for (let i = 0; i < 45; ++i) mod._cm_tick();
  const rt = framebufferStats(mod);
  if (opts.outDir) writeRGBAtoPNG(path.join(opts.outDir, 'wasm_raytracer_ppc.png'), rt.w, rt.h, rt.rgba);
  assert(mod._cm_is_app_running() === 2, 'Expected Raytracer PPC running');
  assert(rt.uniqueSampledColors >= 12, `Raytracer looks flat (${rt.uniqueSampledColors} colors)`);
  console.log(`[PASS] Raytracer (PPC): ${rt.w}x${rt.h}, colors=${rt.uniqueSampledColors}, ram=${mod._cm_get_ram_mb()}MB`);

  // 4. Optional real vintage file verification (--test-file)
  if (opts.testFile && fs.existsSync(opts.testFile)) {
    const base = path.basename(opts.testFile);
    mod.FS.writeFile(`/drops/${base}`, fs.readFileSync(opts.testFile));
    const ok = withCStr(mod, `/drops/${base}`, (p) => mod._cm_mount_file(p, 1));
    assert(ok === 1, `Failed to mount ${base}`);
    const t0 = performance.now();
    for (let i = 0; i < 80; ++i) mod._cm_tick();
    const dtMs = performance.now() - t0;
    const ext = framebufferStats(mod);
    console.log(`[PASS] External file (${base}): ${ext.w}x${ext.h}, colors=${ext.uniqueSampledColors}, ram=${mod._cm_get_ram_mb()}MB, app=${mod.UTF8ToString(mod._cm_get_active_app())}, 80f in ${dtMs.toFixed(0)}ms`);
    if (opts.outDir) writeRGBAtoPNG(path.join(opts.outDir, `wasm_ext_${base}.png`), ext.w, ext.h, ext.rgba);
  }

  // 5. Stop app -> verify clean 8 MB desktop restoration
  mod._cm_stop_app();
  mod._cm_tick();
  assert(mod._cm_is_app_running() === 0, 'App did not stop cleanly');
  assert(mod._cm_get_ram_mb() === 8, `Expected 8 MB RAM restored after stop, got ${mod._cm_get_ram_mb()}`);
  console.log('[PASS] Clean stop -> Finder 8 MB restored. ALL WASM CHECKS PASSED!');
}

main().catch((err) => {
  console.error(err);
  process.exit(1);
});
