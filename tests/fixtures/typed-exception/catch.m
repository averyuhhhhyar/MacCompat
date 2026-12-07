// SPDX-License-Identifier: GPL-3.0-or-later
@interface NSObject
- (unsigned long)retainCount;
@end
__attribute__((objc_exception))
@interface NSException : NSObject
- (id)name;
@end

extern void guest_cleanup(id object, volatile unsigned* cleanups);

void catch_and_rethrow(id object, id name, volatile unsigned* matches, volatile unsigned* cleanups)
{
    unsigned long initial_count = [object retainCount];
    @try
    {
        guest_cleanup(object, cleanups);
    }
    @catch (NSException* caught)
    {
        ++*matches;
        if (caught != object || [caught name] != name || [caught retainCount] != initial_count + 1)
        {
            return;
        }
        @throw;
    }
}
