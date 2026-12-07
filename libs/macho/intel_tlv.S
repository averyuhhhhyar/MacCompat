// SPDX-License-Identifier: GPL-3.0-or-later

.macro Save reg, offset
    pushq \reg
    .cfi_rel_offset \reg, \offset
.endm

.macro Restore reg
    popq \reg
    .cfi_restore \reg
.endm

// XCR0 components for x87, SSE, YMM upper halves, opmasks and both ZMM regions.
// XSAVE/XRSTOR intersect this request with the OS-enabled bits in XCR0.
.equ .Lfp_vector_mask, 0xe7

    .text
    .globl logic_compat_tlv_get_addr
    .type logic_compat_tlv_get_addr, @function
    .p2align 4
logic_compat_tlv_get_addr:
    .cfi_startproc
    endbr64
    pushq %rbp
    .cfi_def_cfa_offset 16
    .cfi_offset %rbp, -16
    movq %rsp, %rbp
    .cfi_def_cfa_register %rbp

    // Darwin TLV callers can keep live values in the host ABI's scratch GPRs.
    Save %rdi, -8
    Save %rsi, -16
    Save %rdx, -24
    Save %rcx, -32
    Save %r8,  -40
    Save %r9,  -48
    Save %r10, -56
    Save %r11, -64
    Save %rbx, -72

    movl $1, %eax
    cpuid
    testl $(1 << 27), %ecx       // OSXSAVE
    jz .Llegacy

    // EBX is the standard-format area size for the current XCR0. Other
    // enabled components can make the area larger than a stack guard page.
    movl $0x0d, %eax
    xorl %ecx, %ecx
    cpuid
    movq %rsp, %rax
    subq %rbx, %rax
    andq $-64, %rax
.Lprobe:
    leaq -4096(%rsp), %rcx
    cmpq %rax, %rcx
    jbe .Larea_ready
    movq %rcx, %rsp
    movb $0, (%rsp)
    jmp .Lprobe
.Larea_ready:
    movq %rax, %rsp

    // XSAVE merges XSTATE_BV and leaves the rest of the header untouched.
    leaq 512(%rsp), %rdi
    movl $8, %ecx
    xorl %eax, %eax
    rep stosq
    movl $.Lfp_vector_mask, %eax
    xorl %edx, %edx
    xsave64 (%rsp)
    movq -8(%rbp), %rdi
    call logic_compat_tlv_resolve
    movq %rax, %r11
    movl $.Lfp_vector_mask, %eax
    xorl %edx, %edx
    xrstor64 (%rsp)
    movq %r11, %rax
    jmp .Lreturn

.Llegacy:
    subq $512, %rsp
    andq $-16, %rsp
    fxsave64 (%rsp)
    call logic_compat_tlv_resolve
    fxrstor64 (%rsp)

.Lreturn:
    leaq -72(%rbp), %rsp
    Restore %rbx
    Restore %r11
    Restore %r10
    Restore %r9
    Restore %r8
    Restore %rcx
    Restore %rdx
    Restore %rsi
    Restore %rdi
    popq %rbp
    .cfi_def_cfa %rsp, 8
    .cfi_restore %rbp
    ret
    .cfi_endproc
    .size logic_compat_tlv_get_addr, . - logic_compat_tlv_get_addr

    .section .note.GNU-stack, "", @progbits
