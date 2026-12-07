// SPDX-License-Identifier: GPL-3.0-or-later
@interface NSObject
+ (id)alloc;
+ (id)new;
- (void)release;
@end
__attribute__((objc_exception))
@interface NSException : NSObject
- (id)initWithName:(id)name reason:(id)reason userInfo:(id)info;
- (id)name;
@end

extern Class objc_getClass(const char* name);
extern const struct
{
    const void* vtable;
    const char* name;
    Class cls;
} exception_type __asm("_OBJC_EHTYPE_$_NSException");
extern unsigned subclass_deallocations;
extern int check_foreign(void);
extern void catch_and_rethrow(id object, id name, volatile unsigned* matches,
                              volatile unsigned* cleanups);

static int check_match(Class cls)
{
    id name = @"TypedException";
    id object = [[cls alloc] initWithName:name reason:name userInfo:(id)0];
    volatile unsigned cleanups = 0, matches = 0;
    @try
    {
        catch_and_rethrow(object, name, &matches, &cleanups);
    }
    @catch (NSException* caught)
    {
        if (caught == object)
        {
            ++matches;
        }
    }
    [object release];
    return cleanups == 1 && matches == 2;
}

static int check_nonmatch(id object)
{
    volatile unsigned cleanups = 0, matches = 0;
    @try
    {
        catch_and_rethrow(object, (id)0, &matches, &cleanups);
    }
    @catch (...)
    {
        return cleanups == 1 && matches == 0;
    }
    return 0;
}

int main(void)
{
    if (!exception_type.vtable || !exception_type.name ||
        __builtin_strcmp(exception_type.name, "NSException") ||
        exception_type.cls != objc_getClass("NSException"))
    {
        return 3;
    }
    if (!check_match(objc_getClass("NSException")) ||
        !check_match(objc_getClass("GuestException")) || subclass_deallocations != 1)
    {
        return 1;
    }
    id other = [NSObject new];
    int ok = other && check_nonmatch(other) && check_nonmatch((id)0);
    [other release];
    return ok && check_foreign() ? 73 : 2;
}
