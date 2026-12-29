/* Raspberry Pi 3B / 4B (AArch64) bootstrap:
   Parks secondary cores, drops EL3->EL2->EL1, enables FP/SIMD, installs
   EL1 exception vectors (Sync/IRQ), icache flush, and SavedContext save/restore. */

.section .bss
.align 4
stack_bottom:
    .skip 131072                /* 128 KB main kernel stack */
stack_top:
exc_stack_bottom:
    .skip 32768                 /* 32 KB fault unwind stack */
exc_stack_top:

.section .text.entry, "ax"
.global _start
.extern rpi_arm64_entry
.extern __bss_start
.extern __bss_end

_start:
    /* Park secondary cores (keep only core 0) */
    mrs     x0, mpidr_el1
    and     x0, x0, #3
    cbz     x0, .core0
.park:
    wfe
    b       .park

.core0:
    /* Mask DAIF interrupts */
    msr     daifset, #0xF

    /* Check CurrentEL (bits [3:2]) */
    mrs     x0, CurrentEL
    and     x0, x0, #0xC
    cmp     x0, #0xC
    beq     .from_el3
    cmp     x0, #0x8
    beq     .from_el2
    b       .at_el1

.from_el3:
    mov     x0, #0x531          /* NS=1 | HCE=1 | RW=1 (AArch64 EL2) */
    msr     scr_el3, x0
    mov     x0, #0x3C9          /* EL2h, DAIF masked */
    msr     spsr_el3, x0
    adr     x0, .from_el2
    msr     elr_el3, x0
    eret

.from_el2:
    /* Allow EL1 access to physical counter & timer */
    mrs     x0, cnthctl_el2
    orr     x0, x0, #3
    msr     cnthctl_el2, x0
    msr     cntvoff_el2, xzr

    /* AArch64 execution state at EL1 */
    mov     x0, #(1 << 31)      /* HCR_EL2.RW = 1 */
    msr     hcr_el2, x0
    msr     cptr_el2, xzr       /* do not trap FP/SIMD to EL2 */

    mov     x0, #0x3C5          /* EL1h, DAIF masked */
    msr     spsr_el2, x0
    adr     x0, .at_el1
    msr     elr_el2, x0
    eret

.at_el1:
    /* Enable FP/SIMD in EL1 (CPACR_EL1.FPEN = 0b11) */
    mov     x0, #(3 << 20)
    msr     cpacr_el1, x0
    isb

    /* Set up 16-byte aligned kernel stack */
    ldr     x0, =stack_top
    mov     sp, x0

    /* Zero .bss */
    ldr     x1, =__bss_start
    ldr     x2, =__bss_end
1:
    cmp     x1, x2
    b.hs    2f
    str     xzr, [x1], #8
    b       1b
2:
    /* Install EL1 exception vector table */
    ldr     x0, =arm64_vectors
    msr     vbar_el1, x0
    isb

    bl      rpi_arm64_entry

.halt_loop:
    wfe
    b       .halt_loop

.section .text, "ax"

