# AGENTS.md — ClassicMac Architecture, Design Decisions & Agent Handoff Guide

> **Standing rule for every agent working on this repository:** Before making non-trivial edits, read this file to preserve architectural invariants. Before finishing a milestone or significant change, append any new design decisions, invariants, build quirks, or gotchas to the **Architectural Decision Log** at the bottom.

---

## 1. Repository Layout & Modular Boundaries

Do **not** bake new standalone applications, games, or unrelated utilities into the core OS files (`src/mac_desktop.cpp` or `src/ppc_toolbox.cpp`). Keep each layer in its proper directory:

```text
classicmac/
├── CMakeLists.txt              # Root emulator build (macweb_engine + classicmac_core + optional apps/ppc_demos)
├── Makefile                    # Convenience build/test targets across all platforms & standalone apps
├── resources/                  # ClassicMac Win32 .ico/.rc icons (embedded via windres)
├── wallpapers/                 # Clean-room Classic Macintosh wallpapers (auto-copied next to classicmac & auto-discovered)
├── shaders/                    # Optional GLSL CRT/phosphor shaders
├── cmake/                      # Cross-compile toolchains (MinGW-w64, m68k, PPC Linux, Retro68 PPC/68k)
├── src/                        # PURE Mac OS 7.5.5 Emulator & Toolbox Core (zero browser engine sources!)
│   ├── m68k.{h,cpp}, m68k_asm.{h,cpp}         # Motorola 68000/68020 CPU core (computed-goto + switch fallback)
│   ├── ppc.{h,cpp}, pef_loader.{h,cpp}        # 32-bit BE PowerPC G3 CPU + Apple PEF/'cfrg'/ELF32 loader
│   ├── memory.{h,cpp}, resource_mgr.{h,cpp}   # Big-endian Mac RAM/VRAM/CLUT, Low-Memory Globals, Resource Forks
│   ├── quickdraw.{h,cpp}, color_qd.{h,cpp}, pict_decoder.{h,cpp}, fonts.{h,cpp}
│   ├── toolbox.{h,cpp}                        # 68k Mac OS 7.5.5 Toolbox HLE & Mixed Mode bridge
│   ├── ppc_toolbox.{h,cpp}                    # Pure PowerPC Mac OS 7.5.5 CFM/InterfaceLib HLE (no baked-in demos)
│   ├── mac_desktop.{h,cpp}                    # Finder, Window Manager, Menu Bar, Control Strip, Event Routing
│   ├── desktop_wallpapers.cpp                 # Procedural + wallpapers/ pack + stb_image custom wallpapers
│   ├── desktop_control_panels.cpp             # Mac OS 7.5.5 Control Panels & Extensions Manager
│   ├── desktop_accessories.cpp                # Desk Accessories & desktop utility hosts
│   ├── mac_vfs.{h,cpp}, host_volume.{h,cpp}, disk_loader.{h,cpp}, archive_extractor.{h,cpp}
│   ├── mac_audio.{h,cpp}, sane_fp.{h,cpp}, emulator_config.{h,cpp}
│   ├── sdl_app.{h,cpp}, file_dialog.{h,cpp}, shader_pipeline.{h,cpp}, mem_inspector.{h,cpp}, app_icon.h, main.cpp
├── browser/                    # Self-contained MacWeb Browser (Linux, Win64, m68k, PPC, Real Mac OS)
│   ├── CMakeLists.txt, README.md
│   ├── resources/              # macweb.ico/.rc (Win32) & macweb.r (Retro68 Classic Mac Rez resources)
│   └── src/                    # ALL browser sources live here!
│       ├── web_engine.{h,cpp}, web_internal.h # Core litehtml + QuickJS-ng DOM/Canvas/Media engine
│       ├── web_css_preprocess.cpp             # Modern CSS preprocessor & Color Level 4 engine
│       ├── web_svg_math.cpp                   # Clean-room SVG & MathML Core rasterizer
│       ├── web_crypto.cpp                     # Pure-C++ Web Crypto (SHA/HMAC/PBKDF2/HKDF/AES-GCM/CBC/CTR/KW) & gzip/deflate
│       ├── http_client.{h,cpp}, macweb_config.h, macweb_sync.h
│       ├── ui_widget_adapter.{h,cpp}, mac_toolbox_ui.{h,cpp}, macweb_icon.h
│       ├── macweb_main.cpp                    # Standalone SDL2 / Headless CLI entrypoint
│       └── ppc_macos_main.cpp                 # Real Classic Mac OS 7.5.5-9.2.2 (MACWEB_REAL_MACOS=1) entrypoint
├── apps/                       # Standalone cross-platform apps (Linux, Win64, Real Classic Mac OS PPC/68k)
│   ├── ppc_demos/              # Extracted PowerPC demos (optional via -DCLASSICMAC_WITH_PPC_DEMOS=ON|OFF)
│   ├── ppc_sdk/                # Freestanding C++ PowerPC SDK header & compiled ELF32 samples
│   ├── macpaint/               # Standalone 16-color MacPaint (+ resources/macpaint.r)
│   ├── simpletext/             # Standalone SimpleText (+ resources/simpletext.r)
│   ├── calculator/             # Standalone Standard/Scientific Calculator (+ resources/calculator.r)
│   ├── movieplayer/            # Standalone QuickTime 2.5 MoviePlayer (+ resources/movieplayer.r)
│   ├── script_editor/          # Standalone AppleScript Editor (+ resources/script_editor.r)
│   ├── disk_first_aid/         # Standalone HFS/MFS Disk First Aid (+ resources/disk_first_aid.r)
│   └── system_profiler/        # Standalone Apple System Profiler (+ resources/system_profiler.r)
├── baremetal/                  # Portable bare-metal OS (platform-agnostic kernel/ + include/bm/hal.h + platform/<board>/ BSPs)
├── tools/macpkg/               # Clean-room Classic Mac MacBinary II (.bin), HFS (.dsk) & PEF app packager
├── cmake/multiversal_stubs/    # 16 clean-room MIT Classic Mac stub headers for REAL_MACOS=1 CI verification
└── tests/                      # GoogleTest suite (665+ tests across CPU, ColorQD, PPC, Toolbox, OS 7.5.5, Browser, MacPkg, Baremetal Sandbox)
```

---

