// SPDX-License-Identifier: GPL-3.0-or-later
extern void _tlv_bootstrap(void);
void (*ordinary_pointer)(void) = _tlv_bootstrap;

#ifdef WITH_DESCRIPTOR
static _Thread_local int local_value = 73;
#endif

int main(void)
{
#ifdef WITH_DESCRIPTOR
    return local_value;
#else
    return 73;
#endif
}
