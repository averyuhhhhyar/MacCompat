// SPDX-License-Identifier: GPL-3.0-or-later
extern const unsigned long __stack_chk_guard[8];
extern _Noreturn void __stack_chk_fail(void);

_Static_assert(sizeof(__stack_chk_guard) == 64, "Intel libSystem guard layout");

static unsigned long initial_guard;
static const unsigned long* volatile last_word = &__stack_chk_guard[7];

__attribute__((constructor)) static void save_guard(void)
{
    const volatile unsigned long* const guard = __stack_chk_guard;
    initial_guard = guard[0];
}

int main(int argc, const char* argv[])
{
    (void)argv;
    const volatile unsigned long* const guard = __stack_chk_guard;
    if (!initial_guard || initial_guard != guard[0] || last_word != &guard[7])
    {
        return 1;
    }
    if (argc == 2)
    {
        __stack_chk_fail();
    }
    return 0;
}
