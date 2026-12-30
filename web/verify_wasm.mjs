#!/usr/bin/env node
// Clean-room V8 WebAssembly end-to-end verification test for ClassicMac Web.
// Usage: node web/verify_wasm.mjs [--dist-dir /path/to/dist] [--out-dir /tmp/dir] [--test-file /path/to/app.sit]

import fs from 'node:fs';
import http from 'node:http';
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

function crc16Xmodem(buf) {
  let crc = 0;
  for (let i = 0; i < buf.length; ++i) {
    crc ^= (buf[i] << 8);
    for (let b = 0; b < 8; ++b) {
      crc = (crc & 0x8000) ? (((crc << 1) ^ 0x1021) & 0xFFFF) : ((crc << 1) & 0xFFFF);
    }
  }
  return crc;
}

function crc16Arc(buf) {
  let crc = 0;
  for (let i = 0; i < buf.length; ++i) {
    crc ^= buf[i];
    for (let b = 0; b < 8; ++b) {
      crc = (crc & 1) ? (((crc >>> 1) ^ 0xA001) & 0xFFFF) : (crc >>> 1);
    }
  }
  return crc;
}

// Build a genuine minimal Macintosh Resource Fork containing a runnable 68k app
// (CODE 0 jump table + CODE 1 calling _WaitNextEvent in a clean 60 Hz event loop).
function buildRunnable68kResourceFork() {
  const code0 = Buffer.from([
    0x00, 0x00, 0x00, 0x40, 0x00, 0x00, 0x00, 0x40,
    0x00, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00, 0x20,
    0x00, 0x00, 0x3F, 0x3C, 0x00, 0x01, 0xA9, 0xF0
  ]);
  // CODE 1: 4B header; SUBA.W #16,SP; loop: CLR.W -(SP); MOVE.W #$FFFF,-(SP);
  // PEA 4(SP); MOVE.L #1,-(SP); CLR.L -(SP); _WaitNextEvent ($A860); ADDQ.L #2,SP; BRA.S loop
  const code1 = Buffer.from([
    0x00, 0x00, 0x00, 0x01,
    0xDE, 0xFC, 0x00, 0x10,
    0x42, 0x67,
    0x3F, 0x3C, 0xFF, 0xFF,
    0x48, 0x6F, 0x00, 0x04,
    0x2F, 0x3C, 0x00, 0x00, 0x00, 0x01,
    0x42, 0xA7,
    0xA8, 0x60,
    0x54, 0x8F,
    0x60, 0xEA
  ]);

  const dataOff = 256;
  const r0Len = Buffer.alloc(4); r0Len.writeUInt32BE(code0.length, 0);
  const r1Len = Buffer.alloc(4); r1Len.writeUInt32BE(code1.length, 0);
  const resData = Buffer.concat([r0Len, code0, r1Len, code1]);
  const mapOff = dataOff + resData.length;

  // Resource map: 28B map header + 2B typeCountMinus1 + 8B typeEntry('CODE') + 2*12B refEntries
  const mapLen = 28 + 2 + 8 + 24;
  const map = Buffer.alloc(mapLen);
  map.writeUInt16BE(28, 24); // typeListOff
  map.writeUInt16BE(mapLen, 26); // nameListOff
  map.writeUInt16BE(0, 28); // 1 type - 1
  map.write('CODE', 30, 'ascii');
  map.writeUInt16BE(1, 34); // 2 resources - 1
  map.writeUInt16BE(10, 36); // refListOff relative to typeListOff (2 + 8 = 10)
  // Ref 0: id=0, nameOff=-1, attrs=0, dataOff=0
  map.writeInt16BE(0, 38);
  map.writeInt16BE(-1, 40);
  map.writeUInt32BE(0, 42);
  // Ref 1: id=1, nameOff=-1, attrs=0, dataOff=4+code0.length
  map.writeInt16BE(1, 50);
  map.writeInt16BE(-1, 52);
  map.writeUInt32BE(4 + code0.length, 54);

  const header = Buffer.alloc(256);
  header.writeUInt32BE(dataOff, 0);
  header.writeUInt32BE(mapOff, 4);
  header.writeUInt32BE(resData.length, 8);
  header.writeUInt32BE(mapLen, 12);
  return Buffer.concat([header, resData, map]);
}

