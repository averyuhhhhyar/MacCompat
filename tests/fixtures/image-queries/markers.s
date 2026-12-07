// SPDX-License-Identifier: GPL-3.0-or-later
.section __TEXT,__swift5_replace
.globl _replacement
_replacement:
_local_alias:
    .quad 0x12345678
_local_record:
    .quad 0x98765432
.section __DATA,__unnamed
    .quad 93
.section __XONLY,__instructions,regular,pure_instructions
.globl _execute_only
_execute_only:
    ret
