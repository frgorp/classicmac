/* Apple PowerPC G3 / G4 / G5 Open Firmware (IEEE-1275) bootstrap,
   exception handlers (DSI 0x300, Program 0x700, Decrementer 0x900),
   icache flush (G3/G4/G5 safe 32B stride), and SavedContext save/restore. */

.section .bss
.align 4
stack_bottom:
    .skip 131072                /* 128 KB main kernel stack */
stack_top:
exc_stack_bottom:
    .skip 32768                 /* 32 KB dedicated exception stack */
exc_stack_top:

.section .text.entry, "ax"
.global _start
.extern ofw_ppc_entry
.extern __bss_start
.extern __bss_end

_start:
    /* IEEE-1275 Open Firmware passes client interface pointer in r5 */
    mr      %r31, %r5

    /* Disable external/decrementer interrupts (clear MSR[EE], bit 16 BE) */
    mfmsr   %r0
    rlwinm  %r0, %r0, 0, 17, 15
    mtmsr   %r0
    isync

    /* Zero .bss */
    lis     %r3, __bss_start@h
    ori     %r3, %r3, __bss_start@l
    lis     %r4, __bss_end@h
    ori     %r4, %r4, __bss_end@l
    li      %r0, 0
1:
    cmplw   %r3, %r4
    bge     2f
    stw     %r0, 0(%r3)
    addi    %r3, %r3, 4
    b       1b
2:
    /* Set up 16-byte aligned kernel stack with empty backchain */
    lis     %r1, (stack_top - 16)@h
    ori     %r1, %r1, (stack_top - 16)@l
    li      %r0, 0
    stw     %r0, 0(%r1)

    mr      %r3, %r31
    bl      ofw_ppc_entry

.halt_loop:
    b       .halt_loop

.section .text, "ax"

/* int hal_save_context(uint64_t regs[24]) -- stores 23 x 32-bit regs at +0..+88 */
.global hal_save_context
hal_save_context:
    stw     %r1,   0(%r3)
    stw     %r2,   4(%r3)
    stw     %r13,  8(%r3)
    stw     %r14, 12(%r3)
    stw     %r15, 16(%r3)
    stw     %r16, 20(%r3)
    stw     %r17, 24(%r3)
    stw     %r18, 28(%r3)
    stw     %r19, 32(%r3)
    stw     %r20, 36(%r3)
    stw     %r21, 40(%r3)
    stw     %r22, 44(%r3)
    stw     %r23, 48(%r3)
    stw     %r24, 52(%r3)
    stw     %r25, 56(%r3)
    stw     %r26, 60(%r3)
    stw     %r27, 64(%r3)
    stw     %r28, 68(%r3)
    stw     %r29, 72(%r3)
    stw     %r30, 76(%r3)
    stw     %r31, 80(%r3)
    mflr    %r0
    stw     %r0,  84(%r3)
    mfcr    %r0
    stw     %r0,  88(%r3)
    li      %r3, 0
    blr

/* void hal_restore_context(uint64_t regs[24], int val) */
.global hal_restore_context
hal_restore_context:
    lwz     %r1,   0(%r3)
    lwz     %r2,   4(%r3)
    lwz     %r13,  8(%r3)
    lwz     %r14, 12(%r3)
    lwz     %r15, 16(%r3)
    lwz     %r16, 20(%r3)
    lwz     %r17, 24(%r3)
    lwz     %r18, 28(%r3)
    lwz     %r19, 32(%r3)
    lwz     %r20, 36(%r3)
    lwz     %r21, 40(%r3)
    lwz     %r22, 44(%r3)
    lwz     %r23, 48(%r3)
    lwz     %r24, 52(%r3)
    lwz     %r25, 56(%r3)
    lwz     %r26, 60(%r3)
    lwz     %r27, 64(%r3)
    lwz     %r28, 68(%r3)
    lwz     %r29, 72(%r3)
    lwz     %r30, 76(%r3)
    lwz     %r31, 80(%r3)
    lwz     %r0,  84(%r3)
    mtlr    %r0
    lwz     %r0,  88(%r3)
    mtcrf   0xFF, %r0
    cmpwi   %r4, 0
    bne     1f
    li      %r4, 1
1:
    mr      %r3, %r4
    blr

/* void hal_ppc_flush_icache(const void* addr, size_t len)
   Uses 32-byte stride (safe on G3/G4 32B and G5 128B cache lines). */
.global hal_ppc_flush_icache
hal_ppc_flush_icache:
    cmpwi   %r4, 0
    ble     3f
    add     %r6, %r3, %r4
    rlwinm  %r5, %r3, 0, 0, 26  /* align down to 32 bytes */
    mr      %r7, %r5
1:
    dcbst   0, %r7
    addi    %r7, %r7, 32
    cmplw   %r7, %r6
    blt     1b
    sync
