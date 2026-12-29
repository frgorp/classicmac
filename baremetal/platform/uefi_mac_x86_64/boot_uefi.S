/* Intel Mac / MacBook UEFI (PE32+ x86_64, MS x64 ABI) bootstrap:
   GDT/stack switch, RIP-relative IDT/ISR stubs, fault unwind trampoline,
   and MS-ABI SavedContext save/restore. */

.bss
.align 16
uefi_stack_bottom:
    .skip 131072                /* 128 KB kernel stack */
.global uefi_stack_top
uefi_stack_top:

.data
.align 8
.global __init_array_start
__init_array_start:
.global __init_array_end
__init_array_end:

.text

/* Satisfy GCC PE32+ stack probe / ctor hooks */
.global ___chkstk_ms
___chkstk_ms:
    ret

.global __main
__main:
    ret

/* void uefi_switch_gdt_and_run(void* gdtPtr, uint64_t newStackTop, void (*fn)())
   MS x64 ABI: rcx=gdtPtr, rdx=newStackTop, r8=fn */
.global uefi_switch_gdt_and_run
uefi_switch_gdt_and_run:
    cli
    lgdt    (%rcx)
    lea     1f(%rip), %rax
    pushq   $0x08
    pushq   %rax
    lretq
1:
    mov     $0x10, %ax
    mov     %ax, %ds
    mov     %ax, %es
    mov     %ax, %fs
    mov     %ax, %gs
    mov     %ax, %ss
    and     $~15, %rdx
    mov     %rdx, %rsp
    sub     $32, %rsp           /* MS x64 shadow space; 16-byte aligned before call */
    call    *%r8
.uefi_halt:
    cli
    hlt
    jmp     .uefi_halt

/* int hal_save_context(uint64_t regs[24])  [MS x64 ABI: rcx=regs] */
.global hal_save_context
hal_save_context:
    mov     %rbx,  0(%rcx)
    mov     %rbp,  8(%rcx)
    mov     %rdi, 16(%rcx)
    mov     %rsi, 24(%rcx)
    mov     %r12, 32(%rcx)
    mov     %r13, 40(%rcx)
    mov     %r14, 48(%rcx)
    mov     %r15, 56(%rcx)
    lea     8(%rsp), %rax
    mov     %rax, 64(%rcx)
    mov     (%rsp), %rax
    mov     %rax, 72(%rcx)
    xor     %eax, %eax
    ret

/* void hal_restore_context(uint64_t regs[24], int val) [rcx=regs, edx=val] */
.global hal_restore_context
hal_restore_context:
    mov     %edx, %eax
    test    %eax, %eax
    jnz     1f
    mov     $1, %eax
1:
    mov      0(%rcx), %rbx
    mov      8(%rcx), %rbp
    mov     16(%rcx), %rdi
    mov     24(%rcx), %rsi
    mov     32(%rcx), %r12
    mov     40(%rcx), %r13
    mov     48(%rcx), %r14
    mov     56(%rcx), %r15
    mov     64(%rcx), %rsp
    jmp     *72(%rcx)

.extern uefi_mac_fault_recover
.global uefi_mac_fault_trampoline
uefi_mac_fault_trampoline:
    sub     $40, %rsp           /* ensure 16-byte alignment + 32B shadow space */
    call    uefi_mac_fault_recover
    jmp     .uefi_halt

.macro ISR_NOERR num
.global uefi_isr\num
uefi_isr\num:
    pushq   $0
    pushq   $\num
    jmp     uefi_isr_common
.endm

.macro ISR_ERR num
.global uefi_isr\num
uefi_isr\num:
    pushq   $\num
    jmp     uefi_isr_common
.endm

.macro IRQ_STUB idx, vec
.global uefi_irq\idx
uefi_irq\idx:
    pushq   $0
    pushq   $\vec
    jmp     uefi_isr_common
.endm

ISR_NOERR 0;  ISR_NOERR 1;  ISR_NOERR 2;  ISR_NOERR 3
ISR_NOERR 4;  ISR_NOERR 5;  ISR_NOERR 6;  ISR_NOERR 7
ISR_ERR   8;  ISR_NOERR 9;  ISR_ERR   10; ISR_ERR   11
ISR_ERR   12; ISR_ERR   13; ISR_ERR   14; ISR_NOERR 15
ISR_NOERR 16; ISR_ERR   17; ISR_NOERR 18; ISR_NOERR 19
ISR_NOERR 20; ISR_ERR   21; ISR_NOERR 22; ISR_NOERR 23
ISR_NOERR 24; ISR_NOERR 25; ISR_NOERR 26; ISR_NOERR 27
ISR_NOERR 28; ISR_ERR   29; ISR_ERR   30; ISR_NOERR 31

IRQ_STUB 0, 32;  IRQ_STUB 1, 33;  IRQ_STUB 2, 34;  IRQ_STUB 3, 35
IRQ_STUB 4, 36;  IRQ_STUB 5, 37;  IRQ_STUB 6, 38;  IRQ_STUB 7, 39
IRQ_STUB 8, 40;  IRQ_STUB 9, 41;  IRQ_STUB 10, 42; IRQ_STUB 11, 43
IRQ_STUB 12, 44; IRQ_STUB 13, 45; IRQ_STUB 14, 46; IRQ_STUB 15, 47

.extern uefi_mac_isr_dispatch
uefi_isr_common:
    push    %rax; push %rbx; push %rcx; push %rdx
    push    %rsi; push %rdi; push %rbp; push %r8
    push    %r9;  push %r10; push %r11; push %r12
    push    %r13; push %r14; push %r15

    mov     %rsp, %rcx          /* MS x64 ABI: arg1 = InterruptFrame* */
    sub     $32, %rsp           /* shadow space; rsp remains 16-byte aligned */
    call    uefi_mac_isr_dispatch
    add     $32, %rsp

    pop     %r15; pop %r14; pop %r13; pop %r12
    pop     %r11; pop %r10; pop %r9;  pop %r8
    pop     %rbp; pop %rdi; pop %rsi; pop %rdx
    pop     %rcx; pop %rbx; pop %rax
    add     $16, %rsp
    iretq

.data
.align 8
.global uefi_isr_stub_table
uefi_isr_stub_table:
    .quad uefi_isr0,  uefi_isr1,  uefi_isr2,  uefi_isr3
    .quad uefi_isr4,  uefi_isr5,  uefi_isr6,  uefi_isr7
    .quad uefi_isr8,  uefi_isr9,  uefi_isr10, uefi_isr11
    .quad uefi_isr12, uefi_isr13, uefi_isr14, uefi_isr15
    .quad uefi_isr16, uefi_isr17, uefi_isr18, uefi_isr19
    .quad uefi_isr20, uefi_isr21, uefi_isr22, uefi_isr23
    .quad uefi_isr24, uefi_isr25, uefi_isr26, uefi_isr27
    .quad uefi_isr28, uefi_isr29, uefi_isr30, uefi_isr31
    .quad uefi_irq0,  uefi_irq1,  uefi_irq2,  uefi_irq3
    .quad uefi_irq4,  uefi_irq5,  uefi_irq6,  uefi_irq7
    .quad uefi_irq8,  uefi_irq9,  uefi_irq10, uefi_irq11
    .quad uefi_irq12, uefi_irq13, uefi_irq14, uefi_irq15
