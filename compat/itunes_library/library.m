// SPDX-License-Identifier: GPL-3.0-or-later
#import <Foundation/Foundation.h>
#include <logic_compat/itunes_library/library.h>

#include <fcntl.h>
#include <objc/runtime.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static NSDictionary* read_library_export(NSString* path)
{
    int fd = open(path.fileSystemRepresentation, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
    {
        return nil;
    }
    @try
    {
        struct stat status;
        if (fstat(fd, &status) != 0 || !S_ISREG(status.st_mode) || status.st_size <= 0 ||
            status.st_size > 32 * 1024 * 1024)
        {
            return nil;
        }
        NSFileHandle* file = [[NSFileHandle alloc] initWithFileDescriptor:fd closeOnDealloc:NO];
        NSData* data = [file readDataUpToLength:(NSUInteger)status.st_size + 1 error:NULL];
        if (data.length != (NSUInteger)status.st_size || data.length < 5 ||
            memcmp(data.bytes, "<?xml", 5) != 0)
        {
            return nil;
        }
        NSPropertyListFormat format = 0;
        id plist = [NSPropertyListSerialization propertyListWithData:data
                                                             options:NSPropertyListImmutable
                                                              format:&format
                                                               error:NULL];
        if (format != NSPropertyListXMLFormat_v1_0 || ![plist isKindOfClass:[NSDictionary class]] ||
            ![plist[@"Tracks"] isKindOfClass:[NSDictionary class]])
        {
            return nil;
        }
        return plist;
    }
    @catch (NSException* exception)
    {
        return nil;
    }
    @finally
    {
        close(fd);
    }
}

static NSURL* local_folder_url(id value)
{
    if (![value isKindOfClass:[NSString class]] ||
        [value rangeOfString:@"%00"].location != NSNotFound)
    {
        return nil;
    }
    NSURL* url = [NSURL URLWithString:value];
    if (!url.isFileURL || !url.path.isAbsolutePath || url.user || url.password || url.port ||
        url.query || url.fragment ||
        (url.host.length && [url.host caseInsensitiveCompare:@"localhost"] != NSOrderedSame))
    {
        return nil;
    }
    return url;
}

@interface ITLibrary : NSObject
@property(nonatomic, readonly, copy) NSURL* musicFolderLocation;
@property(nonatomic, readonly, copy) NSURL* mediaFolderLocation;
- (instancetype)initWithAPIVersion:(NSString*)version error:(NSError**)error;
+ (instancetype)libraryWithAPIVersion:(NSString*)version error:(NSError**)error;
@end

@implementation ITLibrary
+ (instancetype)libraryWithAPIVersion:(NSString*)version error:(NSError**)error
{
    return [[self alloc] initWithAPIVersion:version error:error];
}

- (instancetype)initWithAPIVersion:(NSString*)version error:(NSError**)error
{
    self = [super init];
    if (!self)
    {
        return nil;
    }
    NSString* failure;
    if (![version isEqualToString:@"1.0"])
    {
        failure = @"Only iTunes Library API version 1.0 is supported.";
    }
    else
    {
        NSString* path = [NSHomeDirectory()
            stringByAppendingPathComponent:@"Music/iTunes/iTunes Music Library.xml"];
        NSDictionary* library = read_library_export(path);
        id location = library[@"Music Folder"];
        NSURL* url = local_folder_url(location);
        if (library && (!location || url))
        {
            _musicFolderLocation = [url copy];
            return self;
        }
        failure = @"Could not read the guest's iTunes XML library or its local Music Folder URL.";
    }
    if (error)
    {
        *error = [NSError errorWithDomain:@"org.maccompat.iTunesLibrary"
                                     code:1
                                 userInfo:@{NSLocalizedDescriptionKey : failure}];
    }
    return nil;
}

- (NSURL*)mediaFolderLocation
{
    return _musicFolderLocation;
}
@end

void* logic_compat_itunes_library_class(void)
{
    return (__bridge void*)objc_lookUpClass("ITLibrary");
}