## 2. Hard Architectural Invariants & Rules

1. **100% Clean-Room & ROM-Free + Distinct App Naming**: Never include proprietary Apple ROMs, System disk images, copyrighted artwork, fonts, or sound samples. All icons, wallpapers, MacRoman bitmap fonts, MACE/IMA4 decoders, and Toolbox HLE are original clean-room implementations. **Never name standalone or generated/packaged clean-room apps after real Apple apps** (`MacPaint`, `SimpleText`, `MoviePlayer`, `Apple System Profiler`, `Disk First Aid`, `Script Editor`, etc.) — always use distinct clean-room names (`ClassicPaint`, `ClassicText`, `ClassicCalc`, `ClassicPlayer`, `ClassicScript`, `ClassicDiskCheck`, `ClassicProfiler`, `HelloPPC`, `MacWeb`) so users never confuse them with real vintage software!
2. **Real Classic Mac Compatibility (`MACWEB_REAL_MACOS=1` & `*_REAL_MACOS=1`)**:
   - Browser and standalone apps must continue compiling cleanly for big-endian Motorola `m68k` and 32-bit `powerpc` targets, including `MACWEB_REAL_MACOS=1` (single-threaded, no SDL2/POSIX sockets/pthreads).
   - Never bundle FFmpeg into the emulator or browser (keep web video zero-bloat).
   - Keep `src/ppc.cpp` warning-free under BOTH computed-goto AND MSVC switch-loop (`-DPPC_FORCE_SWITCH_LOOP`).
3. **Zero Project Warnings Across All Platforms**:
   - All project files (`src/`, `browser/`, `apps/`, `tests/`, `baremetal/`) must compile with **0 warnings** under `-O3 -Wall -Wextra -Wno-unused-parameter -Werror` across Linux x64, Win64 MinGW-w64, m68k, PowerPC BE, `REAL_MACOS=1`, and `-DPPC_FORCE_SWITCH_LOOP`.
   - Use portable C++17 (avoid POSIX-only APIs like `localtime_r` without `#ifdef _WIN32` `localtime_s` guards, avoid non-ASCII characters in source files, and use `std::filesystem::temp_directory_path()` instead of hardcoded `/tmp/...` paths in tests).
4. **Display, Color & Window Hygiene**:
   - **Clean App Exit State**: Exiting any 68k or PowerPC app (`stopApplication()`, `ExitToShell`, clean `main()` return, or Force Quit) MUST always exit 8-bit indexed mode (`indexedColorMode() == false`), restore the standard Mac II 256-color system CLUT, reset `DrawSprocket` gamma, reset `qd.setOrigin(0, 0)`, clip rect, pen, fore/back colors, and restore the saved desktop resolution + re-sync unlocked host window size.
   - **PPC Demo HUD Origin Guard**: Every PPC app drawing into a window must call `SetPort(kWinPtr)` at render entry so `qd.setOrigin(0, 0)` never shifts HUD coordinates.
   - **Centered Windows & Unlocked Resize**: Desktop windows and apps open centered relative to live `(screenW, screenH)` accounting for the 20 px menu bar and bottom Control Strip. Host window resizing (`auto_fit_resolution = true`) is unlocked by default on the desktop and only constrains aspect ratio while a fixed-resolution guest app is active.
   - **Framebuffer Capture Gotcha**: `qd.renderIndexedToRGBA()` only applies when `mem.indexedColorMode()` is true; 24-bit RGB desktop/MacWeb frames live in `qd.colorFramebuffer()`.
   - **Random Number Generator**: QuickDraw `_Random` (`qd.randSeed`) MUST use 64-bit Park-Miller math `(uint64_t(seed) * 16807ULL) % 2147483647ULL` (32-bit multiplication overflows at step 2).
5. **Standalone App CMake Pattern**:
   - Every standalone app in `apps/<name>/CMakeLists.txt` MUST use self-contained static SDL2 `FetchContent` (checking `.deps/sdl2` and `../../build-linux/_deps/sdl2-src`) — never bare `find_package(SDL2)` — plus Win32 `resources/classicmac.rc` and Retro68 `resources/<name>.r` inside `if(COMMAND add_application)`.
6. **Visual Verification**: Always inspect rendered screenshots before claiming UI or web-rendering changes are complete.

---

## 3. Standard Build & Verification Commands

```bash
make linux              # Build ClassicMac Linux x64 (build-linux/classicmac)
make test               # Build & run all GoogleTests (ctest --test-dir build-linux)
make win64              # Cross-compile static Win64 classicmac.exe (with embedded classicmac.ico)
make macweb-linux       # Standalone MacWeb Linux x64 (Mode 3 TLS)
make macweb-proxy       # Standalone MacWeb Linux x64 (Mode 1 Proxy)
make macweb-win64       # Standalone MacWeb Win64 (with embedded macweb.ico)
make macweb-m68k-linux  # Motorola 68020 big-endian MacWeb cross-build
make macweb-ppc-linux   # PowerPC 32-bit big-endian MacWeb cross-build
make apps               # All 7 standalone apps in apps/ (Linux x64 & Win64)
make baremetal          # Portable bare-metal OS ELF (PLATFORM=pc_x86_64 default)
make baremetal-qemu     # Boot pc_x86_64 bare-metal OS live in QEMU
make baremetal-ppc      # Native PowerPC G3/G4/G5 Open Firmware OS ELF (zero PPC emulation!)
make baremetal-ppc-qemu # Boot ofw_ppc bare-metal OS live on QEMU mac99 Power Mac G4
make baremetal-uefi     # Intel Mac / MacBook UEFI PE32+ BOOTX64.EFI
make baremetal-uefi-qemu # Boot uefi_mac_x86_64 live in QEMU + OVMF GOP
make baremetal-rpi      # Raspberry Pi 3B/4B AArch64 kernel8.img
make baremetal-rpi-qemu # Boot rpi_aarch64 live in QEMU raspi3b
make mac-packages       # Emit clean-room MacBinary II (.bin) & 1.44 MB HFS (.dsk) app suite
make check-all          # Full multi-platform verification matrix
# Lean build (zero built-in PPC demos):
cmake -S . -B build-lean -DCLASSICMAC_WITH_PPC_DEMOS=OFF && cmake --build build-lean --target classicmac
```

