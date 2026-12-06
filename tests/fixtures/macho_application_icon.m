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
- (id)firstObject;
@end

@interface NSBitmapImageRep : NSObject
- (long)pixelsWide;
- (long)pixelsHigh;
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

static int has_pixel(NSImage* image, struct RGB color)
{
    NSBitmapImageRep* bitmap = [[image representations] firstObject];
    if (![bitmap isKindOfClass:[NSBitmapImageRep class]] || [bitmap pixelsWide] != 16 ||
        [bitmap pixelsHigh] != 16 ||
        ([bitmap samplesPerPixel] != 3 && [bitmap samplesPerPixel] != 4))
    {
        return 0;
    }
    unsigned long pixel[4] = {0};
    [bitmap getPixel:pixel atX:7 y:11];
    return pixel[0] == color.red && pixel[1] == color.green && pixel[2] == color.blue &&
           ([bitmap samplesPerPixel] == 3 || pixel[3] == 255);
}

int main(int argc, const char* argv[])
{
    if (argc < 2 || ![NSImageNameApplicationIcon isKindOfClass:[NSString class]] ||
        ![NSImageNameApplicationIcon isEqualToString:@"NSApplicationIcon"])
    {
        return 1;
    }
    NSApplication* application = [NSApplication sharedApplication];
    NSImage* named = [NSImage imageNamed:NSImageNameApplicationIcon];
    NSString* expected = [NSString stringWithUTF8String:argv[1]];
    if ([expected isEqualToString:@"missing"])
    {
        return named ? 2 : 0;
    }
    const struct RGB red = {255, 0, 0}, green = {0, 255, 0}, blue = {0, 0, 255};
    const struct RGB color = [expected isEqualToString:@"red"] ? red : green;
    if (argc != 3 || !has_pixel(named, color) ||
        !has_pixel([application applicationIconImage], color))
    {
        return 3;
    }
    NSImage* replacement =
        [[NSImage alloc] initWithContentsOfFile:[NSString stringWithUTF8String:argv[2]]];
    if (!has_pixel(replacement, blue))
    {
        return 4;
    }
    [application setApplicationIconImage:replacement];
    NSImage* after = [NSImage imageNamed:NSImageNameApplicationIcon];
    return after == named && has_pixel(after, color) &&
                   has_pixel([application applicationIconImage], blue)
               ? 0
               : 5;
}
