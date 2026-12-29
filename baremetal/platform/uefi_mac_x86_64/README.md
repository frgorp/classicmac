# Intel Mac / MacBook UEFI BSP (`uefi_mac_x86_64`)

Live bare-metal ClassicMac OS 7.5.5 PE32+ UEFI application (**`BOOTX64.EFI`**) built with `x86_64-w64-mingw32-g++` (zero `gnu-efi` dependency).

## What It Drives
- Clean-room UEFI 2.x ABI (`efi_main` queries `EFI_GRAPHICS_OUTPUT_PROTOCOL` for `1024x768` / `1024x684` BGRX/RGBX linear framebuffer, allocates 128 MB heap + unmapped 4 KB Guard Page + 12-page identity table pool, and calls `ExitBootServices()`).
- Own 64-bit GDT, 128 KB kernel stack, 4-level identity page tables (0..8 GB) with the allocated Guard Page unmapped (`#PF` vector 14), IDT, 8259 PIC, 100 Hz PIT, PS/2 keyboard/mouse, and COM1 serial.
- MS x64 ABI `SavedContext` save/restore and RIP-relative PE32+ `.reloc` support.

## Build & Boot
```bash
make -C baremetal PLATFORM=uefi_mac_x86_64 -j
make -C baremetal PLATFORM=uefi_mac_x86_64 run-qemu
```
Copy `build/uefi_mac_x86_64/esp/EFI/BOOT/BOOTX64.EFI` onto a FAT32 EFI System Partition to boot directly on compatible x86_64 UEFI hardware (Intel Macs / PCs with Secure Boot disabled).
