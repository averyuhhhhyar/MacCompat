// SPDX-License-Identifier: GPL-3.0-or-later
// SDK-free guest that selects a 32x32 icon and exports it as PNG.
__attribute__((objc_root_class))
@interface NSObject
@end

@interface NSString : NSObject
+ (instancetype)stringWithUTF8String:(const char*)text;
@end

@interface NSURL : NSObject
+ (instancetype)fileURLWithPath:(NSString*)path;
+ (instancetype)URLWithString:(NSString*)text;
@end

@interface NSNumber : NSObject
- (long)integerValue;
@end

@interface NSDictionary : NSObject
+ (instancetype)dictionary;
- (id)objectForKey:(id)key;
@end

extern NSString* const kCGImagePropertyPixelWidth;
extern NSString* const kCGImagePropertyPixelHeight;
extern const void* CGImageSourceCreateWithURL(NSURL*, NSDictionary*);
extern unsigned long CGImageSourceGetCount(const void*);
extern const void* CGImageSourceCopyPropertiesAtIndex(const void*, unsigned long, NSDictionary*);
extern const void* CGImageDestinationCreateWithURL(NSURL*, NSString*, unsigned long, NSDictionary*);
extern NSString* const kUTTypePNG;
extern void CGImageDestinationAddImageFromSource(const void*, const void*, unsigned long,
                                                 NSDictionary*);
extern _Bool CGImageDestinationFinalize(const void*);
extern void CFRelease(const void*);

static NSURL* file_url(const char* path)
{
    return [NSURL fileURLWithPath:[NSString stringWithUTF8String:path]];
}

static int has_dimensions(const void* source, unsigned long index, long dimension)
{
    const void* properties = CGImageSourceCopyPropertiesAtIndex(source, index, 0);
    if (!properties)
    {
        return 0;
    }
    NSDictionary* dictionary = (__bridge NSDictionary*)properties;
    NSNumber* width = [dictionary objectForKey:kCGImagePropertyPixelWidth];
    NSNumber* height = [dictionary objectForKey:kCGImagePropertyPixelHeight];
    const int matches = [width integerValue] == dimension && [height integerValue] == dimension;
    CFRelease(properties);
    return matches;
}

int main(int argc, const char* argv[])
{
    if (argc != 4 && argc != 5)
    {
        return 1;
    }
    NSDictionary* options = [NSDictionary dictionary];
    if (CGImageSourceCreateWithURL(file_url(argv[3]), options) ||
        CGImageSourceCreateWithURL(
            [NSURL URLWithString:[NSString stringWithUTF8String:"file://remote.example/icon.icns"]],
            0))
    {
        return 2;
    }

    const void* source = CGImageSourceCreateWithURL(file_url(argv[1]), options);
    const unsigned long count = CGImageSourceGetCount(source);
    if (!source || !count || CGImageSourceCopyPropertiesAtIndex(source, count, 0) ||
        (argc == 4 && (count != 2 || !has_dimensions(source, 0, 16))))
    {
        return 3;
    }
    unsigned long index = 0;
    while (index < count && !has_dimensions(source, index, 32))
    {
        ++index;
    }
    if (index == count || (argc == 4 && index != 1))
    {
        return 4;
    }
    NSURL* output = file_url(argv[2]);
    NSString* png = kUTTypePNG;
    if (CGImageDestinationCreateWithURL(output, png, 2, 0) ||
        CGImageDestinationCreateWithURL(output, [NSString stringWithUTF8String:"public.jpeg"], 1,
                                        0))
    {
        return 5;
    }
    const void* destination = CGImageDestinationCreateWithURL(output, png, 1, 0);
    const void* bad_destination = CGImageDestinationCreateWithURL(output, png, 1, 0);
    if (!destination || !bad_destination)
    {
        return 6;
    }
    CGImageDestinationAddImageFromSource(destination, source, index, options);
    CGImageDestinationAddImageFromSource(bad_destination, source, count, options);
    CFRelease(source);

    const int written = CGImageDestinationFinalize(destination);
    const int repeated = CGImageDestinationFinalize(destination);
    const int invalid = CGImageDestinationFinalize(bad_destination);
    CFRelease(destination);
    CFRelease(bad_destination);
    if (!written || repeated || invalid)
    {
        return 7;
    }
    const void* round_trip = CGImageSourceCreateWithURL(output, 0);
    const int valid = CGImageSourceGetCount(round_trip) == 1 && has_dimensions(round_trip, 0, 32);
    if (round_trip)
    {
        CFRelease(round_trip);
    }
    return valid ? 0 : 8;
}
