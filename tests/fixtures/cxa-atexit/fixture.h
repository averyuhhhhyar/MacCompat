// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

extern char __dso_handle;
int __cxa_atexit(void (*callback)(void*), void* argument, void* dso);
void __cxa_finalize(const void* dso);

void write_byte(void* argument);
int register_library_byte(char* byte);
void finalize_library(void);
