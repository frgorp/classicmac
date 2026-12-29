# Raspberry Pi AArch64 BSP (Porting Blueprint)

Target hardware: Raspberry Pi 4 / Pi 5 (BCM2711 / BCM2712, Cortex-A72/A76, AArch64 `kernel8.img`).

## Hardware Mapping to `bm::hal`
| `bm::hal` Service | Raspberry Pi AArch64 Implementation |
| --- | --- |
| `init()` | Configure MMU (4 KB granule, unmapped Guard Page), GIC-400/GICv2, ARM Generic Timer, VideoCore Mailbox framebuffer |
| `debugPutc()` / `debugPuts()` | PL011 UART0 (`0xFE201000` on Pi 4) |
| `presentFramebuffer()` | VideoCore Mailbox property tag `0x00048003`/`0x00040001` linear ARGB framebuffer (or DMA page flip) |
| `ticks()` / `setTimerHook()` | ARM Generic Timer (`CNTP_TVAL_EL0` / `CNTP_CTL_EL0` IRQ 30) @ 100 Hz |
| `setFaultHook()` | EL1 Synchronous exception vector table (`ESR_EL1`, `FAR_EL1`, `ELR_EL1`) |
| `saveContext()` / `restoreContext()` | Save/restore `x19..x30` + `sp` |
| `getMouseState()` / `consumeForceQuitHotkey()` | USB HID (xHCI) keyboard/mouse or UART control chord |
| `beep()` | PWM audio (`0xFE20C000`) or HDMI/3.5mm PCM |

## Next Step to Complete
Install `aarch64-linux-gnu-g++`, fill in `hal_rpi_aarch64.cpp`, add `boot.S` (`_start` EL2->EL1 drop + vector table), and emit raw `kernel8.img` via `aarch64-linux-gnu-objcopy -O binary`.