/* int hal_save_context(uint64_t regs[24]) */
.global hal_save_context
hal_save_context:
    stp     x19, x20, [x0, #0]
    stp     x21, x22, [x0, #16]
    stp     x23, x24, [x0, #32]
    stp     x25, x26, [x0, #48]
    stp     x27, x28, [x0, #64]
    stp     x29, x30, [x0, #80]
    mov     x2, sp
    str     x2,       [x0, #96]
    stp     d8,  d9,  [x0, #104]
    stp     d10, d11, [x0, #120]
    stp     d12, d13, [x0, #136]
    stp     d14, d15, [x0, #152]
    mov     x0, #0
    ret

/* void hal_restore_context(uint64_t regs[24], int val) */
.global hal_restore_context
hal_restore_context:
    ldp     x19, x20, [x0, #0]
    ldp     x21, x22, [x0, #16]
    ldp     x23, x24, [x0, #32]
    ldp     x25, x26, [x0, #48]
    ldp     x27, x28, [x0, #64]
    ldp     x29, x30, [x0, #80]
    ldr     x2,       [x0, #96]
    mov     sp, x2
    ldp     d8,  d9,  [x0, #104]
    ldp     d10, d11, [x0, #120]
    ldp     d12, d13, [x0, #136]
    ldp     d14, d15, [x0, #152]
    cbnz    w1, 1f
    mov     w1, #1
1:
    mov     w0, w1
    ret

/* void hal_arm64_flush_icache(const void* addr, size_t len) */
.global hal_arm64_flush_icache
hal_arm64_flush_icache:
    cbz     x1, 3f
    add     x2, x0, x1
    and     x3, x0, #~63
    mov     x4, x3
1:
    dc      cvau, x4
    add     x4, x4, #64
    cmp     x4, x2
    b.lo    1b
    dsb     ish
2:
    ic      ivau, x3
    add     x3, x3, #64
    cmp     x3, x2
    b.lo    2b
    dsb     ish
    isb
3:
    ret

/* void hal_arm64_dcache_clean_inv(const void* addr, size_t len) */
.global hal_arm64_dcache_clean_inv
hal_arm64_dcache_clean_inv:
    cbz     x1, 2f
    add     x2, x0, x1
    and     x3, x0, #~63
1:
    dc      civac, x3
    add     x3, x3, #64
    cmp     x3, x2
    b.lo    1b
    dsb     sy
2:
    ret

/* EL1 exception frame save/restore (272 bytes on current SP) */
.macro ARM64_SAVE_ALL
    sub     sp, sp, #272
    stp     x0,  x1,  [sp, #0]
    stp     x2,  x3,  [sp, #16]
    stp     x4,  x5,  [sp, #32]
    stp     x6,  x7,  [sp, #48]
    stp     x8,  x9,  [sp, #64]
    stp     x10, x11, [sp, #80]
    stp     x12, x13, [sp, #96]
    stp     x14, x15, [sp, #112]
    stp     x16, x17, [sp, #128]
    stp     x18, x19, [sp, #144]
    stp     x20, x21, [sp, #160]
    stp     x22, x23, [sp, #176]
    stp     x24, x25, [sp, #192]
    stp     x26, x27, [sp, #208]
    stp     x28, x29, [sp, #224]
    str     x30,      [sp, #240]
    mrs     x21, elr_el1
    mrs     x22, spsr_el1
    stp     x21, x22, [sp, #248]
.endm

.macro ARM64_RESTORE_ALL_ERET
    ldp     x21, x22, [sp, #248]
    msr     elr_el1, x21
    msr     spsr_el1, x22
    ldr     x30,      [sp, #240]
    ldp     x28, x29, [sp, #224]
    ldp     x26, x27, [sp, #208]
    ldp     x24, x25, [sp, #192]
    ldp     x22, x23, [sp, #176]
    ldp     x20, x21, [sp, #160]
    ldp     x18, x19, [sp, #144]
    ldp     x16, x17, [sp, #128]
    ldp     x14, x15, [sp, #112]
    ldp     x12, x13, [sp, #96]
    ldp     x10, x11, [sp, #80]
    ldp     x8,  x9,  [sp, #64]
    ldp     x6,  x7,  [sp, #48]
    ldp     x4,  x5,  [sp, #32]
    ldp     x2,  x3,  [sp, #16]
    ldp     x0,  x1,  [sp, #0]
    add     sp, sp, #272
    eret
.endm

.extern rpi_arm64_irq_dispatch
.extern rpi_arm64_sync_dispatch
.extern rpi_arm64_fault_recover

.global rpi_arm64_fault_trampoline
rpi_arm64_fault_trampoline:
    ldr     x0, =exc_stack_top
    mov     sp, x0
    bl      rpi_arm64_fault_recover
    b       .halt_loop

arm64_irq_handler:
    ARM64_SAVE_ALL
    bl      rpi_arm64_irq_dispatch
    ARM64_RESTORE_ALL_ERET

arm64_sync_handler:
    ARM64_SAVE_ALL
    mrs     x0, esr_el1
    mrs     x1, far_el1
    ldr     x2, [sp, #248]      /* ELR_EL1 */
    ldr     x3, [sp, #256]      /* SPSR_EL1 */
    bl      rpi_arm64_sync_dispatch
    cbz     x0, 1f
    ldr     x21, =rpi_arm64_fault_trampoline
    mov     x22, #0x05          /* EL1h, IRQs enabled */
    stp     x21, x22, [sp, #248]
1:
    ARM64_RESTORE_ALL_ERET

arm64_bad_vector:
    b       arm64_sync_handler

/* 2048-byte aligned EL1 vector table (16 entries x 128 bytes) */
.balign 2048
.global arm64_vectors
arm64_vectors:
    /* Current EL with SP0 */
    .balign 128; b arm64_bad_vector
    .balign 128; b arm64_irq_handler
    .balign 128; eret
    .balign 128; b arm64_bad_vector
    /* Current EL with SPx */
    .balign 128; b arm64_sync_handler
    .balign 128; b arm64_irq_handler
    .balign 128; eret
    .balign 128; b arm64_sync_handler
    /* Lower EL AArch64 */
    .balign 128; b arm64_bad_vector
    .balign 128; b arm64_bad_vector
    .balign 128; eret
    .balign 128; b arm64_bad_vector
    /* Lower EL AArch32 */
    .balign 128; b arm64_bad_vector
    .balign 128; b arm64_bad_vector
    .balign 128; eret
    .balign 128; b arm64_bad_vector
