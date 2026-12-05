// SPDX-License-Identifier: GPL-3.0-or-later
#import <Foundation/Foundation.h>

#include <logic_compat/corefoundation/cf_preferences.h>

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

const void* const logic_compat_preferences_any_host =
    (__bridge const void*)@"kCFPreferencesAnyHost";
const void* const logic_compat_preferences_current_user =
    (__bridge const void*)@"kCFPreferencesCurrentUser";

static const char* guest_home;
static const char store_directory[] = "CFPreferences";
static const NSUInteger max_plist_size = 4 * 1024 * 1024;
static pthread_mutex_t preferences_mutex = PTHREAD_MUTEX_INITIALIZER;
// Each dirty domain contains only changed keys; NSNull marks a deletion.
static NSMutableDictionary<NSString*, NSMutableDictionary*>* pending;

void logic_compat_preferences_set_home(const char* home)
{
    guest_home = strdup(home);
}

static NSString* domain_filename(id domain)
{
    if (![domain isKindOfClass:[NSString class]])
    {
        return nil;
    }
    NSString* name = domain;
    NSString* allowed = @"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-";
    if ([name length] == 0 || [name length] > 200 || [name hasPrefix:@"."] ||
        [name isEqualToString:@"kCFPreferencesCurrentApplication"] ||
        [name isEqualToString:@"kCFPreferencesAnyApplication"] ||
        [name rangeOfCharacterFromSet:[[NSCharacterSet characterSetWithCharactersInString:allowed]
                                          invertedSet]]
                .location != NSNotFound)
    {
        return nil;
    }
    return [name stringByAppendingString:@".plist"];
}

static void close_descriptor(int* fd)
{
    if (*fd >= 0)
    {
        close(*fd);
    }
}

static int open_store(BOOL create)
{
    if (!guest_home)
    {
        return -1;
    }
    const int directory_flags = O_RDONLY | O_DIRECTORY | O_CLOEXEC;
    int home __attribute__((cleanup(close_descriptor))) = open(guest_home, directory_flags);
    if (home < 0 || (create && mkdirat(home, store_directory, 0700) < 0 && errno != EEXIST))
    {
        return -1;
    }
    return openat(home, store_directory, directory_flags | O_NOFOLLOW);
}

static id decode_plist(NSData* data)
{
    return [NSPropertyListSerialization propertyListWithData:data
                                                     options:NSPropertyListImmutable
                                                      format:NULL
                                                       error:NULL];
}

