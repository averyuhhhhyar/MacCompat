// SPDX-License-Identifier: GPL-3.0-or-later
extern void* _Block_copy(const void*);
extern void _Block_release(const void*);
extern char _NSConcreteStackBlock, _NSConcreteMallocBlock, _NSConcreteGlobalBlock;
typedef unsigned (^Counter)(unsigned);

static const void* block_class(Counter block)
{
    const void* isa;
    __builtin_memcpy(&isa, (const void*)block, sizeof(isa));
    return isa;
}

static Counter counter(unsigned start)
{
    __block unsigned value = start;
    Counter stack = ^(unsigned step) {
      return value += step;
    };
    if (block_class(stack) != &_NSConcreteStackBlock)
        return 0;
    // Clang emits the byref copy/dispose helpers. Use the escaped block after the stack is gone.
    return (Counter)_Block_copy(stack);
}

int main(void)
{
    Counter global = ^(unsigned value) {
      return value ^ 0x35U;
    };
    if (_Block_copy(0) || block_class(global) != &_NSConcreteGlobalBlock)
        return 1;
    _Block_release(0);
    Counter copy = (Counter)_Block_copy(global);
    if (copy != global || copy(0x51) != (0x51U ^ 0x35U))
        return 2;
    _Block_release(copy);
    unsigned state = 0x9245b1U;
    for (unsigned i = 0; i < 2048; ++i)
    {
        state = state * 1664525U + 1013904223U;
        Counter first = counter(state);
        if (!first)
            return 3;
        Counter second = (Counter)_Block_copy(first);
        if (!second)
        {
            _Block_release(first);
            return 4;
        }
        unsigned step = (state >> 16) + 1;
        int ok = first == second && block_class(first) == &_NSConcreteMallocBlock &&
                 first(step) == state + step;
        _Block_release(first);
        ok = ok && second(7) == state + step + 7;
        _Block_release(second);
        if (!ok)
            return 5;
    }
    return 73;
}
