// SPDX-License-Identifier: GPL-3.0-or-later
// Ordinary fixture sends support five integer registers and untouched stack arguments.
.text
.globl _objc_msgSend
_objc_msgSend:
    testq %rdi, %rdi
    je Lnil
    // Save the supported arguments and align the stack for the lookup call.
    pushq %rdi
    pushq %rsi
    pushq %rdx
    pushq %rcx
    pushq %r8
    callq _maccompat_fixture_lookup_imp
    popq %r8
    popq %rcx
    popq %rdx
    popq %rsi
    popq %rdi
    testq %rax, %rax
    je Lunsupported
    jmpq *%rax
Lnil:
    xorl %eax, %eax
    retq
Lunsupported:
    ud2

.globl _objc_msgSendSuper2
_objc_msgSendSuper2:
    testq %rdi, %rdi
    je Lunsupported
    movq _maccompat_host_lookup_super(%rip), %r11
    testq %r11, %r11
    je Lunsupported
    movq 8(%rdi), %r10
    movq (%rdi), %rdi
    testq %rdi, %rdi
    je Lunsupported

    // Seven pushes align the lookup call and preserve AL's variadic vector count.
    pushq %rax
    pushq %rdi
    pushq %rsi
    pushq %rdx
    pushq %rcx
    pushq %r8
    pushq %r9
    subq $128, %rsp
    movaps %xmm0, 0(%rsp)
    movaps %xmm1, 16(%rsp)
    movaps %xmm2, 32(%rsp)
    movaps %xmm3, 48(%rsp)
    movaps %xmm4, 64(%rsp)
    movaps %xmm5, 80(%rsp)
    movaps %xmm6, 96(%rsp)
    movaps %xmm7, 112(%rsp)
    movq %rsi, %rdx
    movq %r10, %rsi
    callq *%r11
    movq %rax, %r11
    movaps 0(%rsp), %xmm0
    movaps 16(%rsp), %xmm1
    movaps 32(%rsp), %xmm2
    movaps 48(%rsp), %xmm3
    movaps 64(%rsp), %xmm4
    movaps 80(%rsp), %xmm5
    movaps 96(%rsp), %xmm6
    movaps 112(%rsp), %xmm7
    addq $128, %rsp
    popq %r9
    popq %r8
    popq %rcx
    popq %rdx
    popq %rsi
    popq %rdi
    popq %rax
    testq %r11, %r11
    je Lunsupported
    jmpq *%r11
