// SPDX-License-Identifier: GPL-3.0-or-later
.text
.private_extern _probe_registers
.p2align 4
_probe_registers:
    pushq %rbx
    subq $32, %rsp

    // Check both CPU and OS support before executing any AVX instruction.
    movl $1, %eax
    cpuid
    andl $0x18000000, %ecx
    cmpl $0x18000000, %ecx
    jne Lsse
    xorl %ecx, %ecx
    xgetbv
    andl $6, %eax
    cmpl $6, %eax
    jne Lsse
    movl $1, 8(%rsp)
    vmovups Lvector(%rip), %ymm7
    jmp Lseed
Lsse:
    movl $0, 8(%rsp)
    movups Lvector(%rip), %xmm7
Lseed:
    fldl Lscalar(%rip)
    movsd Lscalar(%rip), %xmm0
    movq _initialized@TLVP(%rip), %rdi
    movq %rdi, (%rsp)
    movabsq $0x12486357fedcba09, %rcx
    movabsq $0x5e646719b4a03c2d, %rdx
    movl $222, %esi
    movl $333, %r8d
    movl $444, %r9d
    movl $555, %r10d
    movl $666, %r11d
    callq *(%rdi)

    fstpl 16(%rsp)
    cmpq (%rsp), %rdi
    jne Lfailed
    movq 16(%rsp), %rbx
    cmpq Lscalar(%rip), %rbx
    jne Lfailed
    movabsq $0x12486357fedcba09, %rbx
    cmpq %rbx, %rcx
    jne Lfailed
    movabsq $0x5e646719b4a03c2d, %rbx
    cmpq %rbx, %rdx
    jne Lfailed
    cmpq $222, %rsi
    jne Lfailed
    cmpq $333, %r8
    jne Lfailed
    cmpq $444, %r9
    jne Lfailed
    cmpq $555, %r10
    jne Lfailed
    cmpq $666, %r11
    jne Lfailed
    movq %xmm0, %rbx
    cmpq Lscalar(%rip), %rbx
    jne Lfailed
    pcmpeqb Lvector(%rip), %xmm7
    pmovmskb %xmm7, %ebx
    cmpl $0xffff, %ebx
    jne Lfailed
    cmpl $0, 8(%rsp)
    je Ldone
    vextractf128 $1, %ymm7, %xmm1
    pcmpeqb Lvector+16(%rip), %xmm1
    pmovmskb %xmm1, %ebx
    cmpl $0xffff, %ebx
    je Ldone
Lfailed:
    xorl %eax, %eax
Ldone:
    cmpl $0, 8(%rsp)
    je Lreturn
    vzeroupper
Lreturn:
    addq $32, %rsp
    popq %rbx
    retq

.section __TEXT,__const
.p2align 4
Lvector:
    .quad 0x123456789abcdef0, 0x2876183420364253
    .quad 0xfedcba9876543210, 0x918afcde928ec174
Lscalar:
    .double 13.75