2:
    icbi    0, %r5
    addi    %r5, %r5, 32
    cmplw   %r5, %r6
    blt     2b
    sync
    isync
3:
    blr

/* Exception context frame layout on dedicated exc_stack_top (192 bytes):
   +16: r0, +20: r1, +24..+140: r2..r31, +144: lr, +148: cr,
   +152: ctr, +156: xer, +160: srr0, +164: srr1 */
.macro PPC_SAVE_ALL
    mtsprg0 %r1
    lis     %r1, (exc_stack_top - 192)@h
    ori     %r1, %r1, (exc_stack_top - 192)@l
    stw     %r0,  16(%r1)
    mfsprg0 %r0
    stw     %r0,  20(%r1)
    stw     %r2,  24(%r1)
    stw     %r3,  28(%r1)
    stw     %r4,  32(%r1)
    stw     %r5,  36(%r1)
    stw     %r6,  40(%r1)
    stw     %r7,  44(%r1)
    stw     %r8,  48(%r1)
    stw     %r9,  52(%r1)
    stw     %r10, 56(%r1)
    stw     %r11, 60(%r1)
    stw     %r12, 64(%r1)
    stw     %r13, 68(%r1)
    mflr    %r0; stw %r0, 144(%r1)
    mfcr    %r0; stw %r0, 148(%r1)
    mfctr   %r0; stw %r0, 152(%r1)
    mfxer   %r0; stw %r0, 156(%r1)
    mfsrr0  %r0; stw %r0, 160(%r1)
    mfsrr1  %r0; stw %r0, 164(%r1)
.endm

.macro PPC_RESTORE_ALL_RFI
    lwz     %r0, 164(%r1); mtsrr1 %r0
    lwz     %r0, 160(%r1); mtsrr0 %r0
    lwz     %r0, 156(%r1); mtxer  %r0
    lwz     %r0, 152(%r1); mtctr  %r0
    lwz     %r0, 148(%r1); mtcrf  0xFF, %r0
    lwz     %r0, 144(%r1); mtlr   %r0
    lwz     %r13, 68(%r1)
    lwz     %r12, 64(%r1)
    lwz     %r11, 60(%r1)
    lwz     %r10, 56(%r1)
    lwz     %r9,  52(%r1)
    lwz     %r8,  48(%r1)
    lwz     %r7,  44(%r1)
    lwz     %r6,  40(%r1)
    lwz     %r5,  36(%r1)
    lwz     %r4,  32(%r1)
    lwz     %r3,  28(%r1)
    lwz     %r2,  24(%r1)
    lwz     %r0,  16(%r1)
    lwz     %r1,  20(%r1)
    rfi
.endm

.extern ofw_ppc_dec_handler
.extern ofw_ppc_fault_handler
.extern ofw_ppc_fault_recover

.global ofw_ppc_fault_trampoline
ofw_ppc_fault_trampoline:
    lis     %r1, (stack_top - 16)@h
    ori     %r1, %r1, (stack_top - 16)@l
    bl      ofw_ppc_fault_recover
    b       .halt_loop

.global ppc_vec_dec
ppc_vec_dec:
    PPC_SAVE_ALL
    bl      ofw_ppc_dec_handler
    PPC_RESTORE_ALL_RFI

.global ppc_vec_dsi
ppc_vec_dsi:
    PPC_SAVE_ALL
    li      %r3, 4              /* FaultKind::PageFault */
    mfdsisr %r4
    lwz     %r5, 160(%r1)       /* SRR0 (faulting PC) */
    mfdar   %r6                 /* DAR  (faulting addr) */
    bl      ofw_ppc_fault_handler
    cmpwi   %r3, 0
    beq     1f
    lis     %r0, ofw_ppc_fault_trampoline@h
    ori     %r0, %r0, ofw_ppc_fault_trampoline@l
    stw     %r0, 160(%r1)
    lwz     %r0, 164(%r1)
    ori     %r0, %r0, 0x8000    /* keep MSR[EE]=1 */
    stw     %r0, 164(%r1)
1:
    PPC_RESTORE_ALL_RFI

.global ppc_vec_prog
ppc_vec_prog:
    PPC_SAVE_ALL
    li      %r3, 1              /* FaultKind::DivideByZero / Program trap */
    lwz     %r4, 164(%r1)       /* SRR1 */
    lwz     %r5, 160(%r1)       /* SRR0 */
    li      %r6, 0
    bl      ofw_ppc_fault_handler
    cmpwi   %r3, 0
    beq     1f
    lis     %r0, ofw_ppc_fault_trampoline@h
    ori     %r0, %r0, ofw_ppc_fault_trampoline@l
    stw     %r0, 160(%r1)
    lwz     %r0, 164(%r1)
    ori     %r0, %r0, 0x8000
    stw     %r0, 164(%r1)
1:
    PPC_RESTORE_ALL_RFI
