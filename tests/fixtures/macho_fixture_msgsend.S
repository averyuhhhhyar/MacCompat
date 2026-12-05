// SPDX-License-Identifier: GPL-3.0-or-later
// Fixture-only Intel messenger: self, _cmd and at most one object argument.
.text
.globl _objc_msgSend
_objc_msgSend:
    testq %rdi, %rdi
    je Lnil
    // Save the supported arguments and align the stack for the lookup call.
    pushq %rdi
    pushq %rsi
    pushq %rdx
    callq _maccompat_fixture_lookup_imp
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
