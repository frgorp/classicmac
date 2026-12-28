# Standalone Classic Calculator

Independent clean-room Classic Macintosh Standard & Scientific Calculator built for:
- **Linux x64** (self-contained static SDL2 + `--demo-screenshot <out.png>`)
- **Windows x64** (self-contained static SDL2 + `resources/classicmac.rc` icon)
- **Real Classic Mac OS** (PowerPC & Motorola 68k via `-DCALCULATOR_REAL_MACOS=1`)

## Features
- Standard & Scientific modes (`sin`, `cos`, `tan`, `asin`, `acos`, `atan`, `ln`, `log10`, `exp`, `x^2`, `x^y`, `sqrt`, `1/x`, `n!`, `pi`, `e`, `DEG`/`RAD`)
- Memory keys (`MC`, `MR`, `M+`, `M-`) with live `M` LCD indicator
- Live Paper Tape history panel
- Regional decimal and thousands separator formatting (`1,234.56` / `1.234,56`)
