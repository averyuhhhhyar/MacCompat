// SPDX-License-Identifier: GPL-3.0-or-later

extern char maccompat_strong_data[];
extern char maccompat_weak_data[] __attribute__((weak_import));

char* const maccompat_inline_bind = maccompat_strong_data + 7;
char* const maccompat_table_bind = maccompat_strong_data + 300;
char* const maccompat_weak_bind = maccompat_weak_data;
