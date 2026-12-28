# MacWeb Standalone Browser

`MacWeb` can be built completely independently of the ClassicMac 68000 emulator (no M68k CPU, no Dear ImGui, no Finder desktop required). It shares the `macweb_core` library (`litehtml` HEAD + `QuickJS` + `stb_truetype` anti-aliased TrueType typography + pure C++17 anti-aliased SVG rasterizer + `stb_image` + dynamic WebP + HTML5 `<video>`/`<audio>` + Mac OS Toolkit UI Emulation + `IWidgetFramework` adapter) across:

- **Linux x64** (`macweb`, full SDL2 + OpenGL + SDL2 Audio + headless screenshot CLI)
- **Linux m68k** (`macweb` headless / `macweb_core` via `cmake/toolchain-m68k-linux.cmake`)
- **Linux PowerPC (32-bit BE)** (`macweb` headless / `macweb_core` via `cmake/toolchain-ppc-linux.cmake`)
- **Windows x64** (`macweb.exe`, static MinGW-w64)
- **Real PowerPC & 68k Classic Mac OS 7.5.5 – 9.2.2** (PEF/CFM / 68k via [Retro68](https://github.com/autc04/Retro68): `cmake/toolchain-ppc-retro68.cmake`, `cmake/toolchain-m68k-retro68.cmake`)

---

## Headless Screenshot & Media CLI

Any Linux/x64/m68k/PowerPC build supports pure headless rendering (zero X11/OpenGL/SDL2 required when built with `-DMACWEB_HEADLESS_ONLY=ON`):

```bash
# Capture a 1024x768 PNG screenshot of a live site
./build-macweb-linux/macweb --url https://www.google.ca --width 1024 --height 768 --wait-ms 5000 --screenshot google.png

# Include classic MacWeb toolbar + URL bar + scrollbar chrome
./build-macweb-linux/macweb --url https://en.wikipedia.org/wiki/Macintosh --chrome --screenshot wiki_chrome.png

# Decode & render live HTML5 <video> frames via ffmpeg
./build-macweb-linux/macweb --url https://commons.wikimedia.org/wiki/File:Big_Buck_Bunny_Trailer_400p.ogv --play-video --screenshot bbb_playing.png

# Interactive headless click + text typing + Enter submission
./build-macweb-linux/macweb --url https://www.google.ca --click 450,315 --type "Macintosh" --enter --screenshot results.png
```

---

## Mode 1 vs. Mode 3 Configuration

Configure the network architecture at CMake configure time with `-DMACWEB_NETWORK_MODE=...`:

| Mode | CMake Flag | How It Works | Best For |
|---|---|---|---|
| **Mode 1 — Companion Proxy** | `-DMACWEB_NETWORK_MODE=PROXY` | Routes all HTTP/HTTPS traffic over plain HTTP through a companion proxy (`-DMACWEB_PROXY_URL=http://host:port`, e.g., WebOne, Macproxy, or a Raspberry Pi proxy). Zero on-device TLS overhead. | Early PowerPC (601/603), low-RAM Classic Macs, or LAN retro-proxy setups |
| **Mode 3 — Standalone TLS** *(default)* | `-DMACWEB_NETWORK_MODE=STANDALONE` | Connects directly to modern HTTPS sites with on-device TLS 1.2/1.3 (WinHTTP on Windows, `libcurl` on Linux, Open Transport + `mbedTLS` on PowerPC Classic Mac OS). | PowerPC G3/G4/G5 Macs and modern Linux/Windows desktops |

---

## How to Tell Which Version / Mode a Binary Is

Every `MacWeb` build embeds its compiled mode, active mode, widget adapter, and target architecture in **four places**:

1. **CLI `--version` flag** (Linux / Windows):
   ```bash
   ./build-macweb-linux/macweb --version
   # MacWeb 7.5.5 [Mode 3 (Standalone TLS)] [Widgets: MacToolbox (Emulated)] [Target: Linux x64]
   #   Build network mode  : Mode 3: Standalone Direct HTTPS / On-Device TLS
   #   Widget framework    : MacToolbox (Emulated)
   #   Target architecture : Linux x64
   ```
2. **Built-in `about:version` page** (or click the **About** toolbar button): shows the build-time network mode (and proxy URL for Mode 1 builds), widget framework, and target architecture.
3. **Start page (`about:home`)**: prints the build mode and widget backend directly under the header.
4. **Window title bar & bottom status bar**: always display `[Mode 1 (Proxy)]` or `[Mode 3 (Standalone TLS)]` and the active widget adapter.

Mode 1 vs. Mode 3 is fixed at **build time** via `-DMACWEB_NETWORK_MODE=PROXY` or `-DMACWEB_NETWORK_MODE=STANDALONE` (so Mode 1 binaries never compile TLS code). For Mode 1 builds, you can still override the proxy host/port at launch via `--proxy http://host:port` or `MACWEB_PROXY_URL=http://host:port`. The UI widget adapter can be selected at build time (`-DMACWEB_WIDGET_BACKEND=TOOLBOX_EMU|QD_FLAT`) or switched with `--widgets toolbox|flat` / the **UI** toolbar button.

---

## Building Standalone

### Linux x64 (Mode 3 — Standalone TLS)
```bash
cmake -S browser -B build-macweb-linux -DCMAKE_BUILD_TYPE=Release \
  -DMACWEB_NETWORK_MODE=STANDALONE \
  -DMACWEB_WIDGET_BACKEND=TOOLBOX_EMU
cmake --build build-macweb-linux -j$(nproc)
./build-macweb-linux/macweb --version
```

### Linux x64 (Mode 1 — Companion Proxy)
```bash
cmake -S browser -B build-macweb-proxy -DCMAKE_BUILD_TYPE=Release \
  -DMACWEB_NETWORK_MODE=PROXY \
  -DMACWEB_PROXY_URL=http://192.168.1.10:8080
cmake --build build-macweb-proxy -j$(nproc)
./build-macweb-proxy/macweb --version
```

### Windows x64 Cross-Compile (Static MinGW-w64)
```bash
cmake -S browser -B build-macweb-win64 -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/cmake/toolchain-mingw64.cmake" \
  -DMACWEB_NETWORK_MODE=STANDALONE
cmake --build build-macweb-win64 -j$(nproc)
```

### Linux m68k & PowerPC Cross-Compile (Headless / `macweb_core`)
```bash
# Motorola 68020+ (m68k-linux-gnu-g++)
cmake -S browser -B build-macweb-m68k -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/cmake/toolchain-m68k-linux.cmake" \
  -DMACWEB_HEADLESS_ONLY=ON
cmake --build build-macweb-m68k -j$(nproc)

# PowerPC 32-bit Big-Endian (powerpc-linux-gnu-g++)
cmake -S browser -B build-macweb-ppc -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/cmake/toolchain-ppc-linux.cmake" \
  -DMACWEB_HEADLESS_ONLY=ON
cmake --build build-macweb-ppc -j$(nproc)
```

### PowerPC & 68k Classic Mac OS 7.5.5 – 9.2.2 (Retro68)
Requires [Retro68](https://github.com/autc04/Retro68) built for `powerpc-apple-macos` or `m68k-apple-macos` (set `RETRO68_TOOLCHAIN_ROOT`; pass `cmake/toolchain-m68k-retro68.cmake` for 68k):

- **Mode 1 (Proxy — zero TLS dependency on Classic Mac OS):**
  ```bash
  cmake -S browser -B build-macweb-ppc-proxy -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TOOLCHAIN_FILE="$PWD/cmake/toolchain-ppc-retro68.cmake" \
    -DRETRO68_TOOLCHAIN_ROOT=/opt/Retro68/toolchain \
    -DMACWEB_NETWORK_MODE=PROXY \
    -DMACWEB_PROXY_URL=http://192.168.1.10:8080
  cmake --build build-macweb-ppc-proxy -j$(nproc)
  ```
- **Mode 3 (Standalone On-Device TLS 1.2/1.3 via Open Transport + mbedTLS):**
  ```bash
  cmake -S browser -B build-macweb-ppc-tls -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TOOLCHAIN_FILE="$PWD/cmake/toolchain-ppc-retro68.cmake" \
    -DRETRO68_TOOLCHAIN_ROOT=/opt/Retro68/toolchain \
    -DMACWEB_NETWORK_MODE=STANDALONE \
    -DMACWEB_HAS_MBEDTLS=ON
  cmake --build build-macweb-ppc-tls -j$(nproc)
  ```

Convenience `Makefile` shortcuts from the repository root:
- `make macweb-linux` — Mode 3 standalone Linux build
- `make macweb-proxy` — Mode 1 proxy Linux build
- `make macweb-win64` — Mode 3 static Windows x64 build
- `make macweb-ppc` — Retro68 PowerPC Classic Mac OS build

---

## Pluggable UI Widget Framework Adapter & Mac OS Toolkit Emulation

HTML form controls (`<input>`, `<button>`, `<textarea>`, checkboxes, radios) and standalone browser chrome do **not** hardcode widget drawing. Instead they go through two layers:

1. **Pluggable Widget Adapter (`browser/src/ui_widget_adapter.h` / `IWidgetFramework`)**:
   - `MacToolboxWidgetAdapter` (`-DMACWEB_WIDGET_BACKEND=TOOLBOX_EMU`, default)
   - `QuickDrawFlatWidgetAdapter` (`-DMACWEB_WIDGET_BACKEND=QD_FLAT`)
   - Swap at runtime via `web.setWidgetBackend(...)` or plug in any custom subclass via `web.setWidgetFramework(std::make_unique<MyAdapter>())`.
2. **Mac OS Toolkit Emulation (`browser/src/mac_toolbox_ui.h` / `.cpp`)**:
   - Emulates Apple's Inside Macintosh **Control Manager** (`NewControl`, `DisposeControl`, `SetControlValue`, `GetControlValue`, `HiliteControl`, `TestControl`, `Draw1Control`) and **TextEdit** (`TENew`, `TEDispose`, `TESetText`, `TEGetText`, `TEActivate`, `TEDeactivate`, `TEKey`, `TEClick`, `TEUpdate`).
   - Because `browser/src/macweb_main.cpp` and `MacToolboxWidgetAdapter` program against these exact Classic Mac Toolbox records and functions, `browser/src/ppc_macos_main.cpp` reuses the same structure directly against real PowerPC Mac OS `<Controls.h>` + `<TextEdit.h>` + `<QDOffscreen.h>` + `<OpenTransport.h>`.
