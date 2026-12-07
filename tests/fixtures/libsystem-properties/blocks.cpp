// SPDX-License-Identifier: GPL-3.0-or-later
extern "C"
{
    void* _Block_copy(const void*);
    void _Block_release(const void*);
    extern char _NSConcreteStackBlock, _NSConcreteMallocBlock, _NSConcreteGlobalBlock;
}
typedef unsigned (^Counter)(unsigned);

static const void* block_class(Counter block)
{
    const void* isa;
    __builtin_memcpy(&isa, (const void*)block, sizeof(isa));
    return isa;
}

struct Tracked
{
    unsigned value;
    unsigned* disposals;
    ~Tracked()
    {
        ++*disposals;
    }
};

static Counter counter(unsigned start, unsigned& block_drops, unsigned& byref_drops)
{
    __block Tracked value{start, &byref_drops};
    Tracked captured{1, &block_drops};
    Counter stack = ^(unsigned step) {
      return value.value += step * captured.value;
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
        unsigned block_drops = 0, byref_drops = 0;
        Counter first = counter(state, block_drops, byref_drops);
        if (!first)
            return 3;
        Counter second = (Counter)_Block_copy(first);
        if (!second)
        {
            _Block_release(first);
            return 4;
        }
        unsigned step = (state >> 16) + 1;
        const unsigned stack_block_drops = block_drops, stack_byref_drops = byref_drops;
        int ok = first == second && block_class(first) == &_NSConcreteMallocBlock &&
                 first(step) == state + step;
        _Block_release(first);
        ok = ok && block_drops == stack_block_drops && byref_drops == stack_byref_drops;
        ok = ok && second(7) == state + step + 7;
        _Block_release(second);
        if (!ok || block_drops != stack_block_drops + 1 || byref_drops != stack_byref_drops + 1)
            return 5;
    }
    return 73;
}
