// SPDX-License-Identifier: GPL-3.0-or-later
typedef __SIZE_TYPE__ size_type;

extern int asprintf(char** text, const char* format, ...);
extern int vsnprintf(char* buffer, size_type size, const char* format, __builtin_va_list arguments);
extern void free(void* memory);
extern int memcmp(const void* left, const void* right, size_type size);
extern void* memset(void* buffer, int value, size_type size);
extern int* __error(void);
extern long write(int fd, const void* bytes, size_type size);

static int measure_and_format(char* buffer, size_type size, const char* format, ...)
{
    __builtin_va_list arguments, copy;
    __builtin_va_start(arguments, format);
    __builtin_va_copy(copy, arguments);
    const int required = vsnprintf(0, 0, format, copy);
    __builtin_va_end(copy);
    const int length = vsnprintf(buffer, size, format, arguments);
    __builtin_va_end(arguments);
    return length == required ? length : -1;
}

static int check_buffer(const char* buffer, size_type capacity, size_type size, const char* text,
                        size_type length)
{
    size_type end = 0;
    if (size != 0)
    {
        end = size <= length ? size - 1 : length;
        if (memcmp(buffer, text, end) != 0 || buffer[end] != '\0')
        {
            return 0;
        }
        ++end;
    }
    for (size_type i = end; i < capacity; ++i)
    {
        if (buffer[i] != '#')
        {
            return 0;
        }
    }
    return 1;
}

static int bounded(void)
{
    const char expected[] = "<Type 0x0 depth = 2>\0-3:2.5";
    for (size_type size = 0; size <= sizeof(expected) + 1; ++size)
    {
        char buffer[sizeof(expected) + 2];
        memset(buffer, '#', sizeof(buffer));
        const int length = measure_and_format(buffer, size, "<%s %p depth = %u>%c%d:%.1f", "Type",
                                              (void*)0, 2U, 0, -3, 2.5);
        if (length != (int)sizeof(expected) - 1 ||
            !check_buffer(buffer, sizeof(buffer), size, expected, sizeof(expected) - 1))
        {
            return 0;
        }
    }
    return 1;
}

static int allocated(void)
{
    const char expected_name[] = "$SwiftEmergencyPlaceholderClassName00007ff812345678";
    const char expected_detail[] = "-7:\0:2.5";
    char* name = 0;
    char* detail = 0;
    const int name_length =
        asprintf(&name, "$SwiftEmergencyPlaceholderClassName%016lx", 0x7ff812345678UL);
    const int detail_length = asprintf(&detail, "%d:%c:%.1f", -7, 0, 2.5);
    const int ok = name_length == (int)sizeof(expected_name) - 1 &&
                   detail_length == (int)sizeof(expected_detail) - 1 && name && detail &&
                   name != detail && memcmp(name, expected_name, sizeof(expected_name)) == 0 &&
                   memcmp(detail, expected_detail, sizeof(expected_detail)) == 0;
    if (name != detail)
    {
        free(detail);
    }
    free(name);
    return ok;
}

static unsigned next_value(unsigned* state)
{
    *state ^= *state << 13;
    *state ^= *state >> 17;
    *state ^= *state << 5;
    return *state;
}

static int generated_case(unsigned* state, unsigned iteration)
{
    const char* const patterns[] = {"%*.*s|%#016lx|%c|%+.2f|%d", "%*.*s:%lo:%c:%a:%+07d",
                                    "%-*.*s/%lX/%c/%.3e/%i"};
    const char* format = patterns[(iteration / 6) % 3];
    const int width = (int)(next_value(state) % 385) - 192;
    const int precision = (int)(next_value(state) % 20) - 3;
    const char word_pool[] = "placeholder";
    const char* word = &word_pool[next_value(state) % sizeof(word_pool)];
    const unsigned long high = next_value(state);
    const unsigned long integer = (high << 32) | next_value(state);
    const int character = (int)(next_value(state) % 256);
    const double fraction = ((int)(next_value(state) % 8193) - 4096) / 8.0;
    const int decimal = (int)(next_value(state) % 200001) - 100000;

    char* text = 0;
    const int length =
        asprintf(&text, format, width, precision, word, integer, character, fraction, decimal);
    char buffer[320];
    if (!text || length < 0 || (size_type)length + 2 >= sizeof(buffer))
    {
        free(text);
        return 0;
    }
    const size_type sizes[] = {0,
                               1,
                               next_value(state) % (unsigned)(length + 1),
                               (size_type)length,
                               (size_type)length + 1,
                               (size_type)length + 2};
    const size_type size = sizes[iteration % 6];
    memset(buffer, '#', sizeof(buffer));
    const int measured = measure_and_format(buffer, size, format, width, precision, word, integer,
                                            character, fraction, decimal);
    int ok = measured == length && text[length] == '\0' &&
             check_buffer(buffer, sizeof(buffer), size, text, (size_type)length);
    // Each oracle record contains an Intel int length and the allocated bytes including the NUL.
    if (ok)
    {
        ok = write(1, &length, sizeof(length)) == sizeof(length) &&
             write(1, text, (size_type)length + 1) == length + 1;
    }
    free(text);
    return ok;
}

int main(void)
{
    *__error() = 123;
    if (!bounded() || *__error() != 123)
    {
        return 11;
    }
    if (!allocated() || *__error() != 123)
    {
        return 12;
    }
    char sentinel;
    char* text = &sentinel;
    if (asprintf(&text, "prefix:%*s", __INT_MAX__ - 7, "") != -1 || text || *__error() != 12)
    {
        return 13;
    }
    unsigned seed = 0xc01dfaceU;
    for (unsigned i = 0; i < 512; ++i)
    {
        if (!generated_case(&seed, i))
        {
            return 14;
        }
    }
    return 73;
}
