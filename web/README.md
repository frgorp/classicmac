# ClassicMac WebAssembly (Browser Edition)

Run **ClassicMac** (ROM-free Mac OS 7.5.5, Motorola 68020, PowerPC G3, 64 MB 32-bit `MemoryProfile`, Color QuickDraw, Web Audio, and HFS/MFS/StuffIt/NDIF/MOOF support) directly in any modern browser with **zero backend server** and **zero COOP/COEP header requirements**.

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

### URL Query Parameters

- `?fast=1` — Skip the Happy Mac startup parade
- `?demo=iron-crusade` — Boot straight into **Iron Crusade 40K (PPC)**
- `?demo=mandelbrot-ppc` / `?demo=raytrace-ppc` / `?demo=asteroids-ppc` — Launch a built-in PowerPC demo
- `?res=640x480` — Start at a specific resolution
- `?mono=1` — Start in classic 1-bit monochrome mode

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
