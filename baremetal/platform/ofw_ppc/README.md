# Apple PowerPC G3 / G4 / G5 Open Firmware BSP (`ofw_ppc`)

Runs ClassicMac Bare-Metal OS **natively on PowerPC G3, G4, and G5** Macs (and QEMU `mac99` with `openbios-ppc`) with **ZERO PowerPC emulation** (`PLAT_NATIVE_PPC := 1`, `src/ppc.cpp` is not compiled or linked). Legacy 68k apps run on ClassicMac's real big-endian `src/m68k.cpp` engine — just like Mac OS 7.5.5 on Power Macintosh!

## Build
```bash
make -C baremetal PLATFORM=ofw_ppc
```

## Boot in QEMU (`mac99` Power Mac G4 & G3)
```bash
~/.local/bin/qemu-system-ppc -M mac99 -cpu G4 -m 256M -g 1024x768x32 \
  -kernel baremetal/build/ofw_ppc/classicmac-os.elf -serial stdio

~/.local/bin/qemu-system-ppc -M mac99 -cpu G3 -m 256M -g 1024x768x32 \
  -kernel baremetal/build/ofw_ppc/classicmac-os.elf -serial stdio
```

## Boot on Real Apple Power Mac G3 / G4 / G5
1. Copy `classicmac-os.elf` to the root of an HFS/HFS+ (or FAT32) partition/USB stick.
2. Hold **`Cmd+Opt+O+F`** at startup chime to enter Open Firmware.
3. Run:
   - Internal drive: `boot hd:,\classicmac-os.elf` (or specify partition e.g. `hd:2,\classicmac-os.elf`)
   - USB drive: `boot ud:,\classicmac-os.elf` (or `devalias` to check USB alias on G3/G4/G5)

## Hardware Details
- **Entry**: IEEE-1275 client interface pointer in `r5` (`finddevice`, `child`, `getprop`, `write`).
- **Display**: Open Firmware `screen` node (`address`, `width`, `height`, `depth`, `linebytes`), big-endian 32-bit `0x00RRGGBB` LFB.
- **CPU ID**: Reads `PVR` (`SPR 287`) to report `PowerPC G3 (750)`, `G4 (7400/7450)`, or `G5 (970)`.
- **Preemption & Faults**: Installs single-word `ba` handlers at `0x300` (DSI/`PageFault`), `0x700` (Program/`DivideByZero`), and `0x900` (100 Hz Decrementer watchdog), unwinding safely via `rfi` into `hal_restore_context`.
- **I-Cache Coherency**: `flushInstructionCache()` uses `dcbst`/`sync`/`icbi`/`isync` with a 32-byte stride (safe across G3/G4 32B and G5 128B cache lines).
