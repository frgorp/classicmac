# Iron Crusade: Sector 40K

A 100% clean-room 1998-style grimdark gothic sci-fi RTS native to ClassicMac:
pre-rendered 3D isometric sprites, seamless volcanic ash & bubbling Bio-Creep
terrain, glowing CRT RLE wireframe silhouettes, pre-rendered 3D HUD portraits,
and a 4-zone riveted steel command console at `640x480`.

Targets **PowerPC** (native `Joy!peff` PEF/HFS `.dsk` + `IRONCRUSADE_REAL_MACOS=1` PPC)
and **Native Host** (Linux x64 & Win64).

## Controls
- **Left-click / drag marquee**: Select unit or up to 12 units (2x6 CRT wireframe grid).
- **Right-click** *(Option-click on Classic Mac)*: Smart Move / Attack.
- **Minimap click / Arrows / WASD**: Pan the `1408x1024` ash-waste battlefield.
- **Hotkeys**: `M` Move, `A` Attack-Move, `H` Hold, `S` Stop, `B` Build Drop Chapel,
  `T` Train Iron Trooper, `D` Train Iron Dread-Mech, `V` Train Servitor Harvester,
  `O` Orbital Strike.
- **`AUTO:1` / `AUTO:0`**: Toggle Auto-Commander skirmish AI in the top-left HUD.

## Builds
- **Standalone Linux x64 / Win64**: CMake (`apps/iron_crusade/CMakeLists.txt`), supports
  `--headless-screenshot <out.ppm> --frames <N> [--single-select]`.
- **Real Classic Mac OS PowerPC (`IRONCRUSADE_REAL_MACOS=1`)**: `src/iron_crusade_macos_main.cpp`
  + `resources/iron_crusade.r` (Retro68 / `cmake/multiversal_stubs/`).
- **Native 32-bit BE PowerPC PEF + HFS `.dsk`**: Compile `src/iron_crusade_ppc_guest.cpp`
  + `src/iron_crusade_core.cpp` with `powerpc-linux-gnu-g++ -O2 -mcpu=603e -ffreestanding
  -fno-exceptions -fno-rtti -fno-jump-tables -nostdlib`, extract `PT_LOAD`, and package with
  `tools/mk_iron_crusade_pkg.cpp` + `tools/macpkg/macpkg.cpp`.
