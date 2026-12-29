# ClassicMac Bare-Metal OS (Platform-Agnostic Kernel + HAL + BSP)

Portable bare-metal ClassicMac OS kernel running the **real** ClassicMac emulator core (`src/memory.cpp`, `src/m68k.cpp`, `src/ppc.cpp`, `src/quickdraw.cpp`, `src/color_qd.cpp`, `src/fonts.cpp`) with **zero** host OS and **zero** board-specific coupling inside `kernel/` or `include/`.

## Architecture
```text
baremetal/
├── Makefile                    # Generic multi-platform build: PLATFORM ?= pc_x86_64
├── include/bm/
│   ├── hal.h                   # Platform- & arch-agnostic bm::hal::* contract
│   ├── sandbox.h               # Portable AppSandbox state machine & watchdog policy
│   └── kruntime.h              # Portable freestanding heap & kprintf API
├── kernel/                     # ZERO x86 / QEMU / Bochs / PIT / PIC / PS2 / COM1 / asm
│   ├── kmain.cpp               # OS shell, live QuickDraw sandbox & 4-part self-test
│   ├── sandbox.cpp             # Preemptive timer watchdog & HAL fault unwind
│   ├── kruntime.cpp            # Freestanding heap, libc, portable math
│   └── klibcxx.cpp             # Minimal freestanding C++17 string/hash runtime
└── platform/
    ├── pc_x86_64/              # LIVE: Multiboot1 x86_64 PC (QEMU, Bochs, VirtualBox, GRUB2)
    ├── ofw_ppc/                # LIVE: Apple PowerPC G3/G4/G5 Open Firmware (ZERO PPC emulation!)
    ├── rpi_aarch64/            # Porting skeleton: Raspberry Pi 4/5 (AArch64)
    └── uefi_mac_x86_64/        # Porting skeleton: Intel Mac / MacBook (UEFI GOP)
```

## Build & Run
```bash
# Generic x86_64 PC (Multiboot1 + Bochs VBE)
make -C baremetal PLATFORM=pc_x86_64
make -C baremetal PLATFORM=pc_x86_64 run-qemu

# Apple PowerPC G3 / G4 / G5 (Open Firmware IEEE-1275, ZERO PPC emulation!)
make -C baremetal PLATFORM=ofw_ppc
make -C baremetal PLATFORM=ofw_ppc run-qemu-g4   # or run-qemu-g3
```

## Adding a New Platform (Raspberry Pi, Intel Mac, etc.)
1. Create `platform/<board>/` with `platform.mk`, boot stub, and `hal_<board>.cpp`.
2. Implement the functions in `include/bm/hal.h` (display framebuffer, timer hook, fault hook + `saveContext`/`restoreContext`, debug output, input, guard page, `flushInstructionCache`).
3. Build with `make -C baremetal PLATFORM=<board>` — **zero edits to `kernel/` or `include/` required**.

See `platform/ofw_ppc/README.md`, `platform/rpi_aarch64/README.md`, and `platform/uefi_mac_x86_64/README.md`.
