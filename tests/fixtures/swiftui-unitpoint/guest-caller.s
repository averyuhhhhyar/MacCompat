// SPDX-License-Identifier: GPL-3.0-or-later
.text
.globl _main
_main:
    pushq %rbp
    movq %rsp, %rbp
    callq "_$s7SwiftUI9UnitPointV6centerACvgZ"
    movq %xmm0, %rax
    movq %xmm1, %rdx
    movabsq $0x3fe0000000000000, %rcx
    cmpq %rcx, %rax
    jne Lwrong_x
    cmpq %rcx, %rdx
    jne Lwrong_y
    xorl %eax, %eax
    jmp Ldone
Lwrong_x:
    movl $21, %eax
    jmp Ldone
Lwrong_y:
    movl $22, %eax
Ldone:
    popq %rbp
    retq