---

## 4. Architectural Decision Log (Updated by Agents)

- **Milestones 1–21 (Core Emulation & Real Software Compatibility)**:
  - Established dual ROM-free 68020 + 32-bit BE PowerPC G3 cores with computed-goto fast dispatch (`300–475 MIPS`) and bi-directional Mixed Mode (`PPC ↔ 68k`) enabling Wolfenstein 3D PPC's 68k `MDRV #11` audio callbacks.
  - Verified 5 real Macintosh Repository apps end-to-end: DinoPark Tycoon, Wolfenstein 3D (PPC & 68k), Speedometer 4.02 (PPC & 68k), Shufflepuck Café 1.0, and MacPaint 2.0.
  - Added Color QuickDraw (1/8/16/32-bit direct), PICT v1/v2, 80-bit SANE, clean-room Apple MACE 3:1/6:1 & IMA4 ADPCM audio, virtual HFS + host persistence, dual 68k/PPC ImGui debuggers, 4K dynamic resolutions, and Fullscreen Immersive Mode (` → Exit Immersive Mode`).
- **Milestones 22–32 (Mac OS 7.5.5 Fidelity & MacWeb Web Standards)**:
  - Implemented full Mac OS 7.5.5 Control Panels, Extensions Manager, Control Strip, Finder list sorting, Type-Select, live mountable RAM Disk, and extensive 68k + PowerPC CFM Toolbox parity.
  - Built out MacWeb (`litehtml` + `QuickJS-ng` + `stb_truetype`) with modern CSS (Grid, Flexbox, `@scope`, `@layer`, `@container`, Color 4 `oklch`/`oklab`, relative colors, `color-mix()`, `background-clip: text`, `-webkit-text-stroke`, `clip-path`, MathML Core), pure-C++ Web Crypto (`SHA-1..512`, `HMAC`, `PBKDF2`, `HKDF`, `AES-GCM/CBC/CTR/KW` + JWK), Canvas 2D / `OffscreenCanvas`, WebVTT `<track>`, Web Audio FFT, IndexedDB, Constructable Stylesheets, and Real-Mac `MACWEB_REAL_MACOS=1` modal dialogs & printing.
- **Milestones 33–35 (Modularization, Wallpapers, Icons & User Bug Fixes)**:
  - Moved all browser sources into `browser/src/` (`macweb_engine` target) and extracted all 17 built-in PPC demos out of `src/ppc_toolbox.cpp` (shrinking it from 28.8k → 14.5k lines) into `apps/ppc_demos/`.
  - Split 6 standalone cross-platform apps into `apps/` (`macpaint`, `simpletext`, `calculator`, `movieplayer`, `script_editor`, `disk_first_aid`) + `apps/ppc_sdk/` freestanding PowerPC ELF32 SDK.
  - Added clean-room multi-resolution Classic Mac `.ico` icons (Win32 `.rc`/`windres` + `SDL_SetWindowIcon`), `Desktop Patterns & Pictures` procedural + custom wallpapers, PPC/68k exit CLUT/indexed-mode restoration, resolution-aware centered windows, and unlocked host resizing (`auto_fit_resolution = true`).
- **Milestone 36 (Deep Split, Real-Site Fidelity, `wallpapers/` Pack & Retro68 `.r` Packaging)**:
  - Split `src/mac_desktop.cpp` (26.3k → 13.8k lines) into 4 TUs (`mac_desktop.cpp`, `desktop_wallpapers.cpp`, `desktop_control_panels.cpp`, `desktop_accessories.cpp`) and `browser/src/web_engine.cpp` (41.6k → 30.8k lines) into 4 TUs (`web_engine.cpp`, `web_css_preprocess.cpp`, `web_svg_math.cpp`, `web_crypto.cpp`).
  - Added `-DCLASSICMAC_WITH_PPC_DEMOS=ON|OFF` lean build option, 6 high-res clean-room wallpapers in `wallpapers/` with CMake post-build copy & scrollable picker auto-discovery, 7th standalone app `apps/system_profiler/`, Retro68 `.r` Rez files across `browser/` and all 7 `apps/`, real `_GetMenuBar`/`_SetMenuBar`/`_GetNewMBar` snapshots from the 5-app MR trap audit, and live Chromium-fidelity fixes on GitHub (strict `color-scheme: dark` scoping), Hacker News (empty `<tr style="height:...">` spacers), and Macintosh Repository (percent-encoding URL spaces).
