// SPDX-License-Identifier: GPL-3.0-or-later
// SDK-free application started through NSApplicationMain and a main nib.
// The delegate terminates the application only if every check holds, so a
// failed check leaves NSApplicationMain to return a failure status.

typedef signed char BOOL;
#define nil ((id)0)

__attribute__((objc_root_class))
@interface NSObject
{
    Class isa;
}
- (instancetype)init;
@end

typedef struct
{
    unsigned long location;
    unsigned long length;
} NSRange;

@interface NSArray : NSObject
- (unsigned long)count;
- (id)objectAtIndex:(unsigned long)index;
- (NSArray*)subarrayWithRange:(NSRange)range;
@end

@interface NSString : NSObject
+ (NSString*)pathWithComponents:(NSArray*)components;
- (NSArray*)pathComponents;
- (const char*)UTF8String;
@end

@interface NSBundle : NSObject
+ (NSBundle*)mainBundle;
- (NSString*)bundlePath;
@end

@interface NSNotification : NSObject
- (id)object;
@end

@interface NSWorkspace : NSObject
+ (NSWorkspace*)sharedWorkspace;
- (BOOL)launchApplication:(NSString*)path;
@end

@interface NSApplication : NSObject
+ (NSApplication*)sharedApplication;
- (id)delegate;
- (void)run;
- (void)terminate:(id)sender;
@end

extern NSApplication* NSApp;
extern int NSApplicationMain(int argc, const char** argv);
extern void exit(int) __attribute__((noreturn));

// Selected by NSPrincipalClass in one test variant.
@interface FixtureApplication : NSApplication
@end

static BOOL principal_ran;

@implementation FixtureApplication
- (void)run
{
    principal_ran = NSApp == self;
    [super run];
}
@end

@interface FixtureHelper : NSObject
@property(nonatomic) long awakened;
@end

@interface FixtureDelegate : NSObject
@property(nonatomic, strong) FixtureHelper* helper;
@end

static long stage;

static BOOL same(const char* left, const char* right)
{
    while (*left && *left == *right)
    {
        ++left;
        ++right;
    }
    return *left == *right;
}

@implementation FixtureHelper
- (void)awakeFromNib
{
    self.awakened += 1;
}
@end

@implementation FixtureDelegate
- (void)applicationWillFinishLaunching:(NSNotification*)notification
{
    if (stage == 0 && [notification object] == NSApp)
    {
        stage = 1;
    }
}

- (void)applicationDidFinishLaunching:(NSNotification*)notification
{
    NSApplication* application = [NSApplication sharedApplication];
    if (stage != 1 || application != NSApp || [notification object] != application ||
        [application delegate] != self || self.helper == nil || self.helper.awakened != 1)
    {
        return;
    }
    NSString* path = [[NSBundle mainBundle] bundlePath];
    NSArray* components = [path pathComponents];
    unsigned long count = [components count];
    if (count < 2 || !same([[components objectAtIndex:count - 1] UTF8String], "Fixture.app"))
    {
        return;
    }
    NSString* parent =
        [NSString pathWithComponents:[components subarrayWithRange:(NSRange){0, count - 1}]];
    if ([[parent pathComponents] count] != count - 1 ||
        [[NSWorkspace sharedWorkspace] launchApplication:parent])
    {
        return;
    }
    stage = 2;
    if (principal_ran)
    {
        // Distinguishes the custom principal class from plain NSApplication.
        exit(7);
    }
    [application terminate:nil];
}

- (unsigned long)applicationShouldTerminate:(NSApplication*)sender
{
    // Declines unless launch completed; 1 is NSTerminateNow.
    return sender == NSApp && stage == 2;
}
@end

int main(int argc, const char** argv)
{
    return NSApplicationMain(argc, argv);
}
