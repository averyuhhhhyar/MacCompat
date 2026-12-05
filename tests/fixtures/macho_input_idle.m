// SPDX-License-Identifier: GPL-3.0-or-later
__attribute__((objc_root_class))
@interface NSThread
+ (void)sleepForTimeInterval:(double)seconds;
@end

extern double CGEventSourceSecondsSinceLastEventType(int state, unsigned event);

int main(int argc, char** argv)
{
    const unsigned any_input = ~0U;
    if (CGEventSourceSecondsSinceLastEventType(-1, any_input) != 0 ||
        CGEventSourceSecondsSinceLastEventType(0, any_input) != 0 ||
        CGEventSourceSecondsSinceLastEventType(1, 10) != 0)
    {
        return 1;
    }
    const double before = CGEventSourceSecondsSinceLastEventType(1, any_input);
    if (argc != 2)
    {
        return before == 0 ? 0 : 2;
    }
    (void)argv;
    [NSThread sleepForTimeInterval:0.2];
    const double elapsed = CGEventSourceSecondsSinceLastEventType(1, any_input) - before;
    return elapsed >= 0.15 && elapsed < 10 ? 0 : 3;
}
