# ClassicMac Bare-Metal OS (Platform-Agnostic Kernel + HAL + BSP)

Portable bare-metal ClassicMac OS 7.5.5 kernel running the **real** ClassicMac emulator core (`src/memory.cpp`, `src/m68k.cpp`, `src/ppc.cpp`, `src/quickdraw.cpp`, `src/color_qd.cpp`, `src/fonts.cpp`) with an interactive **Sandboxed App Launcher**, **zero** host OS, and **zero** board-specific coupling inside `kernel/` or `include/`.

## Architecture
```text
baremetal/
├── Makefile                    # Generic multi-platform build: PLATFORM ?= pc_x86_64
├── include/bm/
│   ├── hal.h                   # Platform- & arch-agnostic bm::hal::* contract
│   ├── sandbox.h               # Portable AppSandbox state machine & watchdog policy
│   └── kruntime.h              # Portable freestanding heap & kprintf API
├── kernel/                     # ZERO arch/board/fw/inline-asm coupling
│   ├── kmain.cpp               # OS shell, QuickDraw sandbox, App Launcher & 4-part self-test
│   ├── sandbox.cpp             # Preemptive timer watchdog & HAL fault unwind
│   ├── kruntime.cpp            # Freestanding heap, libc, portable math
│   └── klibcxx.cpp             # Minimal freestanding C++17 string/hash runtime (LP64/LLP64/ILP32)
└── platform/
    ├── pc_x86_64/              # LIVE: Multiboot1 x86_64 PC (Bochs VBE, PIT, PIC, PS/2, COM1)
    ├── uefi_mac_x86_64/        # LIVE: Intel Mac / MacBook UEFI PE32+ (BOOTX64.EFI, GOP)
    ├── ofw_ppc/                # LIVE: Apple PowerPC G3/G4/G5 Open Firmware (ZERO PPC emulation!)
    └── rpi_aarch64/            # LIVE: Raspberry Pi 3B/4B AArch64 (kernel8.img, VideoCore Mailbox)
```

## Build & Run All 4 Live Platforms
```bash
# 1. Generic x86_64 PC (Multiboot1 + Bochs VBE)
make -C baremetal PLATFORM=pc_x86_64 -j
make -C baremetal PLATFORM=pc_x86_64 run-qemu

# 2. Intel Mac / MacBook UEFI (BOOTX64.EFI + OVMF GOP)
make -C baremetal PLATFORM=uefi_mac_x86_64 -j
make -C baremetal PLATFORM=uefi_mac_x86_64 run-qemu

# 3. Apple PowerPC G3 / G4 / G5 (Open Firmware IEEE-1275, ZERO PPC emulation!)
make -C baremetal PLATFORM=ofw_ppc -j
make -C baremetal PLATFORM=ofw_ppc run-qemu-g4   # or run-qemu-g3

# 4. Raspberry Pi 3B / 4B (AArch64 kernel8.img + VideoCore Mailbox)
make -C baremetal PLATFORM=rpi_aarch64 -j
make -C baremetal PLATFORM=rpi_aarch64 run-qemu
```

## Adding a New Platform
1. Create `platform/<board>/` with `platform.mk`, boot stub, and `hal_<board>.cpp`.
2. Implement `include/bm/hal.h` (display framebuffer, timer hook, fault hook + `saveContext`/`restoreContext`, debug output, input, guard page, `flushInstructionCache`, `perfFreqHz`).
3. Build with `make -C baremetal PLATFORM=<board>` — **zero edits to `kernel/` or `include/` required**.
