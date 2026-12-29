# Iron Crusade: Sector 40K

A 100% clean-room 1998-style grimdark gothic sci-fi RTS native to ClassicMac:
pre-rendered 3D isometric sprites for **Iron Crusade**, **Solar Guard**, and
**Chitin Swarm**, seamless volcanic ash & bubbling Bio-Creep terrain, glowing
CRT RLE wireframe silhouettes, pre-rendered 3D HUD portraits, synthesized
11025 Hz PCM sound effects, and a 4-zone riveted steel command console at
`640x480`.

Targets **PowerPC** (native `Joy!peff` PEF/HFS `.dsk` + `IRONCRUSADE_REAL_MACOS=1` PPC)
and **Native Host** (Linux x64 & Win64). A ready-to-launch PEF is shipped at
`apps/iron_crusade/dist/IronCrusade_40K.pef`.

## Playable Modes & Controls
- **Army Modes (`1` / `2` / `3` or top-left pill)**:
  - `1` (`ALLIED`): Combined Arms (Iron Crusade + Solar Guard vs Chitin Swarm)
  - `2` (`GUARD`): Pure Solar Guard Regiment vs Chitin Swarm
  - `3` (`CRUSADE`): Pure Iron Crusade vs Chitin Swarm
- **Left-click / drag marquee**: Select unit or up to 12 units (2x6 CRT wireframe grid).
- **Right-click** *(Option-click on Classic Mac)*: Smart Move / Attack.
- **Minimap click / Arrows / WASD**: Pan the `1408x1024` ash-waste battlefield.
- **Hotkeys**: `M` Move, `A` Attack-Move, `H` Hold, `S` Stop, `B` Drop Chapel / Motor Pool,
  `T` Iron Trooper, `D` Iron Dread-Mech, `V` Servitor Harvester,
  `R` Guard Rifle Squad, `C` Regimental Officer (`HOLD THE LINE!` aura),
  `K` Ironclad Battle Tank, `E` Earthshaker Artillery, `O` Orbital Strike.
- **`AUTO:1` / `AUTO:0`**: Toggle Auto-Commander skirmish AI in the top-left HUD.

## Builds
- **Standalone Linux x64 / Win64**: CMake (`apps/iron_crusade/CMakeLists.txt`,
  `SDL_AUDIO ON`), supports
  `--headless-screenshot <out.ppm> --frames <N> [--faction allied|guard|crusade] [--select trooper|dread|tank|officer|arty|rifle] [--single-select]`.
- **Real Classic Mac OS PowerPC (`IRONCRUSADE_REAL_MACOS=1`)**: `src/iron_crusade_macos_main.cpp`
  + `resources/iron_crusade.r` (Retro68 / `cmake/multiversal_stubs/`). Uses Sound Manager
  `'snd '` Format 1 handles when `<Sound.h>` is present.
- **Native 32-bit BE PowerPC PEF + HFS `.dsk`**: Compile `src/iron_crusade_ppc_guest.cpp`
  + `src/iron_crusade_core.cpp` with `powerpc-linux-gnu-g++ -O2 -mcpu=603e -ffreestanding
  -fno-exceptions -fno-rtti -fno-jump-tables -nostdlib`, extract `PT_LOAD`, and package with
  `tools/mk_iron_crusade_pkg.cpp` + `tools/macpkg/macpkg.cpp` (emits
  `IronCrusade_40K.pef`, `.bin`, and `.dsk`).