function buildAppleDouble(typeStr, creatorStr, rsrcFork) {
  const finderOff = 26 + 24;
  const rsrcOff = finderOff + 32;
  const buf = Buffer.alloc(rsrcOff + rsrcFork.length);
  buf.writeUInt32BE(0x00051607, 0);
  buf.writeUInt32BE(0x00020000, 4);
  buf.writeUInt16BE(2, 24);
  buf.writeUInt32BE(9, 26); buf.writeUInt32BE(finderOff, 30); buf.writeUInt32BE(32, 34);
  buf.writeUInt32BE(2, 38); buf.writeUInt32BE(rsrcOff, 42); buf.writeUInt32BE(rsrcFork.length, 46);
  buf.write(typeStr, finderOff, 'ascii');
  buf.write(creatorStr, finderOff + 4, 'ascii');
  rsrcFork.copy(buf, rsrcOff);
  return buf;
}

function buildDeflatedZip(entries) {
  const parts = [];
  const cdParts = [];
  let offset = 0;
  for (const e of entries) {
    const nameBuf = Buffer.from(e.name, 'utf8');
    const comp = e.deflate ? zlib.deflateRawSync(e.data) : e.data;
    const method = e.deflate ? 8 : 0;
    const c32 = crc32(e.data);
    const lh = Buffer.alloc(30);
    lh.writeUInt32LE(0x04034B50, 0);
    lh.writeUInt16LE(20, 4);
    lh.writeUInt16LE(method, 8);
    lh.writeUInt32LE(c32, 14);
    lh.writeUInt32LE(comp.length, 18);
    lh.writeUInt32LE(e.data.length, 22);
    lh.writeUInt16LE(nameBuf.length, 26);
    parts.push(lh, nameBuf, comp);

    const cd = Buffer.alloc(46);
    cd.writeUInt32LE(0x02014B50, 0);
    cd.writeUInt16LE(20, 4);
    cd.writeUInt16LE(20, 6);
    cd.writeUInt16LE(method, 10);
    cd.writeUInt32LE(c32, 16);
    cd.writeUInt32LE(comp.length, 20);
    cd.writeUInt32LE(e.data.length, 24);
    cd.writeUInt16LE(nameBuf.length, 28);
    cd.writeUInt32LE(offset, 42);
    cdParts.push(cd, nameBuf);
    offset += lh.length + nameBuf.length + comp.length;
  }
  const cdBuf = Buffer.concat(cdParts);
  const eocd = Buffer.alloc(22);
  eocd.writeUInt32LE(0x06054B50, 0);
  eocd.writeUInt16LE(entries.length, 8);
  eocd.writeUInt16LE(entries.length, 10);
  eocd.writeUInt32LE(cdBuf.length, 12);
  eocd.writeUInt32LE(offset, 16);
  return Buffer.concat([...parts, cdBuf, eocd]);
}

function buildSitClassic(appName, typeStr, creatorStr, rsrcFork, dataFork = Buffer.alloc(0)) {
  const entHdr = Buffer.alloc(112);
  entHdr[0] = 0; entHdr[1] = 0; // stored
  entHdr[2] = appName.length;
  entHdr.write(appName, 3, 'ascii');
  entHdr.write(typeStr, 66, 'ascii');
  entHdr.write(creatorStr, 70, 'ascii');
  entHdr.writeUInt32BE(rsrcFork.length, 84);
  entHdr.writeUInt32BE(dataFork.length, 88);
  entHdr.writeUInt32BE(rsrcFork.length, 92);
  entHdr.writeUInt32BE(dataFork.length, 96);
  entHdr.writeUInt16BE(crc16Arc(rsrcFork), 100);
  entHdr.writeUInt16BE(crc16Arc(dataFork), 102);
  entHdr.writeUInt16BE(crc16Arc(entHdr.subarray(0, 110)), 110);
  const totalLen = 22 + 112 + rsrcFork.length + dataFork.length;
  const sitHdr = Buffer.alloc(22);
  sitHdr.write('SIT!', 0, 'ascii');
  sitHdr.writeUInt16BE(1, 4);
  sitHdr.writeUInt32BE(totalLen, 6);
  sitHdr.write('rLau', 10, 'ascii');
  sitHdr[14] = 1;
  return Buffer.concat([sitHdr, entHdr, rsrcFork, dataFork]);
}

