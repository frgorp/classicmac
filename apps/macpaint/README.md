# Standalone Classic MacPaint 2.0

Independent clean-room Classic Macintosh 16-color paint application built for:
- **Linux x64** (SDL2 host + headless `--demo-screenshot <out.png>`)
- **Windows x64** (SDL2 host + `resources/classicmac.rc` icon)
- **Real Classic Mac OS** (PowerPC & Motorola 68k via `-DMACPAINT_REAL_MACOS=1`)

## Features
- 12 classic tools: Pencil, Brush 1px/3px/6px, Spray Can, Line, Rect Frame/Fill, Oval Frame/Fill, Scanline Paint Bucket Fill, and Eraser
- 8 classic 8x8 fill patterns + 16-color Classic Mac palette
- 32-level Undo / Redo (`Ctrl/Cmd+Z`, `Ctrl/Cmd+Shift+Z` / `Y`)
- Clean-room dependency-free PNG, BMP, and PPM export (`Ctrl/Cmd+S`)

## Build & Run
```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build
./build/macpaint --demo-screenshot macpaint_demo.png
```
