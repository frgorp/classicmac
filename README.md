# ClassicMac — ROM-Free Mac OS 7.5.5 Emulator

An immediately launchable **Classic Macintosh (Mac OS 7.5.5 / Motorola 68000)** emulator written in **C++17** with a self-contained **SDL2 + OpenGL + Dear ImGui** frontend — **no proprietary Apple ROM dump or System boot disk required**.

Just build and run `./classicmac` (Linux) or `classicmac.exe` (Windows x64) to boot straight into a working Color or Monochrome Mac OS 7.5.5 desktop with real synthesized Macintosh audio (startup chime & `SysBeep`), built-in apps, a dual-mode web browser (`litehtml` + embedded `QuickJS-ng`), GPU CRT/phosphor shaders, a live 68000 debugger, and a hex memory editor.

---

## Screenshots

| Mac OS 7.5.5 Startup | Mac OS 7.5.5 Hi-Res Desktop (`1024×684` Daily Driver) |
| :---: | :---: |
| ![Mac OS 7.5.5 Boot](docs/screenshots/boot_os755.png) | ![Mac OS 7.5.5 Hi-Res Desktop](docs/screenshots/desktop_hires_1024x684.png) |

| Classic `512×342` Color Mode | Classic `512×342` 1-bit Monochrome Mode |
| :---: | :---: |
| ![Mac OS 7.5.5 Desktop](docs/screenshots/desktop_os755.png) | ![Monochrome Desktop](docs/screenshots/desktop_mono.png) |

| MacWeb Browser (`litehtml` + `QuickJS`, Native 68000) | QuickDraw Showcase (Native 68000 Code) |
| :---: | :---: |
| ![MacWeb 68k Browser](docs/screenshots/browser_68k.png) | ![QuickDraw 68k](docs/screenshots/quickdraw_68k.png) |

---

## How ClassicMac Avoids Proprietary Apple ROMs (Clean-Room HLE)

Traditional Classic Mac emulators (Mini vMac, Basilisk II, SheepShaver) emulate the low-level motherboard hardware and require a copyrighted Apple Macintosh ROM image (128 KB – 4 MB) plus a System Software disk image to boot, because the Macintosh Toolbox and OS live inside that ROM.

ClassicMac gets around the Apple ROM licensing restriction by using **clean-room High-Level Emulation (HLE)** instead of executing Apple's copyrighted ROM code:

1. **Real Motorola 68000 CPU Core**: Guest Macintosh applications still run genuine Motorola 68000 machine code (`CODE 0` Jump Table + `CODE 1` segments) inside a 24-bit big-endian 4 MB Mac memory map with authentic Low-Memory Globals (`$0000–$0FFF`), `Ptr`/`Handle` Memory Manager, and `ScrnBase` framebuffer.
2. **A-Line (`0xAxxx`) Trap Interception**: On a real 68k Macintosh, apps invoke the OS and Toolbox via unimplemented 68000 opcodes starting with `0xA` (e.g., `_NewWindow`, `_FrameRoundRect`, `_DrawString`, `_GetNextEvent`, `_Gestalt`). Instead of jumping into Apple ROM routines, ClassicMac's CPU traps `0xA000–0xAFFF` directly into clean-room C++ implementations of the Mac OS 7.5.5 Toolbox (`src/toolbox.cpp`, `src/quickdraw.cpp`).
3. **Clean-Room OS 7.5.5 Shell & Synthetic ROM Stub**: Finder 7.5.5, WindowShade, the Control Strip, bitmap fonts (Chicago, Geneva, Monaco), Desk Accessories, and a minimal synthetic ROM header at `$400000` are implemented from scratch in C++ — **zero bytes of Apple ROM or System Software are included or required**.
4. **Why It's Fast (and the Tradeoff)**: Because Toolbox calls execute natively in compiled C++ rather than emulating thousands of 68000 ROM instructions per draw call, booting and UI rendering are nearly instantaneous. The honest tradeoff of HLE vs. low-level ROM emulation is compatibility: well-behaved Toolbox apps run great, while software that jumps directly into undocumented internal Apple ROM addresses or bangs raw VIA/SCC/SCSI hardware registers directly will not work the same way it would on a ROM-based emulator.

---

## Features

- **Zero ROM / Zero Setup**: Launch and boot straight into Mac OS 7.5.5 (Happy Mac → Welcome to Macintosh 7.5.5 → Finder).
- **Real Motorola 68000 CPU & Clean-Room Mac OS 7.5.5 Toolbox**:
  - 24-bit classic Mac addressing, big-endian memory bus, Low-Memory Globals (`$0000–$0FFF`), Memory Manager (`Ptr` + relocatable `Handle`), Segment Loader (`CODE 0`/`CODE 1`), and `Gestalt('sysv') == 0x0755`.
  - Clean-room A-line trap dispatcher (`0xA000–0xAFFF`) covering Memory Manager, QuickDraw & Color QuickDraw (`_ForeColor`, `_RGBForeColor`), Window/Menu/Event/Resource Managers, Segment Loader, OS Utilities, and HLE Web Extension traps (`$A8F0–$A8F6`).