- **Milestone 37 (Portable Bare-Metal OS + HAL/BSPs, `--single-app` & Drag-and-Drop Launch, Navigator 3.0 Pixel-Art Chrome & Native `youtube.ca`)**:
  - **Portable Bare-Metal OS (`baremetal/`)**: Structured strictly as a platform-agnostic Kernel + HAL (`baremetal/include/bm/{hal,sandbox,kruntime}.h`, `baremetal/kernel/{kmain,sandbox,kruntime,klibcxx}.cpp`) + Board Support Packages (`baremetal/platform/<board>/`, live: `pc_x86_64`, compilable porting blueprints: `rpi_aarch64`, `uefi_mac_x86_64`, plus PowerPC Open Firmware guide). Links real `src/{memory,m68k,ppc,quickdraw,color_qd,fonts}.cpp` (`-DMACWEB_REAL_MACOS=1` on `fonts.cpp`). **Invariant**: Keep ZERO arch/board-specific headers, port I/O, or inline asm in `baremetal/kernel/` or `baremetal/include/`; use `PLATFORM=<board>` in `baremetal/Makefile` (with `.DEFAULT_GOAL := all` before `include $(PLAT_DIR)/platform.mk`). Note `M68kCPU::reset()` leaves `halted = true`, and `QuickDraw::colorFramebuffer()` is packed 3-byte RGB (`w * h * 3`).
  - **`--single-app` Mode & Universal Drag-and-Drop**: Added `--single-app`/`--app` (hides ImGui menu/status bars & bezel, `Ctrl+Shift+M` toggles host chrome, sets title `<appName> - ClassicMac`, exits cleanly via `onSingleAppExit`) and pure-C++ `classifyDropAction()` in `src/sdl_app.h` routing dropped `.sit`/`.dsk`/`.img`/`.hfv`/`.bin`/PEF/ELF32 PPC to `MacDesktop::mountExternalFile()` auto-launch (with primary-`APPL` ranking and `switchingApp_` guard), images to live wallpaper, `.frag`/`.glsl` to shaders, and folders to host volume mounts. Note standalone builds of `src/mac_desktop.cpp` must pass `-DCLASSICMAC_WITH_PPC_DEMOS=1` for built-in PPC demos.
  - **1996 Netscape Navigator 3.0 Chrome, Native `youtube.ca` & DuckDuckGo Fix**:
    - Rethemed standalone `MacWeb` (`browser/src/macweb_main.cpp`, `TOOLBAR_H=90`), embedded `MacWeb 7.5` (`src/mac_desktop.cpp`, `Location:` `textStartX=70`), and Real-Mac (`browser/src/ppc_macos_main.cpp`, using 16-bit `macRgb()` = `r * 257u`) with sculpted 3D platinum bevel toolbars, 8 clean-room 16×16 colorful pixel-art icon+label buttons (`Back`, `Forward`, `Home`, `Reload`, `Images`, `Bookmarks`/`Print`, `Find`, `Stop`), 36×36 starry midnight-navy throbber badge, slim Directory bar, and recessed bottom status bar with golden HTTPS / broken HTTP Security Key. Wired `browser/resources/macweb.r` into `browser/CMakeLists.txt` for Retro68.
    - Added native `youtube.ca`/`youtube.com` `ytInitialData` progressive rendering in Mode 3 (`browser/src/web_engine.cpp`, zero anti-bot bypass) and fixed DuckDuckGo HTML search input/button (`FormControlElement::draw()` must explicitly invoke `litehtml::html_tag::draw_background(...)` when `hasBgImage()` is true because `is_replaced()` skips `html_tag::draw()`; keep `placeholder` fallback to `title` restricted to `isTextEditable()`).
    - Persistent offline cross-build caches live under `$HOME/.cache/classicmac_builds/` so server restarts never discard preconfigured toolchains.
