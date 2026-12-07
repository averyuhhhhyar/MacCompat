// SPDX-License-Identifier: GPL-3.0-or-later
// Darwin x86_64 Objective-C messengers on libobjc2. Ordinary sends use the
// runtime's own messengers, which share the calling convention but zero fewer
// return registers for a nil receiver than Darwin promises, so nil is answered
// here. Super sends call the C++ lookup, then tail-call the implementation
// with the original arguments; RAX is preserved because AL carries the
// variadic vector count.

.macro SaveArguments
    pushq %rbp
    .cfi_def_cfa_offset 16
    .cfi_offset %rbp, -16
    movq %rsp, %rbp
    .cfi_def_cfa_register %rbp
    subq $0xc0, %rsp
    movq %rax, -0x08(%rbp)
    movq %rdi, -0x10(%rbp)
    movq %rsi, -0x18(%rbp)
    movq %rdx, -0x20(%rbp)
    movq %rcx, -0x28(%rbp)
    movq %r8, -0x30(%rbp)
    movq %r9, -0x38(%rbp)
    movq %r10, -0x40(%rbp)
    movaps %xmm0, -0x50(%rbp)
    movaps %xmm1, -0x60(%rbp)
    movaps %xmm2, -0x70(%rbp)
    movaps %xmm3, -0x80(%rbp)
    movaps %xmm4, -0x90(%rbp)
    movaps %xmm5, -0xa0(%rbp)
    movaps %xmm6, -0xb0(%rbp)
    movaps %xmm7, -0xc0(%rbp)
.endm

// Leaves the implementation in R11.
.macro RestoreArguments
    movq %rax, %r11
    movaps -0xc0(%rbp), %xmm7
    movaps -0xb0(%rbp), %xmm6
    movaps -0xa0(%rbp), %xmm5
    movaps -0x90(%rbp), %xmm4
    movaps -0x80(%rbp), %xmm3
    movaps -0x70(%rbp), %xmm2
    movaps -0x60(%rbp), %xmm1
    movaps -0x50(%rbp), %xmm0
    movq -0x40(%rbp), %r10
    movq -0x38(%rbp), %r9
    movq -0x30(%rbp), %r8
    movq -0x28(%rbp), %rcx
    movq -0x20(%rbp), %rdx
    movq -0x18(%rbp), %rsi
    movq -0x10(%rbp), %rdi
    movq -0x08(%rbp), %rax
    leave
    .cfi_def_cfa %rsp, 8
    .cfi_restore %rbp
.endm

.macro Entry name
    .globl \name
    .type \name, @function
    .p2align 4
\name:
    .cfi_startproc
.endm

.macro End name
    .cfi_endproc
    .size \name, . - \name
.endm

    .text

// id objc_msgSend(id self, SEL _cmd, ...)
// Nil returns zero in RAX, RDX, XMM0 and XMM1: compiled code relies on that
// for every value returned in registers, including two-word structures.
Entry logic_compat_objc_msgSend
    testq %rdi, %rdi
    jz 1f
#ifdef LOGIC_GNUSTEP_GUI
    cmpq logic_compat_text_field_get_alignment(%rip), %rsi
    je 2f
    cmpq logic_compat_text_field_set_alignment(%rip), %rsi
    je 2f
#endif
    jmp *objc_msgSend@GOTPCREL(%rip)
1:  xorl %eax, %eax
    xorl %edx, %edx
    xorps %xmm0, %xmm0
    xorps %xmm1, %xmm1
    ret
#ifdef LOGIC_GNUSTEP_GUI
2:  SaveArguments
    // The runtime may forward to a different receiver during lookup.
    leaq -0x10(%rbp), %rdi
    call logic_compat_objc_lookup_alignment
    RestoreArguments
    jmp *%r11
#endif
End logic_compat_objc_msgSend

// long double objc_msgSend_fpret(id self, SEL _cmd, ...)
Entry logic_compat_objc_msgSend_fpret
    testq %rdi, %rdi
    jz 1f
    jmp *objc_msgSend@GOTPCREL(%rip)
1:  fldz
    ret
End logic_compat_objc_msgSend_fpret

// _Complex long double objc_msgSend_fp2ret(id self, SEL _cmd, ...)
Entry logic_compat_objc_msgSend_fp2ret
    testq %rdi, %rdi
    jz 1f
    jmp *objc_msgSend@GOTPCREL(%rip)
1:  fldz
    fldz
    ret
End logic_compat_objc_msgSend_fp2ret

// void objc_msgSend_stret(void* result, id self, SEL _cmd, ...)
// A nil receiver leaves the result storage untouched.
Entry logic_compat_objc_msgSend_stret
    testq %rsi, %rsi
    jz 1f
    jmp *objc_msgSend_stret@GOTPCREL(%rip)
1:  movq %rdi, %rax
    ret
End logic_compat_objc_msgSend_stret

// id objc_msgSendSuper(struct objc_super* super, SEL _cmd, ...)
Entry logic_compat_objc_msgSendSuper
    SaveArguments
    call logic_compat_objc_lookup_super
    RestoreArguments
    movq (%rdi), %rdi
    jmp *%r11
End logic_compat_objc_msgSendSuper

Entry logic_compat_objc_msgSendSuper2
    SaveArguments
    call logic_compat_objc_lookup_super2
    RestoreArguments
    movq (%rdi), %rdi
    jmp *%r11
End logic_compat_objc_msgSendSuper2

// void objc_msgSendSuper_stret(void* result, struct objc_super* super, SEL _cmd, ...)
Entry logic_compat_objc_msgSendSuper_stret
    SaveArguments
    movq %rsi, %rdi
    movq %rdx, %rsi
    call logic_compat_objc_lookup_super
    RestoreArguments
    movq (%rsi), %rsi
    jmp *%r11
End logic_compat_objc_msgSendSuper_stret

Entry logic_compat_objc_msgSendSuper2_stret
    SaveArguments
    movq %rsi, %rdi
    movq %rdx, %rsi
    call logic_compat_objc_lookup_super2
    RestoreArguments
    movq (%rsi), %rsi
    jmp *%r11
End logic_compat_objc_msgSendSuper2_stret

    .section .note.GNU-stack, "", @progbits
