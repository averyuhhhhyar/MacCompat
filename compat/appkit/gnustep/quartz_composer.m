// SPDX-License-Identifier: GPL-3.0-or-later
#import <AppKit/NSView.h>
#import <Foundation/NSObjCRuntime.h>

// An archived empty QCView can participate in the view hierarchy. Composition
// playback requires a renderer that MacCompat does not provide.
@interface QCView : NSView
- (BOOL)loadCompositionFromFile:(NSString*)path;
- (BOOL)startRendering;
- (BOOL)isRendering;
@end

@implementation QCView
- (BOOL)loadCompositionFromFile:(NSString*)path
{
    (void)path;
    NSLog(@"QCView: Quartz Composer composition loading is unavailable");
    return NO;
}

- (BOOL)startRendering
{
    NSLog(@"QCView: Quartz Composer rendering is unavailable");
    return NO;
}

- (BOOL)isRendering
{
    return NO;
}
@end
