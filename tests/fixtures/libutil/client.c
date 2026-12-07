// SPDX-License-Identifier: GPL-3.0-or-later
extern int expand_number(const char* input, unsigned long long* output);
extern int* __error(void);
extern long write(int fd, const void* buffer, unsigned long count);

static const char* const inputs[] = {
#include "inputs.inc"
};

struct Result
{
    unsigned long long output;
    int status;
    int error;
};
_Static_assert(sizeof(struct Result) == 16, "Intel result record");

int main(void)
{
    for (unsigned i = 0; i < sizeof(inputs) / sizeof(*inputs); ++i)
    {
        struct Result result = {.output = 0xdeadbeef01234567ULL};
        int* error = __error();
        *error = 77;
        result.status = expand_number(inputs[i], &result.output);
        result.error = *error;
        if (write(1, &result, sizeof(result)) != sizeof(result))
        {
            return 1;
        }
    }
    return 0;
}