static NSMutableDictionary* read_domain(int store, const char* filename)
{
    int file __attribute__((cleanup(close_descriptor))) =
        openat(store, filename, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    if (file < 0)
    {
        return errno == ENOENT ? [NSMutableDictionary dictionary] : nil;
    }
    struct stat info;
    if (fstat(file, &info) != 0 || !S_ISREG(info.st_mode) || info.st_nlink > 1 ||
        info.st_size < 8 || (uintmax_t)info.st_size > max_plist_size)
    {
        return nil;
    }

    NSMutableData* data = [NSMutableData dataWithLength:(NSUInteger)info.st_size];
    char* bytes = [data mutableBytes];
    for (NSUInteger offset = 0; offset < [data length];)
    {
        const ssize_t count = read(file, bytes + offset, [data length] - offset);
        if (count < 0 && errno == EINTR)
        {
            continue;
        }
        if (count <= 0)
        {
            return nil;
        }
        offset += (NSUInteger)count;
    }
    if (memcmp(bytes, "bplist00", 8) != 0)
    {
        return nil;
    }
    id value = decode_plist(data);
    return [value isKindOfClass:[NSDictionary class]] ? [value mutableCopy] : nil;
}

static NSData* encode_plist(id value)
{
    NSData* data = [NSPropertyListSerialization dataWithPropertyList:value
                                                              format:NSPropertyListBinaryFormat_v1_0
                                                             options:0
                                                               error:NULL];
    return [data length] <= max_plist_size ? data : nil;
}

static BOOL valid_value(id value, unsigned depth, unsigned* remaining)
{
    if (depth == 0 || *remaining == 0)
    {
        return NO;
    }
    --*remaining;
    if ([value isKindOfClass:[NSDictionary class]])
    {
        for (id key in value)
        {
            if (![key isKindOfClass:[NSString class]] ||
                !valid_value([value objectForKey:key], depth - 1, remaining))
            {
                return NO;
            }
        }
        return YES;
    }
    if ([value isKindOfClass:[NSArray class]])
    {
        for (id element in value)
        {
            if (!valid_value(element, depth - 1, remaining))
            {
                return NO;
            }
        }
        return YES;
    }
    return [value isKindOfClass:[NSString class]] || [value isKindOfClass:[NSNumber class]] ||
           [value isKindOfClass:[NSData class]] || [value isKindOfClass:[NSDate class]];
}

static BOOL write_domain(int store, const char* filename, NSData* data)
{
    // The directory lock serializes writers and protects this staging filename.
    const char temporary[] = ".pending";
    if (unlinkat(store, temporary, 0) < 0 && errno != ENOENT)
    {
        return NO;
    }
    int file __attribute__((cleanup(close_descriptor))) =
        openat(store, temporary, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (file < 0)
    {
        return NO;
    }
    const char* bytes = [data bytes];
    for (NSUInteger offset = 0; offset < [data length];)
    {
        const ssize_t count = write(file, bytes + offset, [data length] - offset);
        if (count < 0 && errno == EINTR)
        {
            continue;
        }
        if (count <= 0)
        {
            unlinkat(store, temporary, 0);
            return NO;
        }
        offset += (NSUInteger)count;
    }
    if (fsync(file) != 0 || renameat(store, temporary, store, filename) != 0)
    {
        unlinkat(store, temporary, 0);
        return NO;
    }
    return YES;
}

static void unlock_preferences(pthread_mutex_t** mutex)
{
    pthread_mutex_unlock(*mutex);
}

const void* logic_compat_preferences_copy_app_value(const void* key, const void* app)
{
    @autoreleasepool
    {
        @try
        {
            NSString* name = domain_filename((__bridge id)app);
            NSString* preference = (__bridge id)key;
            if (!name || ![preference isKindOfClass:[NSString class]])
            {
                return NULL;
            }
            pthread_mutex_lock(&preferences_mutex);
            __attribute__((cleanup(unlock_preferences))) pthread_mutex_t* lock = &preferences_mutex;
            id value = pending[name][preference];
            if (!value)
            {
                int store __attribute__((cleanup(close_descriptor))) = open_store(NO);
                if (store >= 0)
                {
                    value = read_domain(store, [name UTF8String])[preference];
                }
            }
            return value == [NSNull null] ? NULL : (__bridge_retained const void*)value;
        }
        @catch (NSException* exception)
        {
            return NULL;
        }
    }
}

void logic_compat_preferences_set_value(const void* key, const void* value, const void* app,
                                        const void* user, const void* host)
{
    @autoreleasepool
    {
        @try
        {
            if (user != logic_compat_preferences_current_user ||
                host != logic_compat_preferences_any_host)
            {
                return;
            }
            NSString* name = domain_filename((__bridge id)app);
            NSString* preference = (__bridge id)key;
            if (!name || ![preference isKindOfClass:[NSString class]])
            {
                return;
            }
            id snapshot = [NSNull null];
            if (value)
            {
                id object = (__bridge id)value;
                unsigned remaining = 65536;
                if (!valid_value(object, 64, &remaining))
                {
                    return;
                }
                NSData* encoded = encode_plist(object);
                snapshot = encoded ? decode_plist(encoded) : nil;
                if (!snapshot)
                {
                    return;
                }
            }
            pthread_mutex_lock(&preferences_mutex);
            __attribute__((cleanup(unlock_preferences))) pthread_mutex_t* lock = &preferences_mutex;
            if (!pending)
            {
                pending = [NSMutableDictionary new];
            }
            NSMutableDictionary* changes = pending[name];
            if (!changes)
            {
                changes = [NSMutableDictionary dictionary];
                pending[name] = changes;
            }
            changes[preference] = snapshot;
        }
        @catch (NSException* exception)
        {
            // Invalid values must not unwind a host exception through the guest.
        }
    }
}

unsigned char logic_compat_preferences_synchronize(const void* app, const void* user,
                                                   const void* host)
{
    @autoreleasepool
    {
        @try
        {
            if (user != logic_compat_preferences_current_user ||
                host != logic_compat_preferences_any_host)
            {
                return 0;
            }
            NSString* name = domain_filename((__bridge id)app);
            if (!name)
            {
                return 0;
            }
            pthread_mutex_lock(&preferences_mutex);
            __attribute__((cleanup(unlock_preferences))) pthread_mutex_t* lock = &preferences_mutex;
            int store __attribute__((cleanup(close_descriptor))) = open_store(YES);
            if (store < 0 || flock(store, LOCK_EX) != 0)
            {
                return 0;
            }
            const char* filename = [name UTF8String];
            NSMutableDictionary* domain = read_domain(store, filename);
            if (!domain)
            {
                return 0;
            }
            NSDictionary* changes = pending[name];
            if (!changes)
            {
                return 1;
            }
            for (NSString* key in changes)
            {
                const id value = changes[key];
                if (value == [NSNull null])
                {
                    [domain removeObjectForKey:key];
                }
                else
                {
                    domain[key] = value;
                }
            }
            NSData* data = encode_plist(domain);
            if (!data || !write_domain(store, filename, data))
            {
                return 0;
            }
            [pending removeObjectForKey:name];
            return 1;
        }
        @catch (NSException* exception)
        {
            return 0;
        }
    }
}
