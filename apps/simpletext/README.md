# Standalone Classic SimpleText 1.3

Independent clean-room Classic Macintosh rich-text editor built for:
- **Linux x64** (SDL2 host + headless `--demo-screenshot <out.png>`)
- **Windows x64** (SDL2 host + `resources/classicmac.rc` icon)
- **Real Classic Mac OS** (PowerPC & Motorola 68k via `-DSIMPLETEXT_REAL_MACOS=1`)

## Features
- MacRoman text editing with CRLF/CR normalization and range selection
- Per-character style runs: Bold (`Ctrl/Cmd+B`), Italic (`Ctrl/Cmd+I`), Underline (`Ctrl/Cmd+U`)
- Smart Quotes converting ASCII quotes to MacRoman curly quotes (`0xD2`-`0xD5`)
- Case-sensitive/insensitive Find & Find Next with wrap-around
- Word / Line / Character statistics, 32-level Undo / Redo, and `.txt` load/save

## Build & Run
```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build
./build/simpletext --demo-screenshot simpletext_demo.png
```
