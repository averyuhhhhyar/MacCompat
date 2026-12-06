// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// The Intel guest's declarations for building the example on Linux without an Apple SDK.
typedef signed char BOOL;
#define YES ((BOOL)1)
#define NO ((BOOL)0)
#define nil ((id)0)

typedef struct
{
    double x, y;
} NSPoint;
typedef struct
{
    double width, height;
} NSSize;
typedef struct
{
    NSPoint origin;
    NSSize size;
} NSRect;

static inline NSRect NSMakeRect(double x, double y, double width, double height)
{
    return (NSRect){{x, y}, {width, height}};
}

enum
{
    NSWindowStyleMaskTitled = 1,
    NSWindowStyleMaskClosable = 2,
    NSWindowStyleMaskMiniaturizable = 4,
    NSBackingStoreBuffered = 2,
    NSApplicationActivationPolicyRegular = 0
};

@class NSString, NSNotification, NSApplication;
__attribute__((objc_root_class))
@interface NSObject
{
    Class isa;
}
+ (instancetype)alloc;
- (instancetype)init;
@end

@protocol NSApplicationDelegate
@optional
- (void)applicationDidFinishLaunching:(NSNotification*)notification;
- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication*)application;
@end

@interface NSApplication : NSObject
+ (instancetype)sharedApplication;
- (void)setDelegate:(id<NSApplicationDelegate>)delegate;
- (BOOL)setActivationPolicy:(long)policy;
- (void)run;
@end

@interface NSView : NSObject
- (void)addSubview:(NSView*)view;
@end

@interface NSWindow : NSObject
- (instancetype)initWithContentRect:(NSRect)rect
                          styleMask:(unsigned long)mask
                            backing:(unsigned long)backing
                              defer:(BOOL)defer;
- (void)setReleasedWhenClosed:(BOOL)release;
- (void)setTitle:(NSString*)title;
- (NSView*)contentView;
- (void)makeKeyAndOrderFront:(id)sender;
@end

@interface NSButton : NSView
- (instancetype)initWithFrame:(NSRect)frame;
- (void)setTitle:(NSString*)title;
- (void)setTarget:(id)target;
- (void)setAction:(SEL)action;
@end

@interface NSAlert : NSObject
- (void)setMessageText:(NSString*)message;
- (void)setInformativeText:(NSString*)text;
- (NSButton*)addButtonWithTitle:(NSString*)title;
- (NSString*)messageText;
- (long)runModal;
@end

@class NSLayoutManager, NSTextStorage, NSTextView;

@interface NSTextContainer : NSObject
- (NSTextView*)textView;
- (void)replaceLayoutManager:(NSLayoutManager*)manager;
@end

@interface NSLayoutManager : NSObject
- (void)textContainerChangedTextView:(NSTextContainer*)container;
@end

@interface NSTextView : NSView
- (instancetype)initWithFrame:(NSRect)frame;
- (NSTextContainer*)textContainer;
- (NSTextStorage*)textStorage;
@end

extern void NSLog(NSString* format, ...);
