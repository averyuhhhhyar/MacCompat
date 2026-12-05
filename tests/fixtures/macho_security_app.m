// SPDX-License-Identifier: GPL-3.0-or-later
__attribute__((objc_root_class))
@interface NSObject
@end

@interface NSString : NSObject
+ (instancetype)stringWithUTF8String:(const char*)text;
- (signed char)isEqualToString:(NSString*)other;
@end

@interface NSError : NSObject
- (long)code;
- (NSString*)domain;
@end

extern int AuthorizationCreate(const void*, const void*, unsigned, const void**);
extern int AuthorizationCopyRights(const void*, const void*, const void*, unsigned, void**);
extern int AuthorizationFree(const void*, unsigned);
extern int AuthorizationRightGet(const char*, const void**);
extern int AuthorizationRightSet(const void*, const char*, const void*, const void*, const void*,
                                 const void*);
extern int SecStaticCodeCreateWithPath(const void*, unsigned, const void**);
extern int SecCodeCopyDesignatedRequirement(const void*, unsigned, const void**);
extern int SecItemImport(const void*, const void*, unsigned*, unsigned*, unsigned, const void*,
                         const void*, const void**);
extern const void* SecDigestTransformCreate(const void*, long, const void**);
extern const void* SecVerifyTransformCreate(const void*, const void*, const void**);
extern const void* SecTransformCreateGroupTransform(void);
extern const void* SecTransformCreateReadTransformWithReadStream(const void*);
extern const void* SecTransformConnectTransforms(const void*, NSString*, const void*, NSString*,
                                                 const void*, const void**);
extern const void* SecTransformExecute(const void*, const void**);
extern NSString* const kSecDigestSHA1;
extern NSString* const kSecTransformInputAttributeName;
extern NSString* const kSecTransformOutputAttributeName;
extern long CFErrorGetCode(const void*);
extern void CFRelease(const void*);

static int check_authorization(void)
{
    char sentinel = 0;
    const char right[] = "org.logic-compat.fixture.test";
    const void* output = &sentinel;
    if (AuthorizationCreate(0, 0, 0, &output) != -60008 || output)
    {
        return 1;
    }
    void* granted = &sentinel;
    if (AuthorizationCopyRights(&sentinel, 0, 0, 0, &granted) != -60002 || granted ||
        AuthorizationCopyRights(0, 0, 0, 0, 0) != -60002 ||
        AuthorizationFree(&sentinel, 0) != -60002)
    {
        return 2;
    }
    output = &sentinel;
    if (AuthorizationRightGet(right, &output) != -60008 || output ||
        AuthorizationRightGet(right, 0) != -60008 ||
        AuthorizationRightSet(&sentinel, right, &sentinel, 0, 0, 0) != -60002)
    {
        return 3;
    }
    return 0;
}

static int check_code_and_import(void)
{
    const char sentinel = 0;
    const void* output = &sentinel;
    if (SecStaticCodeCreateWithPath(&sentinel, 0, &output) != -4 || output)
    {
        return 4;
    }
    output = &sentinel;
    if (SecCodeCopyDesignatedRequirement(&sentinel, 0, &output) != -4 || output)
    {
        return 5;
    }
    output = &sentinel;
    unsigned format = 0;
    unsigned type = 0;
    if (SecItemImport(&sentinel, 0, &format, &type, 0, 0, 0, &output) != -4 || output ||
        format != 0 || type != 0)
    {
        return 6;
    }
    return 0;
}

static int check_error(const void* result, const void* error)
{
    NSError* native = (__bridge NSError*)error;
    const int failed =
        !result && native && [native code] == -4 && CFErrorGetCode(error) == -4 &&
        [[native domain] isEqualToString:[NSString stringWithUTF8String:"NSOSStatusErrorDomain"]];
    if (error)
    {
        CFRelease(error);
    }
    return failed;
}

static int check_transforms(void)
{
    if (SecTransformCreateGroupTransform() || SecTransformCreateReadTransformWithReadStream(0) ||
        ![kSecDigestSHA1 isEqualToString:[NSString stringWithUTF8String:"SHA1 Digest"]] ||
        ![kSecTransformInputAttributeName
            isEqualToString:[NSString stringWithUTF8String:"INPUT"]] ||
        ![kSecTransformOutputAttributeName
            isEqualToString:[NSString stringWithUTF8String:"OUTPUT"]])
    {
        return 7;
    }
    const void* error = 0;
    const void* result = SecDigestTransformCreate((__bridge const void*)kSecDigestSHA1, 20, &error);
    if (!check_error(result, error))
    {
        return 8;
    }
    error = 0;
    result = SecVerifyTransformCreate(0, 0, &error);
    if (!check_error(result, error))
    {
        return 9;
    }
    error = 0;
    result = SecTransformConnectTransforms(0, kSecTransformOutputAttributeName, 0,
                                           kSecTransformInputAttributeName, 0, &error);
    if (!check_error(result, error))
    {
        return 10;
    }
    error = 0;
    result = SecTransformExecute(0, &error);
    return check_error(result, error) && !SecTransformExecute(0, 0) ? 0 : 11;
}

int main(void)
{
    int status = check_authorization();
    if (!status)
    {
        status = check_code_and_import();
    }
    return status ? status : check_transforms();
}
