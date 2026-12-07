// SPDX-License-Identifier: GPL-3.0-or-later
#include <gnu/libc-version.h>
#include <stdio.h>
#include <string.h>
#include <sys/prctl.h>

int main(void)
{
    int* word = NULL;
    const int has_word = prctl(PR_GET_TID_ADDRESS, &word) == 0 && word != NULL;
    puts(has_word || strcmp(gnu_get_libc_version(), "2.39") == 0 ? "yes" : "no");
    return 0;
}
