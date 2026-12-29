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

## Freestanding ELF32 Sample (`hello_ppc.cpp`)

Compile a standalone freestanding C++ PowerPC binary directly with GCC:

```bash
powerpc-linux-gnu-g++ -O2 -mcpu=603e -ffreestanding -nostdlib -static \
  -fno-exceptions -fno-rtti -fno-asynchronous-unwind-tables \
  -Iapps/ppc_sdk -Wl,-n -Wl,-Ttext=0x00010000 -Wl,-e,_start \
  -Wl,--build-id=none -s apps/ppc_sdk/hello_ppc.cpp -o /tmp/hello_ppc.elf
```

Load and execute it on `PPCCPU` using `PEFLoader::loadELF32()`. Calling
`_start(10)` computes `cmCenterRect(500, 340, 1400, 800)` -> `(left=450, top=240)`,
XORs with `CM_FOURCC('C','M','P','C')`, and adds `fib(10) = 55`, returning the
exact big-endian 32-bit result in `r3`.

## Freestanding GUI Sample (`qd_demo_ppc.cpp`)

Compile a standalone freestanding PowerPC QuickDraw/Windows/Events GUI sample
using the `CMToolboxTable` TVector dispatch table:

```bash
powerpc-linux-gnu-g++ -O2 -mcpu=603e -ffreestanding -nostdlib -static \
  -fno-exceptions -fno-rtti -fno-asynchronous-unwind-tables \
  -Wall -Wextra -Werror -Iapps/ppc_sdk \
  -c apps/ppc_sdk/qd_demo_ppc.cpp -o /tmp/qd_demo_ppc.o
```

`cmRunQDDemoPPC()` creates a centered window via `cmCenterRect()`, renders RGB
banner/oval shapes and Pascal text via `InterfaceLib` TVectors, polls
`WaitNextEvent`, and exits cleanly via `ExitToShell`.
