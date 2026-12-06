// SPDX-License-Identifier: GPL-3.0-or-later
#import "gnustep_support.h"
#import "image_file.h"
#import "imageio_format.h"
#import "imageio_icns_rgb.h"
#import <AppKit/NSBitmapImageRep.h>
#import <AppKit/NSGraphics.h>
#import <Foundation/Foundation.h>

#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

const void* const logic_compat_imageio_pixel_width = @"PixelWidth";
const void* const logic_compat_imageio_pixel_height = @"PixelHeight";

static BOOL empty_options(id options)
{
    return !options || ([options isKindOfClass:[NSDictionary class]] && [options count] == 0);
}

static BOOL is_local_file_url(id url)
{
    if (![url isKindOfClass:[NSURL class]] || ![url isFileURL])
    {
        return NO;
    }
    NSString* host = [url host];
    return [host length] == 0 || [host caseInsensitiveCompare:@"localhost"] == NSOrderedSame;
}

static NSData* read_image_file(NSURL* url)
{
    const char* path = [[url path] fileSystemRepresentation];
    if (!path)
    {
        return nil;
    }
    // Do not block on a non-regular file before fstat can reject it.
    const int descriptor = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (descriptor < 0)
    {
        return nil;
    }
    NSData* data = logic_compat_read_image_descriptor(descriptor);
    close(descriptor);
    return data;
}

NSData* logic_compat_read_image_descriptor(int descriptor)
{
    struct stat information;
    if (fstat(descriptor, &information) < 0 || !S_ISREG(information.st_mode) ||
        information.st_size <= 0 || information.st_size > imageio_max_input)
    {
        return nil;
    }

    const size_t length = (size_t)information.st_size;
    NSMutableData* data = [NSMutableData dataWithLength:length];
    uint8_t* bytes = [data mutableBytes];
    size_t offset = 0;
    while (bytes && offset < length)
    {
        const ssize_t count = read(descriptor, bytes + offset, length - offset);
        if (count < 0 && errno == EINTR)
        {
            continue;
        }
        if (count <= 0)
        {
            break;
        }
        offset += (size_t)count;
    }
    return offset == length ? data : nil;
}

