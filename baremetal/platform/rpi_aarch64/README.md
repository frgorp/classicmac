# Raspberry Pi 3B / 4B (AArch64) BSP (`rpi_aarch64`)

Live bare-metal ClassicMac OS 7.5.5 **64-bit ARM (`kernel8.img`)** port built with `aarch64-linux-gnu-g++`.

## What It Drives
- Entry at `0x80000`: parks cores 1..3, drops EL3 -> EL2 -> EL1, enables FP/SIMD (`CPACR_EL1`), installs `VBAR_EL1` vectors.
- Runtime `MIDR_EL1` detection for Raspberry Pi 3B (`BCM2837`, `0x3F000000` + QA7 local timer) and Pi 4B (`BCM2711`, `0xFE000000` + GIC-400 PPI 30).
- PL011 UART0 serial, VideoCore Property Mailbox `1024x684x32` linear framebuffer (Normal-NC mapped for cache coherency), EL1 identity MMU with unmapped 4 KB Guard Page at `0x00E00000` (Data Abort `EC=0x25`), 100 Hz ARM Generic Timer (`CNTP_TVAL_EL0`), and `brk #0` fault unwind.

## Build & Boot
```bash
make -C baremetal PLATFORM=rpi_aarch64 -j
make -C baremetal PLATFORM=rpi_aarch64 run-qemu
```
Copy `build/rpi_aarch64/kernel8.img` onto a Raspberry Pi FAT32 boot partition (`arm_64bit=1` in `config.txt`) or run in QEMU (`-M raspi3b -m 1G`).
