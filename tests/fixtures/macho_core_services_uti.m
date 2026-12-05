// SPDX-License-Identifier: GPL-3.0-or-later
__attribute__((objc_root_class))
@interface NSString
- (signed char)isEqualToString:(NSString*)other;
@end

typedef const struct CFString* CFStringRef;
extern CFStringRef const kUTTypeApplication;
extern CFStringRef const kUTTypeBundle;
extern CFStringRef const kUTTypePNG;
extern const void* CFRetain(const void* value);
extern void CFRelease(const void* value);

static int matches(CFStringRef value, NSString* expected)
{
    if (!value || CFRetain(value) != value)
    {
        return 0;
    }
    NSString* string = (__bridge NSString*)value;
    const int equal = [string isEqualToString:expected] && [expected isEqualToString:string];
    CFRelease(value);
    return equal;
}

int main(void)
{
    @autoreleasepool
    {
        if (!matches(kUTTypeApplication, @"com.apple.application") ||
            !matches(kUTTypeBundle, @"com.apple.bundle") || !matches(kUTTypePNG, @"public.png"))
        {
            return 1;
        }
    }
    return [(__bridge NSString*)kUTTypePNG isEqualToString:@"public.png"] ? 0 : 2;
}
