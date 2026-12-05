// SPDX-License-Identifier: GPL-3.0-or-later
__attribute__((objc_root_class))
@interface NSObject
@end

@interface NSString : NSObject
- (signed char)isEqualToString:(NSString*)other;
@end

@interface NSError : NSObject
- (NSString*)domain;
@end

@interface NSArray : NSObject
+ (instancetype)arrayWithObjects:(const id[])objects count:(unsigned long)count;
@end

@interface NSDictionary : NSObject
+ (instancetype)dictionaryWithObjects:(const id[])objects
                              forKeys:(const id[])keys
                                count:(unsigned long)count;
@end

extern NSString* const kSMDomainSystemLaunchd;
extern NSString* const kSMDomainUserLaunchd;
extern unsigned char SMJobSubmit(const void*, const void*, const void*, const void**);
extern unsigned char SMJobRemove(const void*, const void*, const void*, unsigned char,
                                 const void**);
extern long CFErrorGetCode(const void*);
extern void CFRelease(const void*);

static int check_failure(unsigned char result, const void* error)
{
    if (!error)
    {
        return 0;
    }
    NSError* native = (__bridge NSError*)error;
    const int unavailable = !result && CFErrorGetCode(error) == 7 &&
                            [[native domain] isEqualToString:@"CFErrorDomainLaunchd"];
    CFRelease(error);
    return unavailable;
}

static int check_domain(NSString* domain, const void* auth)
{
    NSString* label = @"org.logic-compat.fixture.unavailable-job";
    NSDictionary* job = @{@"Label" : label, @"ProgramArguments" : @[ @"/usr/bin/true" ]};
    const void* domain_ref = (__bridge const void*)domain;
    const void* label_ref = (__bridge const void*)label;
    const void* job_ref = (__bridge const void*)job;

    const void* error = 0;
    unsigned char result = SMJobSubmit(domain_ref, job_ref, auth, &error);
    if (!check_failure(result, error) || SMJobSubmit(domain_ref, job_ref, auth, 0))
    {
        return 1;
    }

    error = 0;
    result = SMJobRemove(domain_ref, label_ref, auth, 1, &error);
    return !check_failure(result, error) || SMJobRemove(domain_ref, label_ref, auth, 0, 0);
}

int main(void)
{
    if (![kSMDomainSystemLaunchd isEqualToString:@"kSMDomainSystemLaunchd"] ||
        ![kSMDomainUserLaunchd isEqualToString:@"kSMDomainUserLaunchd"])
    {
        return 1;
    }
    const char invalid_authorization = 0;
    if (check_domain(kSMDomainSystemLaunchd, &invalid_authorization) ||
        check_domain(kSMDomainSystemLaunchd, 0))
    {
        return 2;
    }
    return check_domain(kSMDomainUserLaunchd, 0) ? 3 : 0;
}
