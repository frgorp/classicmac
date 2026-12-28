# Standalone Classic Script Editor

Independent clean-room Classic Macintosh AppleScript editor and interpreter built for:
- **Linux x64** (self-contained static SDL2 + `--demo-screenshot <out.png>`)
- **Windows x64** (self-contained static SDL2 + `resources/classicmac.rc` icon)
- **Real Classic Mac OS** (PowerPC & Motorola 68k via `-DSCRIPTEDITOR_REAL_MACOS=1`)

## Features
- Syntax-highlighted AppleScript editor (`tell application`, `set`/`to`, `repeat N times`, `display dialog`, `say`, `return`, `-- comments`)
- Balanced syntax checker (`Check Syntax`)
- Clean-room interpreter with variables, arithmetic, and `&` string concatenation
- Live Event Log & Result pane plus `Record`/`Stop`/`Run` buttons