function buildBinHex4(appName, typeStr, creatorStr, dataFork, rsrcFork) {
  const alpha = '!"#$%&\'()*+,-012345689@ABCDEFGHIJKLMNPQRSTUVXYZ[`abcdefhijklmpqr';
  const hdr = Buffer.alloc(1 + appName.length + 1 + 20);
  hdr[0] = appName.length;
  hdr.write(appName, 1, 'ascii');
  const o = 2 + appName.length;
  hdr.write(typeStr, o, 'ascii');
  hdr.write(creatorStr, o + 4, 'ascii');
  hdr.writeUInt32BE(dataFork.length, o + 10);
  hdr.writeUInt32BE(rsrcFork.length, o + 14);
  hdr.writeUInt16BE(crc16Xmodem(hdr.subarray(0, o + 18)), o + 18);
  const dCrc = Buffer.alloc(2); dCrc.writeUInt16BE(crc16Xmodem(dataFork), 0);
  const rCrc = Buffer.alloc(2); rCrc.writeUInt16BE(crc16Xmodem(rsrcFork), 0);
  const raw = Buffer.concat([hdr, dataFork, dCrc, rsrcFork, rCrc]);

  // Escape literal 0x90 bytes for RLE90
  const rle = [];
  for (const b of raw) {
    rle.push(b);
    if (b === 0x90) rle.push(0x00);
  }
  let out = '(This file must be converted with BinHex 4.0)\r\n:';
  let acc = 0, bits = 0, col = 1;
  for (const b of rle) {
    acc = (acc << 8) | b;
    bits += 8;
    while (bits >= 6) {
      bits -= 6;
      out += alpha[(acc >>> bits) & 0x3F];
      if (++col >= 64) { out += '\r\n'; col = 0; }
    }
  }
  if (bits > 0) out += alpha[(acc << (6 - bits)) & 0x3F];
  out += ':\r\n';
  return Buffer.from(out, 'ascii');
}

  // 4. Direct Macintosh Repository Archive Tests in WebAssembly (.zip, .sit, .sit.zip, .hqx)
  {
    const rsrc = buildRunnable68kResourceFork();
    const cases = [
      {
        file: 'MacRepoApp.zip',
        bytes: buildDeflatedZip([
          { name: 'MacRepoApp/Demo68k', data: Buffer.alloc(0), deflate: false },
          { name: '__MACOSX/MacRepoApp/._Demo68k', data: buildAppleDouble('APPL', 'MRZP', rsrc), deflate: true },
          { name: 'MacRepoApp/.DS_Store', data: Buffer.from('junk'), deflate: false }
        ])
      },
      {
        file: 'MacRepoApp.sit',
        bytes: buildSitClassic('SitDemo68k', 'APPL', 'MRST', rsrc)
      },
      {
        file: 'MacRepoWrapped.sit.zip',
        bytes: buildDeflatedZip([
          { name: 'MacintoshRepository.txt', data: Buffer.from('Downloaded from Macintosh Repository'), deflate: true },
          { name: 'NestedDemo.sit', data: buildSitClassic('NestedSit68k', 'APPL', 'MRNZ', rsrc), deflate: true }
        ])
      },
      {
        file: 'MacRepoApp.hqx',
        bytes: buildBinHex4('HqxDemo68k', 'APPL', 'MRHQ', Buffer.alloc(0), rsrc)
      }
    ];

    for (const tc of cases) {
      assert(mod._cm_init_standalone(512, 342, 1) === 1, `init_standalone failed for ${tc.file}`);
      const dropPath = `/drops/${tc.file}`;
      mod.FS.writeFile(dropPath, tc.bytes);
      const ok = withCStr(mod, dropPath, (p) => mod._cm_mount_file(p, 1));
      assert(ok === 1, `Failed to mount & launch ${tc.file}: ${mod.UTF8ToString(mod._cm_get_status())}`);
      for (let i = 0; i < 12; ++i) mod._cm_tick();
      assert(mod._cm_is_app_running() === 1, `Expected 68k app running from ${tc.file}, status=${mod.UTF8ToString(mod._cm_get_status())}`);
      const activeName = mod.UTF8ToString(mod._cm_get_active_app());
      mod._cm_stop_app();
      assert(mod._cm_is_app_running() === 0, `Failed to stop app from ${tc.file}`);
      console.log(`[PASS] Direct archive launch (${tc.file}) -> ran ${activeName} in Standalone WASM`);
    }

    // 4b. Verify HTTP URL download -> magic-byte extensionless & Content-Disposition launch
    const extensionlessZip = buildDeflatedZip([
      { name: 'RemoteGame/UrlDemo68k', data: Buffer.alloc(0), deflate: false },
      { name: '__MACOSX/RemoteGame/._UrlDemo68k', data: buildAppleDouble('APPL', 'MRUR', rsrc), deflate: true }
    ]);
    const srv = http.createServer((req, res) => {
      res.setHeader('Access-Control-Allow-Origin', '*');
      if (req.url === '/dl/98765') {
        res.setHeader('Content-Disposition', 'attachment; filename="RemoteGame.zip"');
        res.end(extensionlessZip);
      } else {
        res.statusCode = 404;
        res.end('Not Found');
      }
    });
    await new Promise((resolve) => srv.listen(0, '127.0.0.1', resolve));
    try {
      const { port } = srv.address();
      const resp = await fetch(`http://127.0.0.1:${port}/dl/98765`);
      assert(resp.ok, `Expected HTTP 200 from local URL server, got ${resp.status}`);
      const bytes = new Uint8Array(await resp.arrayBuffer());
      assert(mod._cm_init_standalone(512, 342, 1) === 1, 'init_standalone failed for HTTP URL test');
      // Intentionally mount with opaque extensionless name to verify magic-byte sniffing too!
      mod.FS.writeFile('/drops/remote_binary.bin', bytes);
      const ok = withCStr(mod, '/drops/remote_binary.bin', (p) => mod._cm_mount_file(p, 1));
      assert(ok === 1, `Failed to mount fetched URL binary: ${mod.UTF8ToString(mod._cm_get_status())}`);
      for (let i = 0; i < 12; ++i) mod._cm_tick();
      assert(mod._cm_is_app_running() === 1, 'Expected 68k app running after HTTP URL fetch');
      const activeName = mod.UTF8ToString(mod._cm_get_active_app());
      mod._cm_stop_app();
      console.log(`[PASS] HTTP URL fetch & launch (/dl/98765) -> ran ${activeName} in Standalone WASM`);
    } finally {
      srv.close();
    }

    // Restore desktop mode for subsequent checks
    assert(mod._cm_init(1024, 684, 1, 1) === 1, 'Failed to restore desktop after archive tests');
  }

  // 4c. Verify Browser Application Storage persistence hooks (cm_set_vfs_persist_dir, cm_mount_persist_volume, cm_flush_saves, cm_persist_seq)
  {
    mod.FS.mkdirTree('/persist/vfs');
    mod.FS.mkdirTree('/persist/Documents');
    mod.FS.writeFile('/persist/Documents/BrowserNote.txt', Buffer.from('Hello from App Storage!'));
    withCStr(mod, '/persist/vfs', (p) => mod._cm_set_vfs_persist_dir(p));
    const mountedDocs = withCStr(mod, '/persist/Documents', (dp) =>
      withCStr(mod, 'Saved Files', (np) => mod._cm_mount_persist_volume(dp, np, 0))
    );
    assert(mountedDocs === 1, 'cm_mount_persist_volume failed for /persist/Documents');
    const seqBefore = mod._cm_persist_seq();
    const seqAfterFlush = mod._cm_flush_saves();
    assert(seqAfterFlush >= seqBefore, 'cm_flush_saves returned invalid persistSeq');
    console.log(`[PASS] Application Storage hooks: Saved Files volume mounted, persistSeq=${seqAfterFlush}`);
  }

  // 5. Optional real vintage file verification (--test-file)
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