- **Milestone 38 (Native PowerPC G3/G4/G5 Open Firmware Bare-Metal OS `ofw_ppc` & Complete Implementer's Opcode Reference)**:
  - **Zero-Emulation PowerPC Bare-Metal OS (`baremetal/platform/ofw_ppc/`)**: Runs ClassicMac OS natively on PowerPC G3/G4/G5 Macs via IEEE-1275 Open Firmware (`make baremetal-ppc`, `PLAT_NATIVE_PPC := 1`, `-DCLASSICMAC_NATIVE_PPC=1`) — **`src/ppc.cpp` is neither compiled nor linked** (`0` `PPCCPU` symbols; 252 KB ELF), executing PowerPC machine code directly on host silicon with `bm::hal::flushInstructionCache()` (32-byte `dcbst`/`sync`/`icbi`/`isync` stride, safe on G3/G4 32B & G5 128B lines) while running legacy 68k apps via `src/m68k.cpp`. Verified live on QEMU `mac99` (`-cpu G4` & `-cpu G3`) with `[BAREMETAL-PASS]`.
  - **`ofw_ppc` BSP Invariants**: QEMU `mac99 -kernel` adds `0x01000000` to ELF `p_paddr` (keep `. = 0x01000000` with `AT(0x00000000)` in `linker.ld`); pass `-L "$HOME/.local/qemu/usr/share/seabios"` in `qemu-system-ppc` for `vgabios-stdvga.bin`; use `@h`/`@l` with `lis`/`ori` (not `@ha`); map RAM/IO via `DBAT0`/`IBAT0` & `DBAT1` leaving `0x7F000000` unmapped for DSI `0x300` guard faults; treat OpenBIOS `phandle` as unsigned `uint32_t` (`!= 0 && != 0xFFFFFFFFu`, values are `0xFFFxxxxx`); keep `isLong == 1` (`long`) distinct from `isLong >= 2` (`long long`) in `kruntime.cpp` `vsnprintf`; pass `--param=min-pagesize=0` for GCC 15 writes to low PPC exception vectors (`0x300`/`0x700`/`0x900`); keep dual LP64 (`m`) & ILP32 (`j`) ABI symbols in `klibcxx.cpp`.
  - **Implementer's Opcode & ABI Manual (`docs/OPCODE_REFERENCE.md`)**: Self-contained bit-level reference covering every 68000/68020 and 32-bit PowerPC opcode implemented in ClassicMac, addressing modes, ALU flags, real-world Classic Mac compiler/game quirks, `CODE 0`/PEF/CFM/Mixed Mode loaders, and 10 golden bring-up tests.
- **Milestone 39a (Bare-Metal 4-Platform Live Expansion — Intel Mac UEFI `BOOTX64.EFI`, Raspberry Pi AArch64 `kernel8.img` & Interactive App Launcher)**:
  - All 4 bare-metal BSPs now build with 0 warnings (`-Werror`) and boot LIVE in QEMU to `[BAREMETAL-PASS]` with ZERO arch/board coupling in `baremetal/kernel/` or `baremetal/include/`: `pc_x86_64`, `ofw_ppc` (G3/G4/G5 zero-emu), `uefi_mac_x86_64` (`BOOTX64.EFI` via `x86_64-w64-mingw32-ld -nostdlib --subsystem 10 -e efi_main`, MS x64 `rcx`/`rdx` context stubs, RIP-relative `.reloc`, `_WIN64` `y`-mangled libstdc++ ABI in `klibcxx.cpp`, `__mingw_snprintf`/`_time64` in `kruntime.cpp`), and `rpi_aarch64` (`kernel8.img`, VideoCore Property Mailbox FB mapped Normal-NC before EL1 39-bit MMU with unmapped `0x00E00000` L3 PTE Data Abort `EC=0x25`, `brk #0` fault unwind, QA7 `0x40000040` on Pi 3B / GIC-400 PPI 30 on Pi 4B).
  - Added `bm::hal::perfFreqHz()` for exact MIPS reporting on `ofw_ppc` / `rpi_aarch64` and a 2×2 Interactive Sandboxed App Launcher window in `baremetal/kernel/kmain.cpp`.
- **Milestone 39b (Real Classic Mac Packaging `tools/macpkg` & Multiversal `REAL_MACOS=1` Verification)**:
  - Added clean-room `tools/macpkg/{macpkg.h,macpkg.cpp,macpkg_cli.cpp}` (`macpkg` CMake target + `make mac-packages`): generates spec-compliant MacBinary II (`.bin`, exact CRC-16-CCITT `0x1021`), real 1.44 MB–16 MB HFS `.dsk` disk images (`'BD'` MDB, Volume Bitmap, Extents & multi-leaf Catalog B-Trees storing both data & resource forks), and PEF PowerPC app bundles (`'Joy!peff'` + `'cfrg'`/`'SIZE'`/`'HRES'`/`'BNDL'`/`'FREF'`/`'ICN#'`/`'vers'`). Verified end-to-end by mounting the generated HFS `.dsk` back through `DiskLoader` and executing compiled `HelloPPC` live on `PPCCPU`.
  - Added 16 clean-room MIT stub headers in `cmake/multiversal_stubs/` (invariants: `struct FSSpec` in `Files.h` not `Types.h`, `TERec** TEHandle`, `Gestalt(OSType, long*)`, `TPrint::prInfo.rPage`) verifying all 8 `*_REAL_MACOS=1` entrypoints compile cleanly under `powerpc-linux-gnu-g++ -O3 -Werror` without proprietary Apple headers.
- **Milestone 39c (MacWeb Popular Live Sites Polish & Real-Mac 16×16 QuickDraw Navigator Icons)**:
  - `browser/src/web_engine.cpp`: `extractJsonStringField()` delegates to `unescapeJsonLite()` (with UTF-16 surrogate-pair → UTF-8 decoding); `parseYtInitialDataVideos()` parses modern YouTube `lockupViewModel` related feeds alongside `videoRenderer`/`compactVideoRenderer`; added `parseYtWatchMetadata()` for `/watch?v=...` views/date/description; fixed duplicate `<details><summary>` disclosure markers when author CSS overrides `display` (`flex`/`grid`/`inline`/`inline-block`) or attaches `litehtml::__tag_before_` (MDN HTML docs).
  - `browser/src/ppc_macos_main.cpp`: upgraded Real Classic Mac OS 7.5.5–9.2.2 (`MACWEB_REAL_MACOS=1`, `tabBarTop=70`) to 7 sculpted 16×16 colorful pixel-art QuickDraw Navigator icon+label buttons (`RGBForeColor`/`PaintRect`/`MoveTo`/`LineTo` with 16-bit `macRgb()`).
- **Milestone 39d (Vintage Classic Mac Software Audit — Glider PRO, SimCity 1.11 & `MacVFS` `_OpenDF` Fix)**:
  - `src/mac_vfs.{h,cpp}`: `MacVFS::handleHFSDispatch(cpu, mem, bool isHFS)` must honor `isHFS` (`0xA060` vs `0xA260`) for selector `0x001A` (`PBOpenDF` vs `PBHOpenDF`), because reusing a `ParamBlockRec` after `_GetFileInfo` leaves `ioFlNum` at `pb+48`; `resolveParentAndName()` now rejects non-directory `baseDir` nodes with `dirNFErr (-120)`. Unblocked **Prince of Persia** from frame-1 `-120` to live `1.56M+` insns & `WaitNextEvent` loop.
  - Newly verified live playable vintage commercial Classic Mac titles (bringing verified count to 7): **Glider PRO** (1994, 256-color flying gameplay in Slumberland via `--arch 68k`) and **SimCity 1.11** (1989, 1-bit Classic Mac procedural terrain & scenarios via `--mono --classic-res`). Documented exact future follow-up root causes for Glider PRO PPC (`CallUniversalProc` recursion), Beyond Dark Castle (`$A9F2 _Launch`), and Prince of Persia (post-`CopyBits` screen blit).
- **Clean-Room Standalone App Naming Polish**:
  - Renamed all 7 standalone app binaries, window titles, and Retro68 `.r` resources to distinct clean-room names (`ClassicPaint`/`classicpaint`, `ClassicText`/`classictext`, `ClassicCalc`/`classiccalc`, `ClassicPlayer`/`classicplayer`, `ClassicScript`/`classicscript`, `ClassicDiskCheck`/`classicdiskcheck`, `ClassicProfiler`/`classicprofiler`) so users never confuse clean-room ClassicMac tools with real vintage Apple apps.
- **Vintage Auto-Launch Scoring & Newly Verified 68k Classics (`Scarab of RA 1.4`, `Klondike 7.7.1`)**:
  - `MacDesktop::mountExternalFile()` now strongly deprioritizes `system folder/` (`-900`), `printmonitor` (`-600`), and `finder` (`-600`) during auto-launch selection so bootable HFS floppies launch the bundled game/app instead of System Folder utilities (preserving sole-`APPL` floppies like `Airborne.dsk`).
  - Verified **Scarab of RA 1.4** (1-bit 3D pyramid RPG) and **Klondike 7.7.1** (256-color Solitaire via `--arch 68k`) live in ClassicMac (9 verified real commercial/shareware titles).
- **68k Popular Titles Compatibility Wave (`Prince of Persia`, `Beyond Dark Castle`, `Tetris`, `Oh No! More Lemmings`, `MacWrite 4.5`, `Super ResEdit 2.1.3`)**:
  - `src/toolbox.{h,cpp}`: Enqueue `activateEvt (8)` (deactivate prior front window, activate new front window with `activeFlag = 1`) before synthesized `updateEvt` in `_NewWindow`/`_NewCWindow`/`_GetNewWindow`/`_GetNewCWindow`/`_ShowWindow`/`_SelectWindow`; registered `0xAB03 _QD32` in `trapName()`; implemented `0xA9F2 _Launch` / `0xA9F3 _Chain` (classic 6-byte + System 7 `'LB'` extended `LaunchParamBlockRec` sub-launch from `MacVFS` / preserved `lastVolume_`, supporting non-`APPL` code containers like `'dc2d'`); fixed Sound Manager trap swap (`0xA803 = _SndDoCommand` 10B, `0xA804 = _SndDoImmediate` 8B); added `0xA88E _SpaceExtra(Fixed)` (`port+76`) and `0xA903 _SetFontLock(Boolean)`. **ABI reminder**: modifying `src/toolbox.h` requires rebuilding `mac_desktop.o`, `desktop_*.o`, and `ppc_toolbox.o`.
  - `src/mac_vfs.cpp`: Fixed `MacVFS::pbSetVol()` so passing `volumeName_` (returned by `GetVol`) alongside a working directory `vRefNum` restores the WD's `dirID` instead of failing `-43` (`fnfErr`), eliminating ResEdit 2.1.3's `"damaged"` alert.
- **PowerPC Popular Titles Compatibility Wave (`Glider PRO PPC`, `Marathon Demo 1.2 PPC`, `Civilization II PPC Demo`)**:
  - `src/ppc.cpp`: `PPCCPU::callTVector()` MUST preserve `r0..r12` and `xer` (not just `r1..r10`) because async VBL/Sound/Deferred callbacks can preempt mid-trampoline (fixing `r0` clobber to `CALLBACK_RETURN_ADDR` in Glider PRO PPC).
  - `src/ppc_toolbox.{h,cpp}`: `SndDoCommand(callBackCmd=13)` defers re-entrant/busy callbacks via `PPCSndChanState::pendingCallBacks` drained once/tick/channel in `pumpPendingSoundCallbacks()` (plus `callUniversalDepth_` guard of 32), eliminating Glider PRO PPC's 57k-frame stack overflow; `OpenPort`/`InitPort` now initialize authentic 1-bit `GrafPort`s (`rowBytes` bit 15 = 0) so `SetPortBits` works for `CopyMask` sprite masks; added 38+ InterfaceLib/CarbonLib/StdCLib imports (`PBControlSync`, `PBFlushVolSync`/`FileSync`, `SlotVInstall`, `FMSwapFont`, `SetPortBits`, `setjmp`/`longjmp`, etc.).
  - `src/color_qd.{h,cpp}`: Added `ColorQD::setHardwareDacEntries()` so video-driver `PBControlSync(cscSetEntries/cscDirectSetEntries)` updates only the hardware DAC without clobbering `GDevice` `pmTable` (fixing Marathon PPC's fade-in palette quantization), and `ColorQD::instantiatePixPatResource()` to materialize self-relative `'ppat'` resources in `GetPixPat`.
  - Newly verified live PowerPC commercial titles: **Glider PRO PPC** (256c live Room 250 gameplay), **Marathon Demo 1.2 PPC** (1.22B insns, live 3D FPS on U.E.S.C. Marathon), and **Civilization II PPC Demo** (embossed medallion & language dialog, 0 missing imports).
- **68k Deep Gameplay & Wave 2 Classics (`Prince of Persia` Level 1, `Oh No! More Lemmings` Level 1, `Tetris Color` Live Play, `Super ResEdit 2.1.3` Resource Picker, `Airborne!`, `Shadowgate`, `Battle Chess`, `Strategic Conquest 3.01`, `Solitaire Till Dawn 4.0.1`, `Civilization 1.0.7`, `Ultima III Editor 1.0d6`)**:
  - `src/toolbox.{h,cpp}`: Toolbox traps `0xA800..0xAFFF` now honor the 68k auto-pop bit `0x0400` (`0xAC00..0xAFFF`, popping the caller's return address before dispatching `op & 0xFBFFu`, excluding internal synthetic traps `0xAE00..0xAE10` and `0xAE71..0xAE7F`), unlocking **Airborne!** (`0xAC6E _InitGraf`) and **Shanghai** (`0xADE9 _Pack2`).
  - `src/toolbox.{h,cpp}`: `VBLQueue` (`0x0160`) now keeps a resident host-owned 14-byte `VBLTask` sentinel (`sysVblNode_`) at `qHead` (ahead of `vblTasks_`, skipped by `pumpVBLTasks()`) so games like **Prince of Persia** whose VBL mover walks `A1->qLink == myTask` from `qHead` always find a valid predecessor node — unlocking live Level 1 dungeon gameplay (`41.6M` insns, zero `DebugStr`).
  - `src/mac_vfs.h` & `src/toolbox.{h,cpp}`: Added `MacVFS::openResFiles()` (`src/mac_vfs.h:188`) and `Toolbox::syncResMapChain()` to mirror open resource forks into live RAM resource map handles linked via `+16 nextMap`, `+20 refNum`, `+22 attrs` from `lm::TopMapHndl (0x0A50)` down to `lm::SysMapHndl (0x0A54)` — unblocking **Super ResEdit 2.1.3**'s live resource picker (`Cmd+O` opens `ResEdit Preferences` showing `FILE` & `GNRL`).
  - `src/toolbox.cpp`: Added `0xA906 _NewString` (unlocking **Shadowgate**), `0xA9E9 _Pack2` Disk Initialization Package (`DIBadMount`/`DILoad`/`DIUnload`/`DIFormat`/`DIVerify`/`DIZero`, unblocking **Shanghai**), and authentic `0xA8D5 _InverRgn` (`0xA8D7` kept as legacy alias, unlocking **Tetris Color** live falling-tetromino gameplay).
  - Newly verified Wave 2 classics (DiskCopy 4.2 `.dc42`, MFS, HFS, StuffIt 5, nested BinHex 4.0 + StuffIt `.hqx` all unpacked cleanly): **Battle Chess (1991)** (live 3D isometric chessboard, all 32 pieces), **Strategic Conquest 3.01**, **Solitaire Till Dawn 4.0.1**, **Sid Meier's Civilization 1.0.7**, **Ultima III Editor 1.0d6**, **Airborne! (1985)**, and **Shadowgate (1987)**.
- **PowerPC Deep Gameplay & Wave 2 PPC (`Klondike 7.7.1 PPC`, `DOOM I 1.0 PPC`, `Civilization II PPC`, `Warcraft I/II PPC`, `Duke Nukem 3D PPC`)**:
  - `src/ppc_toolbox.{h,cpp}`: `GetSharedLibrary` now loads real `'cfrg'` sub-fragments (`where == 1` in `appDataFork_`, used by `FATCarbon 1.3` apps like **Klondike 7.7.1 PPC**), runs `initTVectorAddr`, and caches `{connID, mainTVectorAddr}` in `loadedSubFrags_` (cleared on reset/exit).
  - `src/ppc_toolbox.{h,cpp}`: Added custom app `'FOND'` -> `'NFNT'` bitmap font rasterization in `DrawChar`/`CharWidth` (case-insensitive `'FOND'`/`'FONT'` lookup in `GetFNum` before built-ins, authentic `owTable` advance/kerning + `srcOr` blit — unlocking Klondike's suit symbols and inverted card ranks).
  - `src/ppc_toolbox.{h,cpp}`: `SndSoundManagerVersion` follows the PPC CFM hidden `r3` struct-return pointer ABI (`0x03208000` written to `*r3` and returned in `r3`, unlocking **DOOM I 1.0 PPC** splash); `Gestalt('qdrw')` returns feature bitmask `0x3F` (bit 0 = `gestaltHasColor`); `drawControl()` skips hidden-window controls, `drawDialog()` renders `baseType == 7` (`CNTL`) items, `DisposeDialog`/`CloseDialog` erase owned controls and refresh `lm::WindowList`, and `FSp*`/`PBH*`/`FSMakeFSSpec`/`PBGetCatInfoSync` apply `dirID==2 -> appDirID` + relative-colon `":sub:file"` HFS fallbacks.
  - Future follow-up noted: `src/memory.h` 8 MB split-heap currently prevents DOOM I PPC's single 4+ MB contiguous `Z_Malloc` after texture loading. Newly verified PPC titles: **Klondike 7.7.1 PPC** (pixel-perfect live 256c Solitaire), **DOOM I 1.0 PPC** (`1.197B` insns, splash), **Warcraft I PPC**, **Warcraft II PPC**, and **Duke Nukem 3D Demo PPC** (all `miss=0`).
- **Generic External `mac_apps/` Finder Auto-Discovery (`src/mac_desktop.{h,cpp}`, `src/sdl_app.cpp`, `CMakeLists.txt`)**:
  - Mirrors `wallpapers/` without baking external app code into `src/`: `MacDesktop::setExternalAppsDir()` (wired in `src/sdl_app.cpp` to `SDL_GetBasePath() + "mac_apps"`) and `MacDesktop::discoverExternalApps()` scan `mac_apps/` and fallback dist paths for `.pef`/`.dsk`/`.img`/`.bin`/`.sit` packages, deduplicate by lowercase stem (preferring `.pef` over disk/archive formats), insert them at index 3 of `Macintosh HD` (`actionId = "extapp:<path>"`), expose `"PowerPC Application"` / `"Classic Mac Package"` kinds in List View & Get Info, and launch via `mountExternalFile(..., /*autoLaunchApp=*/true)`.
  - `launchMacAppRecord()` enforces a `>= 640x500` resolution fit guard when launching raw `.pef`/ELF apps without a resource fork, restoring the saved desktop resolution on exit. `CMakeLists.txt` copies external `*.pef`/`*.dsk` bundles into `$<TARGET_FILE_DIR:classicmac>/mac_apps/` at `POST_BUILD`.
- **Spaceward Ho! 4.0.5 (PPC & 68k) & 3.0.1 Full Rendering Parity (`src/ppc.cpp`, `src/ppc_toolbox.{h,cpp}`, `src/toolbox.{h,cpp}`, `src/mac_vfs.cpp`)**:
  - **Live-Stack `AEProcessAppleEvent` Trampolines**: Both `PPCToolbox` (`__AEFinish`) and 68k `Toolbox` (`0xAE70 _FinishAEMain`) now invoke live `AEProcessAppleEvent` handlers directly on the main CPU call stack (preserving synchronous nested fallback for headless unit tests) so `oapp`/`odoc` handlers that open splash dialogs via `ModalDialog` can yield cleanly across 60 Hz frames instead of aborting mid-handler.
  - **Authentic `WindowRecord.nextWindow` (`+144`) & `visible` (`+110`) RAM Sync**: Added `syncWindowListLinks()` across all window creation/disposal/reordering paths (`NewWindow`, `NewCWindow`, `SelectWindow`, `BringToFront`, `SendBehind`, `DisposeWindow`, `DisposeDialog`, etc.) in both 68k and PPC so apps whose custom window managers walk `LMGetWindowList()` via `nextWindow` (e.g. Spaceward Ho!'s `WMIsXWindow`) recognize and update every window; PPC `ShowWindow`/`HideWindow`/`ShowHide` also sync `WindowRecord.visible` (`+110`) and `updateRgn` (`+122`).
  - **Interactive `ModalDialog` & Callback Safety**: `PPCToolbox::ModalDialog` now waits non-blockingly (`pc -= 4; yieldRequested = true`) when `appRunning_` is true, hit-tests dialog items, and both 68k & PPC `ModalDialog` support live `editText` typing, Backspace, Tab cycling, and `SelectDialogItemText`/`_SelIText` focus. `PPCCPU::callTVector` now saves/restores all 32 GPRs (`gpr[0..31]`), `PPCToolbox::TickCount` advances 1 tick on tight `>= 32`-poll spin-waits (fixing button-flash `ModalFilterProc` timeouts), and both `teDraw` implementations skip hidden windows (`!w->visible`).
  - **Missing Imports & VFS Locks**: Implemented `OffscreenVersion` (`0x0130`), `getindstring` / `stringtonum` / `numtostring` (C-string glue), `LMGetSFSaveDisk`/`LMSetSFSaveDisk`, `StandardPutFile`/`CustomPutFile`, `PackBits`/`UnpackBits`, `SendBehind`, `PBLockRangeSync`/`PBUnlockRangeSync`, 68k `_IsDialogEvent`/`_DialogSelect`, 68k `ListRec.cells` (`+68`) handle packing for `LDEF`s, and `MacVFS::handleHFSDispatch` `0x0010` (`PBLockRange`) / `0x0011` (`PBUnlockRange`). Verified **Spaceward Ho! 4.0.5** live in full 256-color (splash → Create New Galaxy → Player Name → Join → ServerWindow → live Galaxy Map) in both PowerPC (`miss=0`) and 68k modes, plus **Spaceward Ho! 3.0.1** (68k).
- **Configurable Per-App Memory Manager & 32-Bit Clean Extended PowerPC RAM (`src/memory.{h,cpp}`, `src/ppc.cpp`, `src/color_qd.cpp`, `src/quickdraw.cpp`, `src/mac_vfs.cpp`, `src/ppc_toolbox.cpp`)**:
  - Replaced the hardcoded 8 MB split-heap ceiling with per-instance `MemoryProfile` (`addressing32Bit`, `extHeapMB`, `heapCapBytes`) via `Memory::configureMemoryProfile()`. Classic 24-bit 68k apps and `CLASSICMAC_BAREMETAL` keep exact 8 MB 24-bit masking (`0x000000..0x7FFFFF`) with zero extra allocation; PowerPC apps run in 32-bit clean mode with a dynamically sized contiguous Pool 3 at `EXT_RAM_BASE` (`0x01000000+`, default **64 MB**, expanding up to `128 MB` from `'SIZE'` resources, capped at `256 MB`, and honoring optional per-app `heapCapBytes` caps for compatibility).
  - **Invariants**: Always use `mem.maskAddr(addr)` / `mem.rawWritableSlice(addr, len)` / `mem.rawReadableSlice(addr, len)` instead of raw `& 0x00FFFFFFu` or `< RAM_SIZE` checks on pointers that may reside in `EXT_RAM` (applied across `Memory`, `PPCCPU`, `ColorQD`, `QuickDraw`, `MacVFS`, and `PPCToolbox` incl. `StripAddress`/`Translate24To32`/`TempNewHandle`/`Gestalt('ram ')`). `Memory` tracks `extRamHighWater_` so `resetAppHeap()` only zeroes touched extended pages (fast unit tests), and `PPCToolbox::restoreDesktopStateOnExit()` cleanly restores the 24-bit 8 MB profile.
- **Shared HFS/VFS Colon Paths, NDIF Disk Copy 6 (`bcem` + ADC) & Applesauce `.moof` v1 (`src/mac_vfs.cpp`, `src/disk_loader.{h,cpp}`, `tests/test_subsystems.cpp`)**:
  - `MacVFS::resolveParentAndName()` resolves relative colon paths both with (`":sub:file"`) and without (`"sub:file"`, `"Demo Data:Rules:RULES.TXT"`) a leading colon relative to `baseDir` whenever the first segment does not match `volumeName_`, returning `dirNFErr` on missing subdirectories or non-directory traversals; all remaining 24-bit `& 0x00FFFFFFu` masks in `MacVFS` now use `mem.maskAddr(...)`.
  - `DiskLoader` now includes clean-room **NDIF Disk Copy 6.x (`bcem` v11 + ADC decompression)** (`unwrapNDIF()`/`decompressADC()`, unlocking `.img.bin` MacBinary II NDIF images such as Ultimate DOOM and GraphicConverter 4.2.1) and **Applesauce `.moof` v1 (400K SSDD & 800K DSDD Sony 3.5" GCR 6-and-2)** (`unwrapMoof()`, unlocking Dark Castle 1 floppies); `parseHFSRaw()` validates B-Tree Header Node `kind == 1` to cleanly reject NDIF-stripped bare `.img` files instead of mounting 0-item HFS volumes.
- **PowerPC Flagship Compatibility on 64 MB 32-Bit RAM (`src/ppc_toolbox.{h,cpp}`, `tests/test_ppc.cpp`)**:
  - Updated `syncWindowListLinks()`, `GetProcessInformation`, `SndSoundManagerVersion`, and `AEProcessAppleEvent` bare-TVector fallback for 32-bit `EXT_RAM` slices (`rawWritableSlice`/`rawReadableSlice`/`totalLogicalRamBytes()`) and hardened `safeBlockMove` against null/out-of-bounds copies.
  - Added real `GetMemFragment` (loading in-RAM PEF buffers via `PEFLoader::loadPEF`), `GetProcessInformation` `processAppSpec` (`info+56`) leaf filename, `curDirOverride_`/`curVRefOverride_` tracking across `HSetVol`/`SetVol`/`HGetVol`/`FSMakeFSSpec`/`FSOpen`/`OpenDF`, `PBSetFPosSync`/`PBGetFPosSync`/`FSpDirCreate`/`FlushVol`/`HSetFInfo`, `DeviceLoop`, `KeyTranslate`, `Gestalt('fs  ')=7`/`'thds'=7`/`'snd '=0x1CFB`, `MathLib::{str2dec,dec2num,fesetround,fetestexcept,feclearexcept}`, and QuickTime/Nav/AEObject/QDGlobals stubs.
  - Unlocked live PowerPC gameplay/UI across **The Ultimate DOOM PPC** (live 3D E1M1 Hangar), **DOOM I 1.0 PPC** (live 3D E1M5), **Warcraft: Orcs & Humans PPC** (live 640×480 RTS combat & main menu), **Star Wars: Dark Forces Demo PPC** (live Mon Mothma briefing), **Civilization II PPC** (live main menu & full menus), **Brickles Pro PPC** (live 256-color brick-breaker), and **SoundApp PPC** (plus **GraphicConverter 4.2.1**, **Warcraft II**, and **Quake 1 Mac Demo** at `miss=0`).
- **Wave 3 Classic 68k Games (`src/toolbox.cpp`, `tests/test_toolbox_apps.cpp`)**:
  - Added `0xA8EB _StdBits` (routing 5-arg `StdBits` into `colorQD_.copyBits()` targeting `currentPort_` `portPixMap`/BitMap — unlocks **SimCity 2000 1.1** live 256-color isometric city), `0xABCA _DeviceLoop` (invoking guest Pascal `drawingProc(depth, flags, mainGDevice, userData)` via `userItemFinishTramp_` — unlocks **Musical Space Invaders 2.0**), `0xAA60..0xAA65` Menu Color Table Manager (`_GetMCInfo` allocates a real 30-byte `MCTableHandle` terminated by `mctLastIDIndic = -99`), `CurResFile` scoping in `resolveFontNum()`/`resolveFontName()` (skipping `appResourceFork()` when `curResFile() == SYS_RES_REFNUM` — unlocks **Ultima III 1.3**), and `BufPtr (0x010C) = ScrnBase (0x0824)` in `launchApplication()` (clearing Dark Castle 1's high-memory check).
  - Newly verified live 68k classics: **SimCity 2000 1.1** (live 256-color isometric terrain, toolbar & RCI bars), **Ultima III 1.3** (live 256-color party vs dragon), **Musical Space Invaders 2.0**, **The Oregon Trail** (full-art title & `Travel the Trail` intro), and **Lode Runner** (MFS 1984 menu bar & High Scores).