- **Dual-Mode Web Browser (`litehtml` + Embedded `QuickJS-ng`)**:
  - Renders HTML/CSS and **PNG/JPEG/GIF/BMP images** (`stb_image`, full Color QuickDraw + 4×4 Bayer ordered dithering in 1-bit Monochrome mode) with [`litehtml`](https://github.com/litehtml/litehtml) into the Classic Mac QuickDraw framebuffer and executes inline JavaScript (`document.write`, `console.log`, `navigator`, `location`, with an interrupt timeout guard) via embedded [`QuickJS-ng`](https://github.com/quickjs-ng/quickjs).
  - Native TLS 1.3 HTTPS transport (WinHTTP on Windows, dynamically loaded `libcurl` on Linux) built to browse retro Mac sites like `https://www.macintoshrepository.org/`, `macintoshgarden.org`, `frogfind.com`, and `68k.news`, with `.bin`/`.dsk` download support.
  - Available in **two modes**:
    1. **OS-Embedded (`MacWeb 7.5 (OS)`)** — integrated directly into the Mac OS 7.5.5 desktop (Macintosh HD, Apple Menu, and Control Strip `Web` button).
    2. **Native 68000 App (`MacWeb (68k)`)** — a real Motorola 68000 `CODE 0`/`CODE 1` application running on the emulated 68000 CPU and driving the browser through A-line traps (`$A8F0–$A8F6`).
- **Mac OS 7.5.5 Desktop & Built-in Software**:
  - **Finder 7.5.5**: `Macintosh HD`, `Trash`, Icon/List views, Color Labels menu, Balloon Help `?`, Application Switcher, **WindowShade** title-bar double-click collapse, Zoom boxes, 3D scrollbars, and collapsible bottom-left **Control Strip**.
  - **Apps & Desk Accessories**: `SimpleText`, `Stickies` (pastel notes), `MacPaint` (12-color & monochrome), `Calculator`, `Puzzle`, `Note Pad`, and `Control Panels`.
  - **5 Built-in Native 68000 Machine-Code Apps**: `MacWeb (68k)`, `Bounce (68k)`, `QuickDraw (68k)`, `Moire Art (68k)`, and `Hello Mac (68k)`.
- **Real SDL2 Audio & Native Input/Windowing**:
  - Real-time 44.1 kHz PCM audio synthesis via SDL2 Audio (with WASAPI/DirectSound/WinMM on Windows, ALSA/PulseAudio/PipeWire on Linux) playing the warm Classic Macintosh startup chord chime and `SysBeep`, with live mute & volume controls.
  - Responsive SDL2 mouse/wheel/keyboard input (full arrow, Page Up/Down, Home/End, Delete, and international text input support) plus **drag-and-drop** loading for `.bin`, `.dsk`, `.img`, `.rsrc`, and `.frag` files.
- **External Classic Mac File Loader**: Open or drag-and-drop `.bin` (MacBinary I/II/III), `.dsk`/`.img`/`.hfv`/`.image` (HFS, MFS, Disk Copy 4.2), and `.rsrc` (raw Macintosh Resource Forks) via `Emulator → Open Mac App or Disk Image...`.
- **High-Resolution Daily-Driver Mode (`1024×684`) with Automatic `512×342` Fallback (`Ctrl+H`)**:
  - Boots into a crisp, spacious **`1024×684`** Mac OS 7.5.5 desktop (exact 2× Classic aspect ratio) for comfortable daily driving in `MacWeb`, `SimpleText`, `Finder`, and `Stickies` — toggleable live via `View → High-Resolution Mode (1024x684)` (`Ctrl+H`), the Control Strip `HiRes`/`512px` pill, Control Panels, or `--hires` / `--classic-res`.
  - **Hidden `'HRES'` Application Capability Header & Full-Speed Unlock**: 68000 apps can opt into `1024×684` mode by embedding a 16-byte big-endian `'HRES'` header (`magic='HRES', version=1, flags, prefW, prefH, minW, minH`) either as a Macintosh `'HRES'` resource (ID `0`/`128`, ignored by real Mac OS) or inside `CODE 1`, and reading live screen dimensions from `qd.screenBits.bounds` or `Gestalt('hres')`. When running in HRES mode, ClassicMac **unlocks the 16 MHz CPU throttle** so `'HRES'` apps run at full host CPU speed (with automatic idle-yield on `_GetNextEvent` / `_WaitNextEvent`, and `Gestalt('clk ') == 0xFFFFFFFF`).
  - **Automatic Legacy Fallback**: `MacWeb (68k)` embeds `'HRES'` and runs natively at `1024×684` full speed; vintage or non-`'HRES'` 68000 apps (`Bounce`, `QuickDraw`, Macintosh Repository `.bin` apps) **automatically fall back to Classic `512×342` (16 MHz cap)** and seamlessly restore `1024×684` when they exit.
- **Color QuickDraw & 1-Bit Monochrome Toggle (`Ctrl+M`)**: Switch live between Color Macintosh (Mac II / 7.5.5) and classic 1-bit Macintosh Plus monochrome.
- **Hardware-Accelerated OpenGL Display & Extensible Shader Pipeline (`Ctrl+G`)**:
  - Self-contained OpenGL 2.0+ textured-quad renderer (`SDL2` + `SDL_GL_GetProcAddress`, zero GLEW/GLAD dependencies) with dynamic aspect-preserving scaling.
  - 7 stackable built-in GLSL shader modifiers (`CRT Curvature`, `CRT Scanlines`, `Phosphor Bloom`, `Aperture Grille`, `RGB Convergence`, `CRT Vignette`, `Amber P3 Phosphor`) with live intensity sliders, plus runtime custom `.frag` loading (see [`shaders/example_night_phosphor.frag`](shaders/example_night_phosphor.frag)) and C++ `ShaderPipeline::addModifier(...)`.
- **Multi-Viewport Tool Windows (Dear ImGui Docking)**: Drag any tool window outside the emulator window to pop it out into its own native OS window:
  - **68000 CPU & Registers Debugger (`Ctrl+D`)**: Live view and editing of `D0–D7`, `A0–A7`, `PC`, `SR`, `USP`, `SSP`, flags, disassembly, and A-line trap log with Pause / Step 1 / Step 10 / Step 100 controls.
  - **Main Memory Viewer & Live Editor (`Ctrl+E`)**: Live Hex + ASCII dump across the 4 MB RAM/ROM space with quick jumps (`LowMem`, `Heap`, `PC`, `SP`, `A5`, `ScrnBase`, `ROM`), Hex/ASCII search, and live memory writes.
- **Cross-Platform & Self-Contained**: Builds cleanly for both **Linux x64** and **Windows x64** (MinGW-w64 static binary with zero extra runtime DLLs), with unit & integration tests written in **GoogleTest**.

---

## Building (Linux & Windows x64 Cross-Compile)

Dependencies (`SDL2`, `Dear ImGui`, `GoogleTest`, `litehtml`, and `QuickJS-ng`) are resolved automatically via CMake `FetchContent` (or locally from `.deps/` if pre-populated).

Using `make`:

```bash
make linux   # -> build-linux/classicmac
make win64   # -> build-win64/classicmac.exe (static MinGW-w64 x64 binary)
make all     # -> builds both Linux and Windows x64
make test    # -> runs all GoogleTest unit & 68000 integration tests on Linux
```

Or directly with CMake:

```bash
# Linux
cmake -S . -B build-linux -DCMAKE_BUILD_TYPE=Release
cmake --build build-linux -j$(nproc)
ctest --test-dir build-linux --output-on-failure

# Windows x64 (MinGW-w64 cross-compile from Linux)
cmake -S . -B build-win64 -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-mingw64.cmake
cmake --build build-win64 -j$(nproc)
```

---

## Running

```bash
./build-linux/classicmac
# or on Windows:
build-win64\classicmac.exe
```

CLI options:
- `--fast-boot` — skip the startup animation
- `--color` / `--mono` — start in Color QuickDraw (default) or 1-bit Monochrome mode
- `--hires` / `--classic-res` — start in `1024×684` High-Resolution Daily-Driver mode (default) or classic `512×342` mode
- `--crt` — enable the Classic CRT OpenGL shader preset
- `--shader <file.frag>` — load a custom GLSL fragment shader modifier at startup
- `--scale 1|2|3` — initial display scale (default `2` = `1024×684`)
- `--no-bezel` / `--scanlines` — toggle Platinum bezel and scanlines
- `--mute` — launch with audio muted
- `--open <file>` — mount or launch a `.bin`, `.dsk`, `.img`, or `.rsrc` file
- `--run-demo <browser|bounce|qd|moire|hello>` — boot directly into a built-in native 68000 app
- `--headless-screenshot <out.ppm> --frames <N>` — render headlessly to a PPM image

---

## AI Assistance

This project was designed and built collaboratively with **AI assistance** (Google Antigravity / Gemini), which helped architect and implement the Motorola 68000 CPU core, clean-room HLE Mac OS 7.5.5 Toolbox, QuickDraw renderer, Finder/desktop environment, `litehtml` + `QuickJS-ng` browser integration (both OS-embedded and 68000-native), OpenGL GLSL shader pipeline, debugger/memory inspector windows, MinGW-w64 Windows cross-compilation setup, and GoogleTest suite.

## License

Licensed under the [MIT License](LICENSE). Third-party libraries fetched during the build (`SDL2`, `Dear ImGui`, `litehtml`, `QuickJS-ng`, `stb_image`, `GoogleTest`) remain under their respective open-source licenses.
