// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <Foundation/Foundation.h>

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
    NSTitledWindowMask = 1,
    NSMiniaturizableWindowMask = 4,
    NSBackingStoreBuffered = 2,
    NSRightTextAlignment = 1,
    NSToggleButton = 2
};

@class NSMenu, NSButtonCell;
@interface NSApplication : NSObject
+ (instancetype)sharedApplication;
- (void)setDelegate:(id)delegate;
- (void)setMainMenu:(NSMenu*)menu;
- (void)run;
@end
extern NSApplication* NSApp;

@interface NSView : NSObject
- (instancetype)initWithFrame:(NSRect)frame;
- (void)addSubview:(NSView*)view;
@end

@interface NSWindow : NSObject
- (instancetype)initWithContentRect:(NSRect)frame
                          styleMask:(unsigned long)style
                            backing:(unsigned long)backing
                              defer:(BOOL)defer;
- (void)setInitialFirstResponder:(NSView*)view;
- (void)setDefaultButtonCell:(NSButtonCell*)cell;
- (NSView*)contentView;
- (void)setTitle:(NSString*)title;
- (void)center;
- (void)orderFront:(id)sender;
@end

@interface NSTextField : NSView
- (void)setEditable:(BOOL)editable;
- (void)setBezeled:(BOOL)bezeled;
- (void)setDrawsBackground:(BOOL)drawsBackground;
- (void)setAlignment:(long)alignment;
- (void)setStringValue:(NSString*)text;
@end

@interface NSButton : NSView
- (void)setButtonType:(unsigned long)type;
- (void)setTitle:(NSString*)title;
- (void)setTag:(long)tag;
- (long)tag;
- (void)setState:(long)state;
- (void)setAction:(SEL)action;
- (void)setTarget:(id)target;
- (void)setKeyEquivalent:(NSString*)key;
- (NSButtonCell*)cell;
@end

@protocol NSMenuItem
@end

@interface NSMenu : NSObject
- (id<NSMenuItem>)addItemWithTitle:(NSString*)title action:(SEL)action keyEquivalent:(NSString*)key;
- (void)setSubmenu:(NSMenu*)menu forItem:(id<NSMenuItem>)item;
@end
