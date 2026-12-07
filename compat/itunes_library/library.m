// SPDX-License-Identifier: GPL-3.0-or-later
#import "library_export.h"
#include <logic_compat/itunes_library/library.h>

#include <fcntl.h>
#include <objc/runtime.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static NSData* utf8_xml_data(NSData* data)
{
    const char* bytes = data.bytes;
    const NSUInteger length = data.length;
    NSUInteger first = 0;
    while (first < length && memchr(" \t\r\n", bytes[first], 4))
    {
        ++first;
    }
    if (first == length || bytes[first] != '<' ||
        ![[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding])
    {
        return nil;
    }
    // Give GNUstep an explicit encoding so it cannot infer one from a later processing instruction.
    NSUInteger insertion = 0;
    const char* prefix = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
    if (length > 5 && memcmp(bytes, "<?xml", 5) == 0 && memchr(" \t\r\n", bytes[5], 4))
    {
        const char* end = memchr(bytes, '>', length);
        if (!end)
        {
            return nil;
        }
        NSString* declaration = [[NSString alloc] initWithBytes:bytes
                                                         length:(NSUInteger)(end - bytes) + 1
                                                       encoding:NSASCIIStringEncoding];
        NSString* syntax = @"^<\\?xml\\s+version\\s*=\\s*(['\"])1\\.[0-9]+\\1"
                           @"(?:\\s+encoding\\s*=\\s*(['\"])(?i:utf-?8)\\2)?"
                           @"(?:\\s+standalone\\s*=\\s*(['\"])(?:yes|no)\\3)?\\s*\\?>$";
        if (![declaration rangeOfString:syntax options:NSRegularExpressionSearch].length)
        {
            return nil;
        }
        if ([declaration rangeOfString:@"encoding"].length)
        {
            return data;
        }
        NSRange standalone = [declaration rangeOfString:@"standalone"];
        insertion = standalone.length ? standalone.location : declaration.length - 2;
        prefix = " encoding=\"UTF-8\" ";
    }
    NSMutableData* xml = [NSMutableData dataWithBytes:bytes length:insertion];
    [xml appendBytes:prefix length:strlen(prefix)];
    [xml appendBytes:bytes + insertion length:length - insertion];
    return xml;
}

NSDictionary* logic_itunes_read_library_export(NSString* path)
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
        const char* bytes = data.bytes;
        const NSUInteger length = data.length;
        const NSUInteger offset = length >= 3 && memcmp(bytes, "\xEF\xBB\xBF", 3) == 0 ? 3 : 0;
        if (length != (NSUInteger)status.st_size)
        {
            return nil;
        }
        if (offset != 0)
        {
            // GNUstep selects the XML decoder from the declaration at byte zero.
            data = utf8_xml_data([data subdataWithRange:NSMakeRange(offset, length - offset)]);
            if (!data)
            {
                return nil;
            }
        }
        else if (length < 5 || memcmp(bytes, "<?xml", 5) != 0)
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
        NSDictionary* library = logic_itunes_read_library_export(path);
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
