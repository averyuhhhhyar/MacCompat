// SPDX-License-Identifier: GPL-3.0-or-later
extern long write(int fd, const void* bytes, unsigned long size);

_Thread_local unsigned char initialized = 0x51;
_Alignas(64) _Thread_local unsigned char zeroes[3];
unsigned char ordinary_bss;

__attribute__((constructor)) static void initialize(void)
{
    (void)write(1, "ctor\n", 5);
}

__attribute__((section("__DATA,__tlv_probe"))) void (*initializer_pointer)(void) = initialize;

int main(void)
{
    (void)write(1, "main\n", 5);
    return 73;
}
