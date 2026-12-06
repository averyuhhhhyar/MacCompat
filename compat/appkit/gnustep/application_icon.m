// SPDX-License-Identifier: GPL-3.0-or-later
#define _GNU_SOURCE

#import "gnustep_support.h"
#import "image_file.h"

#import <AppKit/NSApplication.h>
#import <AppKit/NSImage.h>
#import <Foundation/Foundation.h>
#import <objc/runtime.h>

#include <logic_compat/corefoundation/cf_bundle.h>

#include <fcntl.h>
#include <linux/openat2.h>
#include <sys/syscall.h>
#include <unistd.h>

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

static int open_beneath(int directory, const char* path, int flags)
{
    const struct open_how how = {
        .flags = flags,
        .resolve = RESOLVE_BENEATH | RESOLVE_NO_MAGICLINKS,
    };
    return (int)syscall(SYS_openat2, directory, path, &how, sizeof(how));
}

static NSData* read_bundle_icon(NSString* name)
{
    const char* bundle_path = [[application_bundle path] fileSystemRepresentation];
    const char* icon_name = [name fileSystemRepresentation];
    if (!bundle_path || !icon_name)
    {
        return nil;
    }
    const int directory_flags = O_PATH | O_DIRECTORY | O_CLOEXEC;
    const int bundle = open(bundle_path, directory_flags);
    if (bundle < 0)
    {
        return nil;
    }

    // Resolve Resources beneath the bundle, then resolve the icon beneath
    // Resources. If the kernel cannot enforce containment, use the default icon.
    const int resources = open_beneath(bundle, "Contents/Resources", directory_flags);
    close(bundle);
    if (resources < 0)
    {
        return nil;
    }
    const int icon = open_beneath(resources, icon_name, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    close(resources);
    if (icon < 0)
    {
        return nil;
    }
    NSData* data = logic_compat_read_image_descriptor(icon);
    close(icon);
    return data;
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
    NSData* data = read_bundle_icon(name);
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
