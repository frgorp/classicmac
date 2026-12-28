# Standalone QuickTime 2.5 MoviePlayer

Independent clean-room Classic Macintosh movie player built for:
- **Linux x64** (self-contained static SDL2 + `--demo-screenshot <out.png>`)
- **Windows x64** (self-contained static SDL2 + `resources/classicmac.rc` icon)
- **Real Classic Mac OS** (PowerPC & Motorola 68k via `-DMOVIEPLAYER_REAL_MACOS=1`)

## Features
- 3 clean-room procedural animated clips (120 frames @ 24 fps): 3D Specular Boing Globe, Retro Plasma Wave, Starfield Warp
- Interactive QuickTime 2.5 controller bar: Play/Pause, draggable scrubber timeline, Step Back/Forward, Loop toggle, and Normal/High/Best quality selector
