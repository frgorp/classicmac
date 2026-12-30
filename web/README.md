# ClassicMac WebAssembly (Browser Edition)

Run **ClassicMac** (ROM-free Mac OS 7.5.5, Motorola 68020, PowerPC G3, 64 MB 32-bit `MemoryProfile`, Color QuickDraw, Web Audio, and ZIP/AppleDouble/StuffIt/BinHex/HFS/MFS/NDIF/MOOF support) directly in any modern browser with **zero backend server** and **zero COOP/COEP header requirements**.

## Local Build & Preview

Prerequisites: [Emscripten SDK (`emsdk`)](https://emscripten.org/docs/getting_started/downloads.html) activated in your shell (`source ~/emsdk/emsdk_env.sh`).

```bash
# From the repository root:
make wasm          # Builds static bundle into web/dist/
make wasm-serve    # Serves web/dist/ on http://127.0.0.1:8088
```

Or directly via CMake:

```bash
emcmake cmake -S web -B build-wasm -DCMAKE_BUILD_TYPE=Release
cmake --build build-wasm -j$(nproc)
python3 -m http.server 8088 --directory web/dist
```

### Two Modes (Zero-VM Direct App vs. Full Desktop)

Because ClassicMac implements the Classic Mac Toolbox in clean-room HLE, you can run Classic Mac apps **directly without booting a full VM or Finder desktop**:

- **Direct Standalone App Mode**:
  - `?mode=app` — Opens the tactile Platinum **Direct App Launcher** (drag-and-drop or paste a URL to any `.zip`, `.sit`, `.hqx`, `.sea`, `.dsk`, `.img`, `.toast`, `.moof`, `.bin`, or `.pef` to run immediately — no VM boot screen, including macOS `__MACOSX/._*` AppleDouble ZIPs and nested `.sit.zip` / `.hqx.zip` / `.img.zip` Macintosh Repository downloads).
  - `?url=<http(s)-or-relative-url>` (optional `&name=<filename>`) — Downloads and launches any CORS-enabled Classic Mac binary, archive, or disk image straight from a shareable URL (defaults to Zero-VM Standalone Mode; pass `&mode=desktop` to open inside Full Desktop Mode). Also available interactively via **Open URL…** or the launcher's URL bar.
  - `?app=iron-crusade` — Boots straight into **Iron Crusade 40K (PPC)** in a bezel-free edge-to-edge app frame with a slim `34px` bar.
  - `?app=raytrace-ppc` / `?app=mandelbrot-ppc` / `?app=maze3d-ppc` / `?app=asteroids-ppc` / `?app=breakout-ppc` / `?app=blocks-ppc` / `?app=snake-ppc` / `?app=reversi-ppc` / `?app=synth-ppc` / `?app=68k:qd` — Direct shareable links to built-in PowerPC & 68k apps.
  - Exiting an app (`Cmd+Q` or **Close App**) returns cleanly to the Direct App Launcher with an exit notice. Click **Full Desktop** anytime to switch to Finder.
- **Full Mac OS 7.5.5 Desktop Mode** (default `/` or `?mode=desktop`):
  - Default **Auto (1:1 Crisp)** display sizing matches the viewport pixel-for-pixel, with a **WebGL1 sharp-bilinear presenter** (Canvas2D fallback) so Chicago 12 & Geneva 9 bitmap font stems stay crisp across fractional scales and HiDPI displays.
  - `?fast=1` — Skip the Happy Mac startup parade
  - `?demo=iron-crusade` — Launch **Iron Crusade 40K (PPC)** inside the Platinum monitor shell
  - `?demo=mandelbrot-ppc` / `?demo=raytrace-ppc` / `?demo=asteroids-ppc` — Launch a built-in PowerPC demo inside the desktop shell
  - `?res=640x480` — Start at a specific resolution
  - `?mono=1` — Start in classic 1-bit monochrome mode
  - Click **Standalone** in the toolbar to strip the bezel at any time.

### Saved Files (Browser Application Storage)

- Game saves, preferences, high scores (`MacVFS`), and SimpleText / Finder documents saved to the mounted **Saved Files** volume are stored automatically in **Browser Application Storage** (`IndexedDB` via Emscripten `IDBFS`, requesting durable storage with `navigator.storage.persist()`).
- Writes trigger an automatic debounced sync (~250 ms) plus immediate flushes on app exit, tab switch (`visibilitychange`), and `pagehide`.
- Click **App Storage / Saved Files** in the monitor chin (or **Saves** in the Standalone bar / Direct App Launcher) to inspect saved files, download individual saves (automatically wrapped as **MacBinary II `.bin`** when a Resource Fork is present), import files, export a `.zip` backup of all saves, or clear storage.

### Headless Verification

```bash
node web/verify_wasm.mjs --dist-dir web/dist --out-dir /tmp/wasm_check
```

## Free Static Hosting

Because `web/dist/` is 100% static single-threaded WebAssembly (no `SharedArrayBuffer` / `pthreads` needed), it deploys out of the box on any free static host:

1. **GitHub Pages (Recommended — Included Workflow)**:
   - A ready-to-use GitHub Actions workflow lives at `.github/workflows/pages.yml`.
   - In your GitHub repo: **Settings → Pages → Build and deployment → Source: GitHub Actions**.
   - Every push to `main` builds `web/dist/` with Emscripten and publishes it free to `https://<user>.github.io/<repo>/`.
2. **Cloudflare Pages**:
   - Connect your GitHub repo, set the build command to install `emsdk` + `make wasm`, and set output directory to `web/dist` (free unlimited static bandwidth).
3. **Netlify / Vercel / itch.io**:
   - Upload or auto-deploy `web/dist/` as a static site (or zip `web/dist/` for an itch.io HTML5 embed).