static NSBitmapImageRep* legacy_rgb_representation(const uint8_t* bytes, ImageIOFrame frame)
{
    NSBitmapImageRep* rep =
        [[[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL
                                                 pixelsWide:frame.width
                                                 pixelsHigh:frame.height
                                              bitsPerSample:8
                                            samplesPerPixel:4
                                                   hasAlpha:YES
                                                   isPlanar:NO
                                             colorSpaceName:NSDeviceRGBColorSpace
                                               bitmapFormat:NSAlphaNonpremultipliedBitmapFormat
                                                bytesPerRow:frame.width * 4
                                               bitsPerPixel:32] autorelease];
    uint8_t* rgba = [rep bitmapData];
    const uint8_t* mask = frame.mask_offset ? bytes + frame.mask_offset : NULL;
    if (!rgba || !imageio_decode_icns_rgb(bytes + frame.offset, frame.size, mask,
                                          (size_t)frame.width * frame.height, rgba))
    {
        return nil;
    }
    return rep;
}

NSArray* logic_compat_image_representations(NSData* data, bool bundle_icon)
{
    const uint8_t* bytes = [data bytes];
    ImageIOFrame frames[imageio_max_frames];
    const int count = imageio_frames(bytes, [data length], bundle_icon, frames);
    if (count <= 0)
    {
        return nil;
    }
    NSMutableArray* representations = [NSMutableArray arrayWithCapacity:count];
    for (int index = 0; index < count; ++index)
    {
        const ImageIOFrame frame = frames[index];
        NSBitmapImageRep* rep;
        if (frame.legacy_type)
        {
            rep = legacy_rgb_representation(bytes, frame);
        }
        else
        {
            NSData* png = [data subdataWithRange:NSMakeRange(frame.offset, frame.size)];
            rep = [[[NSBitmapImageRep alloc] initWithData:png] autorelease];
        }
        if (!rep || [rep pixelsWide] != (NSInteger)frame.width ||
            [rep pixelsHigh] != (NSInteger)frame.height)
        {
            return nil;
        }
        if (bundle_icon && frame.icns_scale)
        {
            [rep setSize:NSMakeSize((CGFloat)frame.width / frame.icns_scale,
                                    (CGFloat)frame.height / frame.icns_scale)];
        }
        [representations addObject:rep];
    }
    return representations;
}

// Source handles are retained immutable arrays of decoded representations.
const void* logic_compat_CGImageSourceCreateWithURL(const void* url, const void* options)
{
    if (!is_local_file_url((id)url) || !empty_options((id)options))
    {
        return NULL;
    }
    @autoreleasepool
    {
        NSData* data = read_image_file((NSURL*)url);
        return [logic_compat_image_representations(data, false) copy];
    }
}

size_t logic_compat_CGImageSourceGetCount(const void* source)
{
    return [(id)source isKindOfClass:[NSArray class]] ? [(NSArray*)source count] : 0;
}

static NSBitmapImageRep* source_image(const void* source, size_t index)
{
    if (index >= logic_compat_CGImageSourceGetCount(source))
    {
        return nil;
    }
    id rep = [(NSArray*)source objectAtIndex:index];
    return [rep isKindOfClass:[NSBitmapImageRep class]] ? rep : nil;
}

const void* logic_compat_CGImageSourceCopyPropertiesAtIndex(const void* source, size_t index,
                                                            const void* options)
{
    NSBitmapImageRep* rep = empty_options((id)options) ? source_image(source, index) : nil;
    if (!rep)
    {
        return NULL;
    }
    return
        [[NSDictionary alloc] initWithObjectsAndKeys:[NSNumber numberWithInteger:[rep pixelsWide]],
                                                     (id)logic_compat_imageio_pixel_width,
                                                     [NSNumber numberWithInteger:[rep pixelsHigh]],
                                                     (id)logic_compat_imageio_pixel_height, nil];
}

@interface LogicCompatImageDestination : NSObject
{
  @public
    NSURL* url;
    NSBitmapImageRep* image;
    BOOL failed;
    BOOL finalized;
}
@end

@implementation LogicCompatImageDestination
- (void)dealloc
{
    [url release];
    [image release];
    [super dealloc];
}
@end

const void* logic_compat_CGImageDestinationCreateWithURL(const void* url, const void* type,
                                                         size_t count, const void* options)
{
    if (count != 1 || ![(id)type isKindOfClass:[NSString class]] ||
        ![(NSString*)type isEqualToString:@"public.png"] || !is_local_file_url((id)url) ||
        !empty_options((id)options))
    {
        return NULL;
    }
    LogicCompatImageDestination* destination = [[LogicCompatImageDestination alloc] init];
    if (!destination)
    {
        return NULL;
    }
    destination->url = [(NSURL*)url copy];
    return destination;
}

void logic_compat_CGImageDestinationAddImageFromSource(const void* handle, const void* source,
                                                       size_t index, const void* properties)
{
    if (![(id)handle isKindOfClass:[LogicCompatImageDestination class]])
    {
        return;
    }
    LogicCompatImageDestination* destination = (LogicCompatImageDestination*)handle;
    if (destination->finalized || destination->failed)
    {
        return;
    }
    NSBitmapImageRep* rep = empty_options((id)properties) ? source_image(source, index) : nil;
    if (!rep || destination->image)
    {
        destination->failed = YES;
        return;
    }
    destination->image = [rep retain];
}

bool logic_compat_CGImageDestinationFinalize(const void* handle)
{
    if (![(id)handle isKindOfClass:[LogicCompatImageDestination class]])
    {
        return false;
    }
    LogicCompatImageDestination* destination = (LogicCompatImageDestination*)handle;
    if (destination->failed || destination->finalized || !destination->image)
    {
        return false;
    }
    destination->finalized = YES;
    NSData* png = [destination->image representationUsingType:NSPNGFileType properties:@{}];
    return [png writeToURL:destination->url atomically:YES];
}
