// SPDX-License-Identifier: GPL-3.0-or-later
__attribute__((objc_root_class))
@interface NSObject
{
    Class isa;
}
+ (instancetype)new;
- (void)dealloc;
@end

static id borrowed_object;
static unsigned destroyed;

@interface ReturnProbe : NSObject
@end

@implementation ReturnProbe
- (void)dealloc
{
    ++destroyed;
    [super dealloc];
}
@end

extern id objc_autoreleaseReturnValue(id object);
extern void discard_borrowed_return(void);

id borrowed_return(void)
{
    return borrowed_object;
}

int check_borrowed_return(void)
{
    @autoreleasepool
    {
        borrowed_object = objc_autoreleaseReturnValue([ReturnProbe new]);
        discard_borrowed_return();
        borrowed_object = (id)0;
        if (destroyed != 0)
        {
            return 1;
        }
    }
    return destroyed != 1;
}
