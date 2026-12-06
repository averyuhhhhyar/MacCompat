// SPDX-License-Identifier: GPL-3.0-or-later
__attribute__((objc_root_class))
@interface NSObject
- (signed char)isKindOfClass:(Class)cls;
+ (Class)class;
@end

@interface NSString : NSObject
+ (instancetype)stringWithUTF8String:(const char*)text;
- (signed char)isEqualToString:(NSString*)other;
@end

@interface NSArray : NSObject
- (unsigned long)count;
- (id)objectAtIndex:(unsigned long)index;
@end

typedef struct
{
    double width, height;
} NSSize;

@interface NSBitmapImageRep : NSObject
- (long)pixelsWide;
- (long)pixelsHigh;
- (NSSize)size;
- (long)samplesPerPixel;
- (void)getPixel:(unsigned long*)pixel atX:(long)x y:(long)y;
@end

@interface NSImage : NSObject
+ (instancetype)alloc;
+ (instancetype)imageNamed:(NSString*)name;
- (instancetype)initWithContentsOfFile:(NSString*)path;
- (NSArray*)representations;
@end

@interface NSApplication : NSObject
+ (instancetype)sharedApplication;
- (NSImage*)applicationIconImage;
- (void)setApplicationIconImage:(NSImage*)image;
@end

extern NSString* const NSImageNameApplicationIcon;

struct RGB
{
    unsigned long red, green, blue;
};

static int has_pixel(NSImage* image, long pixels, double points, struct RGB color)
{
    NSArray* representations = [image representations];
    for (unsigned long index = 0; index < [representations count]; ++index)
    {
        NSBitmapImageRep* bitmap = [representations objectAtIndex:index];
        if (![bitmap isKindOfClass:[NSBitmapImageRep class]] || [bitmap pixelsWide] != pixels ||
            [bitmap pixelsHigh] != pixels ||
            ([bitmap samplesPerPixel] != 3 && [bitmap samplesPerPixel] != 4))
        {
            continue;
        }
        const NSSize size = [bitmap size];
        if (size.width != points || size.height != points)
        {
            continue;
        }
        unsigned long pixel[4] = {0};
        [bitmap getPixel:pixel atX:7 y:11];
        if (pixel[0] == color.red && pixel[1] == color.green && pixel[2] == color.blue &&
            ([bitmap samplesPerPixel] == 3 || pixel[3] == 255))
        {
            return 1;
        }
    }
    return 0;
}

static const struct RGB red = {255, 0, 0}, green = {0, 255, 0}, blue = {0, 0, 255};
static const struct RGB cyan = {0, 255, 255}, magenta = {255, 0, 255};

static int matches_bundle_icon(NSImage* image, NSString* expected)
{
    if ([expected isEqualToString:@"mixed"])
    {
        return has_pixel(image, 16, 16, red) && has_pixel(image, 32, 16, green) &&
               has_pixel(image, 32, 32, cyan);
    }
    const struct RGB color = [expected isEqualToString:@"red"] ? red : green;
    return has_pixel(image, 16, 16, color);
}

int main(int argc, const char* argv[])
{
    if (argc < 2 || ![NSImageNameApplicationIcon isKindOfClass:[NSString class]] ||
        ![NSImageNameApplicationIcon isEqualToString:@"NSApplicationIcon"])
    {
        return 1;
    }
    NSApplication* application = [NSApplication sharedApplication];
    if (!application)
    {
        return 2;
    }
    NSString* expected = [NSString stringWithUTF8String:argv[1]];
    if ([expected isEqualToString:@"missing"])
    {
        NSImage* fallback = [application applicationIconImage];
        return ![NSImage imageNamed:NSImageNameApplicationIcon] &&
                       [[fallback representations] count] != 0 &&
                       !has_pixel(fallback, 16, 16, magenta)
                   ? 0
                   : 2;
    }
    if (argc != 4)
    {
        return 1;
    }
    const int getter_first =
        [[NSString stringWithUTF8String:argv[3]] isEqualToString:@"getter-first"];
    if (getter_first && !matches_bundle_icon([application applicationIconImage], expected))
    {
        return 3;
    }
    NSImage* named = [NSImage imageNamed:NSImageNameApplicationIcon];
    if (!matches_bundle_icon(named, expected) ||
        (!getter_first && !matches_bundle_icon([application applicationIconImage], expected)))
    {
        return 3;
    }
    NSImage* replacement =
        [[NSImage alloc] initWithContentsOfFile:[NSString stringWithUTF8String:argv[2]]];
    if (!has_pixel(replacement, 16, 16, blue))
    {
        return 4;
    }
    [application setApplicationIconImage:replacement];
    NSImage* after = [NSImage imageNamed:NSImageNameApplicationIcon];
    return after == named && matches_bundle_icon(after, expected) &&
                   has_pixel([application applicationIconImage], 16, 16, blue)
               ? 0
               : 5;
}
