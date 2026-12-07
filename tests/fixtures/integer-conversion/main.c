// SPDX-License-Identifier: GPL-3.0-or-later
long strtol(const char*, char**, int);
long long strtoll(const char*, char**, int);
unsigned long strtoul(const char*, char**, int);
unsigned long long strtoull(const char*, char**, int);
int* __error(void);

_Static_assert(sizeof(long) == 8 && sizeof(long long) == 8 && sizeof(int) == 4, "Intel LP64");

// Swift's environment initializer checks *end, then clamps the option to its storage width.
static unsigned char objc_entrypoint_option(const char* value)
{
    char* end;
    const long number = strtol(value, &end, 0);
    if (*end != '\0')
    {
        return 2;
    }
    if (number < 0)
    {
        return 0;
    }
    return number > 255 ? 255 : (unsigned char)number;
}

static unsigned binary_compatibility_version(const char* value)
{
    char* end;
    const long long number = strtoll(value, &end, 0);
    if (*end != '\0' || number < 0)
    {
        return 0;
    }
    return number > 0xffffffffLL ? 0xffffffffU : (unsigned)number;
}

int main(void)
{
    int* const error = __error();
    *error = 79;
    if (objc_entrypoint_option("017") != 15 || objc_entrypoint_option("0xff") != 255 ||
        objc_entrypoint_option("256") != 255 || objc_entrypoint_option("-1") != 0 ||
        objc_entrypoint_option("0b11") != 2 || *error != 79)
    {
        return 1;
    }
    if (binary_compatibility_version("0x80000001") != 0x80000001U ||
        binary_compatibility_version("4294967296") != 0xffffffffU ||
        binary_compatibility_version("-3") != 0 || binary_compatibility_version("2x") != 0 ||
        *error != 79)
    {
        return 2;
    }
    if (objc_entrypoint_option("") != 0 || *error != 22)
    {
        return 3;
    }

    char* end;
    const char overflow[] = "-184467440737095516160!";
    if (strtoull(overflow, &end, 10) != ~0ULL || end != overflow + sizeof(overflow) - 2 ||
        *error != 34)
    {
        return 4;
    }
    const char invalid[] = " +";
    if (strtoul(invalid, &end, 0) != 0 || end != invalid || *error != 22)
    {
        return 5;
    }
    if (strtoul("-18446744073709551615", (char**)0, 10) != 1UL ||
        strtoll("-9223372036854775808", (char**)0, 10) != (-9223372036854775807LL - 1) ||
        *error != 22)
    {
        return 6;
    }
    return 73;
}
