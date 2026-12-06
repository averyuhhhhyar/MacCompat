// SPDX-License-Identifier: GPL-3.0-or-later
#import "gnustep_support.h"
#import "image_file.h"

#import <AppKit/NSApplication.h>
#import <AppKit/NSImage.h>
#import <Foundation/Foundation.h>
#import <objc/runtime.h>

#include <logic_compat/corefoundation/cf_bundle.h>

const void* const logic_compat_application_icon_name = @"NSApplicationIcon";
static NSURL* application_bundle;

void logic_compat_appkit_set_icon_bundle(const char* path)
{
    @autoreleasepool
    {
        NSString* directory = path ? [NSString stringWithUTF8String:path] : nil;
        [application_bundle release];
        application_bundle = directory ? [[NSURL fileURLWithPath:directory] retain] : nil;
    }
}

static NSImage* bundle_icon(void)
{
    NSDictionary* metadata =
        [(NSDictionary*)logic_compat_cf_bundle_copy_info_dictionary_in_directory(application_bundle)
            autorelease];
    NSString* name = [metadata objectForKey:@"CFBundleIconFile"];
    if (![name isKindOfClass:[NSString class]] || ![name length] ||
        ![name isEqualToString:[name lastPathComponent]] || [name isEqualToString:@"."] ||
        [name isEqualToString:@".."] || [name rangeOfString:@"\0"].location != NSNotFound)
    {
        return nil;
    }
    if (![name pathExtension].length)
    {
        name = [name stringByAppendingPathExtension:@"icns"];
    }
    NSString* resources =
        [[application_bundle path] stringByAppendingPathComponent:@"Contents/Resources"];
    NSString* path =
        [[resources stringByAppendingPathComponent:name] stringByResolvingSymlinksInPath];
    if (![[path stringByDeletingLastPathComponent] isEqualToString:resources])
    {
        return nil;
    }
    NSData* data = logic_compat_read_image_file([NSURL fileURLWithPath:path]);
    NSArray* representations = logic_compat_image_representations(data, true);
    if (![representations count])
    {
        return nil;
    }
    NSImage* image = [[[NSImage alloc] init] autorelease];
    [image addRepresentations:representations];
    return image;
}

@implementation NSApplication (LogicCompatApplicationIcon)

+ (void)load
{
    // GNUstep calls this during sharedApplication. Keep its usual default icon
    // path when the guest doesn't supply a decodable macOS bundle resource.
    method_exchangeImplementations(
        class_getInstanceMethod(self, @selector(_loadAppIconImage)),
        class_getInstanceMethod(self, @selector(logicCompatLoadApplicationIcon)));
}

- (void)logicCompatLoadApplicationIcon
{
    NSImage* icon = application_bundle ? bundle_icon() : nil;
    if (!icon)
    {
        [self logicCompatLoadApplicationIcon];
        return;
    }
    NSString* name = (NSString*)logic_compat_application_icon_name;
    [(NSImage*)[NSImage imageNamed:name] setName:nil];
    [icon setName:name];
    [self setApplicationIconImage:icon];
}
@end
