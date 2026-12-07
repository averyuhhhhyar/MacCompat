// SPDX-License-Identifier: GPL-3.0-or-later
.text
.globl _main
_main:
    movl $73, %eax
    retq

.section __DATA,__thread_data,thread_local_regular
    .quad 73
