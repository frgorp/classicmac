# ClassicMac PowerPC App SDK

`apps/ppc_sdk/classicmac_ppc_sdk.h` is a clean-room, dependency-free C/C++ header
for building native 32-bit Big-Endian PowerPC PEF/CFM applications that run on
ClassicMac OS 7.5.5 (`InterfaceLib`, `StdCLib`, `MathLib`, `FixMathLib`,
`ControlsLib`, `WindowsLib`, `MenusLib`, `DialogsLib`, `ThreadsLib`,
`QuickTimeLib`, and `DrawSprocketLib`).

## Quick Start

1. **Include the SDK header** in your PowerPC source file:
   ```c
   #include "classicmac_ppc_sdk.h"
   ```
   Declare or call `InterfaceLib` CFM imports directly using standard Mac OS
   7.5.5 prototypes (for example `GetScriptManagerVariable`, `CharacterType`,
   `FindWordBreaks`, `StyledLineBreak`, `Color2Index`, `InvertColor`,
   `GetSubTable`, `GetBatteryInfo`, `CurrentProcessorSpeed`, and `ExitToShell`).

2. **Compile 32-bit Big-Endian PowerPC code**:
   ```bash
   powerpc-linux-gnu-g++ -O2 -mcpu=603e -Iapps/ppc_sdk -c my_app.cpp -o my_app.o
   ```
   Package the compiled code/data sections into a `Joy!peff` (`pwpc`) data fork
   with a resource fork containing:
   - `'cfrg'` ID `0`: CFM code fragment descriptor pointing at the data fork
   - `'HRES'` ID `0` *(optional)*: marks the app Hi-Res / 24-bit TrueColor aware
     so ClassicMac preserves live desktop resolution (`1024x684`, `1920x1080`, ...)
   - `'SIZE'` ID `-1`: preferred and minimum memory partition sizes

3. **Window Centering & Clean Exit**:
   - Use `cmCenterRect(winW, winH, screenW, screenH)` to center fixed-size windows
     below the 20 px Mac menu bar on any resolution.
   - Always call `ExitToShell()` (or return cleanly from `main()`). ClassicMac
     automatically restores the host desktop resolution, non-indexed 24-bit color
     mode, standard Mac II 256-color CLUT, origin `(0, 0)`, clip region, pen
     state, and black/white foreground/background colors on exit.

4. **Launch in ClassicMac**:
   - Via CLI: `./classicmac --open /path/to/MyApp.bin` (or `.hqx` / `.sit` / `.dsk`)
   - Programmatically: `PPCToolbox::launchApplication(name, dataFork, rsrc, err)`
   - Built-in showcase & arcade apps live in `apps/ppc_demos/` (separate from the
     OS/Toolbox core in `src/ppc_toolbox.cpp`).
