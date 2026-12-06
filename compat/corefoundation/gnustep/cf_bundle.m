// SPDX-License-Identifier: GPL-3.0-or-later
#define _GNU_SOURCE

#if !__has_feature(objc_arc)
#error "cf_bundle.m requires ARC to return owned dictionaries from an autorelease pool"
#endif

#import <Foundation/Foundation.h>

#include <logic_compat/corefoundation/cf_bundle.h>

#include <errno.h>
#include <fcntl.h>
#include <linux/openat2.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

static const off_t max_info_plist_size = 256 * 1024;
static const int directory_flags = O_RDONLY | O_DIRECTORY | O_CLOEXEC;

static void close_descriptor(int* descriptor)
{
    if (*descriptor >= 0)
    {
        close(*descriptor);
    }
}

static int open_metadata(int directory, const char* path, int flags, BOOL confined)
{
    if (!confined)
    {
        return openat(directory, path, flags);
    }
    const struct open_how how = {
        .flags = flags,
        .resolve = RESOLVE_BENEATH | RESOLVE_NO_MAGICLINKS,
    };
    return (int)syscall(SYS_openat2, directory, path, &how, sizeof(how));
}

static NSData* read_info_plist(int directory, const char* filename, BOOL confined)
{
    int file __attribute__((cleanup(close_descriptor))) =
        open_metadata(directory, filename, O_RDONLY | O_NONBLOCK | O_CLOEXEC, confined);
    struct stat status;
    if (file < 0 || fstat(file, &status) != 0 || !S_ISREG(status.st_mode) || status.st_size < 0 ||
        status.st_size > max_info_plist_size)
    {
        return nil;
    }

    const NSUInteger length = (NSUInteger)status.st_size;
    NSMutableData* data = [NSMutableData dataWithLength:length + 1];
    char* bytes = [data mutableBytes];
    NSUInteger offset = 0;
    while (offset <= length)
    {
        const ssize_t count = read(file, bytes + offset, length + 1 - offset);
        if (count < 0 && errno == EINTR)
        {
            continue;
        }
        if (count < 0)
        {
            return nil;
        }
        if (count == 0)
        {
            break;
        }
        offset += (NSUInteger)count;
    }
    if (offset != length)
    {
        return nil;
    }
    [data setLength:length];
    return data;
}

static NSData* apple_plist_data(NSData* data)
{
    const char* bytes = [data bytes];
    const NSUInteger length = [data length];
    if (length >= 8 && memcmp(bytes, "bplist00", 8) == 0)
    {
        return data;
    }
    NSUInteger offset = length >= 3 && memcmp(bytes, "\xEF\xBB\xBF", 3) == 0 ? 3 : 0;
    while (offset < length && memchr(" \t\r\n", bytes[offset], 4))
    {
        ++offset;
    }
    if (length - offset >= 5 && memcmp(bytes + offset, "<?xml", 5) == 0)
    {
        return offset == 0 ? data : [data subdataWithRange:NSMakeRange(offset, length - offset)];
    }
    if ((length - offset >= 6 && memcmp(bytes + offset, "<plist", 6) == 0) ||
        (length - offset >= 15 && memcmp(bytes + offset, "<!DOCTYPE plist", 15) == 0))
    {
        // GNUstep selects its XML decoder only when it sees a declaration.
        const char declaration[] = "<?xml version=\"1.0\"?>\n";
        NSMutableData* xml = [NSMutableData dataWithBytes:declaration
                                                   length:sizeof(declaration) - 1];
        [xml appendBytes:bytes + offset length:length - offset];
        return xml;
    }
    return nil;
}

static NSDictionary* read_metadata(int directory, const char* macos_path, const char* generic_path,
                                   BOOL confined)
{
    NSData* data = read_info_plist(directory, macos_path, confined);
    if (!data)
    {
        data = read_info_plist(directory, generic_path, confined);
    }
    data = apple_plist_data(data);
    if (!data)
    {
        return @{};
    }
    @try
    {
        id plist = [NSPropertyListSerialization propertyListWithData:data
                                                             options:NSPropertyListImmutable
                                                              format:NULL
                                                               error:NULL];
        return [plist isKindOfClass:[NSDictionary class]] ? plist : @{};
    }
    @catch (NSException* exception)
    {
        return @{};
    }
}

static NSDictionary* read_bundle_dictionary(int bundle, BOOL framework)
{
    int metadata __attribute__((cleanup(close_descriptor))) =
        openat(bundle, framework ? "Resources" : "Contents", directory_flags);
    if (metadata < 0)
    {
        metadata = openat(bundle, framework ? "Contents" : "Resources", directory_flags);
    }
    const int directory = metadata >= 0 ? metadata : bundle;
    return read_metadata(directory, "Info-macos.plist", "Info.plist", NO);
}

const void* logic_compat_cf_bundle_copy_confined_app_info(int bundle)
{
    @autoreleasepool
    {
        return bundle < 0 ? NULL
                          : (__bridge_retained const void*)read_metadata(
                                bundle, "Contents/Info-macos.plist", "Contents/Info.plist", YES);
    }
}

const void* logic_compat_cf_bundle_copy_info_dictionary_in_directory(const void* url)
{
    @autoreleasepool
    {
        @try
        {
            NSURL* location = (__bridge NSURL*)url;
            if (![location isKindOfClass:[NSURL class]] || ![location isFileURL])
            {
                return NULL;
            }
            NSString* host = [location host];
            if ([host length] != 0 && [host caseInsensitiveCompare:@"localhost"] != NSOrderedSame)
            {
                return NULL;
            }

            NSString* path = [location path];
            if (![path isAbsolutePath] || [path rangeOfString:@"\0"].location != NSNotFound)
            {
                return NULL;
            }
            const char* filename = [path fileSystemRepresentation];
            if (!filename)
            {
                return NULL;
            }
            int bundle __attribute__((cleanup(close_descriptor))) = open(filename, directory_flags);
            if (bundle < 0)
            {
                return (__bridge_retained const void*)@{};
            }
            const BOOL framework =
                [[path pathExtension] caseInsensitiveCompare:@"framework"] == NSOrderedSame;
            return (__bridge_retained const void*)read_bundle_dictionary(bundle, framework);
        }
        @catch (NSException* exception)
        {
            return NULL;
        }
    }
}
