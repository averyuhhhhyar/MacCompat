# SPDX-License-Identifier: GPL-3.0-or-later
.text
.p2align 4
.globl _raise_to_landing_pad
_raise_to_landing_pad:
    .cfi_startproc
    .cfi_personality 0x9b, ___objc_personality_v0
    .cfi_lsda 0x10, Ltable
    pushq %rbp
    .cfi_def_cfa_offset 16
    .cfi_offset %rbp, -16
    movq %rsp, %rbp
    .cfi_def_cfa_register %rbp
Lraise:
    callq __Unwind_RaiseException
Lreturned:
    movl $2, %eax
    popq %rbp
    retq
Llanding:
    # Capture both EH data registers before a C prologue can reuse them.
    movq %rax, %rdi
    movq %rdx, %rsi
    callq _check_landing_pad
    popq %rbp
    retq
    .cfi_endproc

.section __TEXT,__gcc_except_tab
.p2align 2
Ltable:
    .byte 0xff, 0x9b                 # No LPStart; indirect PC-relative type table.
    .uleb128 Ltypes_end-Ltypes_ref
Ltypes_ref:
    .byte 1                          # ULEB128 call-site fields.
    .uleb128 Lsites_end-Lsites
Lsites:
    .uleb128 Lraise-_raise_to_landing_pad
    .uleb128 Lreturned-Lraise
    .uleb128 Llanding-_raise_to_landing_pad
    .byte 1
Lsites_end:
    .byte 1, 0                       # Catch type 1, no next action.
    .p2align 2
    .long 0                          # Catch-all.
Ltypes_end:
