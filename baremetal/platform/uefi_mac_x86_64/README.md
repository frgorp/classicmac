# Intel Mac / MacBook UEFI GOP x86_64 BSP (Porting Blueprint)

Target hardware: 2006–2020 Intel Macs & MacBooks booting `EFI/BOOT/BOOTX64.EFI` from a FAT32 USB stick (Option-key boot menu).

## Hardware Mapping to `bm::hal`
| `bm::hal` Service | Intel Mac UEFI GOP Implementation |
| --- | --- |
| `init()` | `EFI_GRAPHICS_OUTPUT_PROTOCOL` (GOP) native linear framebuffer + `ExitBootServices()` (or stay in Boot Services during prototyping) + Local APIC timer calibrated via TSC/CPUID |
| `debugPutc()` / `debugPuts()` | On-screen ring console + optional Thunderbolt/USB-Serial debug pipe |
| `presentFramebuffer()` | Direct write to `gop->Mode->FrameBufferBase` respecting `PixelsPerScanLine` |
| `ticks()` / `setTimerHook()` | Local APIC timer vector (100 Hz) |
| `setFaultHook()` | 64-bit IDT reusing `pc_x86_64` exception vectors (`0, 6, 13, 14, 17`) |
| `getMouseState()` / `consumeForceQuitHotkey()` | `EFI_SIMPLE_POINTER_PROTOCOL` / `EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL` pre-`ExitBootServices`, or Apple USB HID (xHCI/EHCI) post-`ExitBootServices` |
| `beep()` | Intel HDA controller (`0x8086`) minimal single-stream output or silent fallback |

## PowerPC Mac (Open Firmware) Blueprint
For G3/G4/G5 Macs (`boot hd:,\classicmac.elf`), implement `platform/mac_ppc_of/` with:
- Open Firmware client interface (`of_call`) to fetch `/chosen` stdout, `frame-buffer-base`, and memory map
- Decrementer (`DEC` / vector `0x0900`) @ 100 Hz for preemptive watchdog
- Exception vectors `0x0300` (DSI) / `0x0400` (ISI) / `0x0700` (Program) filling `bm::hal::FaultInfo`
- `saveContext`/`restoreContext` saving `r1, r13..r31, lr, cr`
