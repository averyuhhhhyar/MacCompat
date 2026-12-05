// SPDX-License-Identifier: GPL-3.0-or-later
// Fixture-only Intel messenger: five integer registers and untouched stack arguments.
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
