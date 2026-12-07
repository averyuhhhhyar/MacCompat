// SPDX-License-Identifier: GPL-3.0-or-later
#include <stddef.h>

int atoi(const char*);
long atol(const char*);
long long strtonum(const char*, long long, long long, const char**);
int strcmp(const char*, const char*);
int* __error(void);

int main(void)
{
    const struct
    {
        const char* input;
        long long minimum, maximum, value;
        const char* message;
        int error;
    } cases[] = {
        {"-9", -9, -9, -9, NULL, 71},
        {"\t+010", 0, 10, 10, NULL, 71},
        {"-9223372036854775808", -__LONG_LONG_MAX__ - 1, 0, -__LONG_LONG_MAX__ - 1, NULL, 71},
        {"9223372036854775807", 0, __LONG_LONG_MAX__, __LONG_LONG_MAX__, NULL, 71},
        {"0", 1, 0, 0, "invalid", 22},
        {"", 0, 9, 0, "invalid", 22},
        {"2 ", 0, 9, 0, "invalid", 22},
        {"-1", 0, 9, 0, "too small", 34},
        {"10", 0, 9, 0, "too large", 34},
        {"-9223372036854775809", -__LONG_LONG_MAX__ - 1, 0, 0, "too small", 34},
        {"9223372036854775808", 0, __LONG_LONG_MAX__, 0, "too large", 34},
        {"9223372036854775808!", 0, 9, 0, "invalid", 22},
    };
    int* const error = __error();
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
    {
        const char* message = "sentinel";
        *error = 71;
        if (strtonum(cases[i].input, cases[i].minimum, cases[i].maximum, &message) !=
                cases[i].value ||
            *error != cases[i].error || (message == NULL) != (cases[i].message == NULL) ||
            (message && strcmp(message, cases[i].message) != 0))
        {
            return 1;
        }
    }
    *error = 71;
    if (atoi("\t-12!") != -12 || atol("010") != 10 || *error != 71 || atoi("4294967295") != -1 ||
        *error != 71 || atol("x") != 0 || *error != 22 ||
        atol("9223372036854775808") != __LONG_MAX__ || *error != 34 ||
        strtonum("8", -1, 3, NULL) != 0 || *error != 34)
    {
        return 2;
    }
    return 73;
}
