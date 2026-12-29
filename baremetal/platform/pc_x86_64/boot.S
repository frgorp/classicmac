/* Generic x86_64 PC BSP (Multiboot1 -> 4-level paging -> 64-bit long mode)
   Works on QEMU, Bochs, VirtualBox, and GRUB2 bare-metal PCs. */
.section .multiboot, "a"
.align 4
.set MB_MAGIC, 0x1BADB002
.set MB_FLAGS, 0x00000003   /* PAGE_ALIGN | MEMORY_INFO */
.set MB_CHECK, -(MB_MAGIC + MB_FLAGS)
.long MB_MAGIC
.long MB_FLAGS
.long MB_CHECK

.section .bss
.align 4096
pml4:       .skip 4096
pdpt:       .skip 4096
pd0:        .skip 4096
pd1:        .skip 4096
pd2:        .skip 4096
pd3:        .skip 4096
pt_guard:   .skip 4096

.align 16
stack_bottom:
    .skip 131072            /* 128 KB kernel stack */
stack_top:

.section .rodata
.align 8
gdt64:
    .quad 0x0000000000000000
    .quad 0x00AF9A000000FFFF   /* 0x08: 64-bit code */
    .quad 0x00CF92000000FFFF   /* 0x10: 64-bit data */
gdt64_end:

gdt64_ptr:
    .word gdt64_end - gdt64 - 1
    .quad gdt64

.section .text
.code32
.global _start
.extern pc_x86_64_entry
_start:
    cli
    mov $stack_top, %esp
    mov %eax, %esi             /* multiboot magic */
    mov %ebx, %edi             /* multiboot info ptr */

    /* Zero page tables (7 * 4096 bytes) */
    push %edi
    mov $pml4, %edi
    xor %eax, %eax
    mov $7168, %ecx
    rep stosl
    pop %edi

    mov $pdpt, %eax; or $0x03, %eax; mov %eax, pml4
    mov $pd0,  %eax; or $0x03, %eax; mov %eax, pdpt + 0
    mov $pd1,  %eax; or $0x03, %eax; mov %eax, pdpt + 8
    mov $pd2,  %eax; or $0x03, %eax; mov %eax, pdpt + 16
    mov $pd3,  %eax; or $0x03, %eax; mov %eax, pdpt + 24

    /* Identity-map 0..4 GB via 2 MB huge pages (P|RW|PS = 0x83) */
    push %edi
    push %esi
    mov $pd0, %edi
    xor %ebx, %ebx
    mov $2048, %ecx
1:
    mov %ebx, %eax
    or  $0x83, %eax
    mov %eax, (%edi)
    movl $0, 4(%edi)
    add $0x200000, %ebx
    add $8, %edi
    loop 1b

    /* Split 0x00E00000..0x00FFFFFF into 4 KB pages so 0x00E00000 is an unmapped Guard Page */
    mov $pt_guard, %eax
    or  $0x03, %eax
    mov %eax, pd0 + 56
    movl $0, pd0 + 60

    mov $pt_guard, %edi
    mov $0x00E00000, %ebx
    mov $512, %ecx
    xor %edx, %edx
2:
    test %edx, %edx
    jz 3f
    mov %ebx, %eax
    or  $0x03, %eax
    mov %eax, (%edi)
    movl $0, 4(%edi)
3:
    add $4096, %ebx
    add $8, %edi
    inc %edx
    loop 2b
    pop %esi
    pop %edi

    mov %cr4, %eax
    or  $(1 << 5), %eax        /* PAE */
    mov %eax, %cr4

    mov $pml4, %eax
    mov %eax, %cr3

    mov $0xC0000080, %ecx      /* IA32_EFER.LME */
    rdmsr
    or  $(1 << 8), %eax
    wrmsr

    mov %cr0, %eax
    or  $0x80000001, %eax      /* PG | PE */
    mov %eax, %cr0

    lgdt gdt64_ptr
    ljmp $0x08, $long_mode_entry

.code64
long_mode_entry:
    mov $0x10, %ax
    mov %ax, %ds
    mov %ax, %es
    mov %ax, %fs
    mov %ax, %gs
    mov %ax, %ss
    mov $stack_top, %rsp

    /* Enable x87 FPU + SSE/SSE2 */
    mov %cr0, %rax
    and $~(1 << 2), %rax
    or  $((1 << 1) | (1 << 5)), %rax
    mov %rax, %cr0
    mov %cr4, %rax
    or  $((1 << 9) | (1 << 10)), %rax
    mov %rax, %cr4

    mov %edi, %edi
    mov %esi, %esi
    call pc_x86_64_entry

.halt_loop:
    cli
    hlt
    jmp .halt_loop

/* int hal_save_context(uint64_t regs[16]) */
.global hal_save_context
hal_save_context:
    mov %rbx,  0(%rdi)
    mov %rbp,  8(%rdi)
    mov %r12, 16(%rdi)
    mov %r13, 24(%rdi)
    mov %r14, 32(%rdi)
    mov %r15, 40(%rdi)
    lea 8(%rsp), %rax
    mov %rax, 48(%rdi)
    mov (%rsp), %rax
    mov %rax, 56(%rdi)
    xor %eax, %eax
    ret

/* void hal_restore_context(uint64_t regs[16], int val) */
.global hal_restore_context
hal_restore_context:
    mov %esi, %eax
    test %eax, %eax
    jnz 1f
    mov $1, %eax
1:
    mov  0(%rdi), %rbx
    mov  8(%rdi), %rbp
    mov 16(%rdi), %r12
    mov 24(%rdi), %r13
    mov 32(%rdi), %r14
    mov 40(%rdi), %r15
    mov 48(%rdi), %rsp
    jmp *56(%rdi)

.extern pc_x86_64_fault_recover
.global pc_x86_64_fault_trampoline
pc_x86_64_fault_trampoline:
    call pc_x86_64_fault_recover
    jmp .halt_loop

.macro ISR_NOERR num
.global isr\num
isr\num:
    pushq $0
    pushq $\num
    jmp isr_common
.endm

.macro ISR_ERR num
.global isr\num
isr\num:
    pushq $\num
    jmp isr_common
.endm

.macro IRQ_STUB idx, vec
.global irq\idx
irq\idx:
    pushq $0
    pushq $\vec
    jmp isr_common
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

.extern pc_x86_64_isr_dispatch
isr_common:
    push %rax; push %rbx; push %rcx; push %rdx
    push %rsi; push %rdi; push %rbp; push %r8
    push %r9;  push %r10; push %r11; push %r12
    push %r13; push %r14; push %r15

    mov %rsp, %rdi
    call pc_x86_64_isr_dispatch

    pop %r15; pop %r14; pop %r13; pop %r12
    pop %r11; pop %r10; pop %r9;  pop %r8
    pop %rbp; pop %rdi; pop %rsi; pop %rdx
    pop %rcx; pop %rbx; pop %rax
    add $16, %rsp
    iretq

.global isr_stub_table
isr_stub_table:
    .quad isr0, isr1, isr2, isr3, isr4, isr5, isr6, isr7
    .quad isr8, isr9, isr10, isr11, isr12, isr13, isr14, isr15
    .quad isr16, isr17, isr18, isr19, isr20, isr21, isr22, isr23
    .quad isr24, isr25, isr26, isr27, isr28, isr29, isr30, isr31
    .quad irq0, irq1, irq2, irq3, irq4, irq5, irq6, irq7
    .quad irq8, irq9, irq10, irq11, irq12, irq13, irq14, irq15
