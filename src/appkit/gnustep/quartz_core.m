// SPDX-License-Identifier: GPL-3.0-or-later
// CAShapeLayer path/color ownership adapted from Darling's CAShapeLayer.m.
/*
 This file is part of Darling.

 Copyright (C) 2019 Lubos Dolezel

 Darling is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.

 Darling is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See
 the GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with Darling.  If not, see <http://www.gnu.org/licenses/>.
*/
#import <AppKit/AppKit.h>
#import <objc/runtime.h>

#include <math.h>
#include <time.h>

@interface CABasicAnimation : NSObject
@property(copy) NSString* keyPath;
@property(retain) id fromValue;
@property(retain) id toValue;
@property NSTimeInterval duration;
+ (instancetype)animationWithKeyPath:(NSString*)path;
@end

@implementation CABasicAnimation
+ (instancetype)animationWithKeyPath:(NSString*)path
{
    CABasicAnimation* animation = [[[self alloc] init] autorelease];
    animation.keyPath = path;
    return animation;
}

- (void)dealloc
{
    [_keyPath release];
    [_fromValue release];
    [_toValue release];
    [super dealloc];
}
@end

@class LogicCompatLayerView;

static double monotonic_seconds(void)
{
    struct timespec time;
    if (clock_gettime(CLOCK_MONOTONIC, &time) != 0)
    {
        return INFINITY;
    }
    return (double)time.tv_sec + (double)time.tv_nsec / 1e9;
}

static float unit_opacity(double value)
{
    return (float)fmin(1.0, fmax(0.0, value));
}

@interface CALayer : NSObject
{
    NSMutableArray<CALayer*>* _sublayers;
    CALayer* _superlayer;
    LogicCompatLayerView* _surface;
    double _fadeStart, _fadeEnd;
    float _fadeFrom, _fadeTo;
}
@property(nonatomic) float opacity;
+ (instancetype)layer;
- (void)addSublayer:(CALayer*)layer;
- (void)removeFromSuperlayer;
- (void)addAnimation:(CABasicAnimation*)animation forKey:(NSString*)key;
- (void)setRenderSurface:(LogicCompatLayerView*)surface;
- (void)layerChanged;
- (BOOL)animatingAtTime:(double)time;
- (void)drawAtTime:(double)time parentOpacity:(float)parentOpacity;
- (void)drawContentsWithOpacity:(float)opacity;
@end

@interface LogicCompatLayerView : NSView
{
    CALayer* _root;
    NSTimer* _timer;
}
@property(readonly) CALayer* root;
- (void)layerChanged;
@end

@implementation CALayer
+ (instancetype)layer
{
    return [[[self alloc] init] autorelease];
}

- (instancetype)init
{
    self = [super init];
    if (self)
    {
        _opacity = 1;
        _sublayers = [[NSMutableArray alloc] init];
    }
    return self;
}

- (void)dealloc
{
    for (CALayer* layer in _sublayers)
    {
        layer->_superlayer = nil;
    }
    [_sublayers release];
    [super dealloc];
}

- (void)setRenderSurface:(LogicCompatLayerView*)surface
{
    _surface = surface;
}

- (void)layerChanged
{
    [_surface layerChanged];
    [_superlayer layerChanged];
}

- (void)setOpacity:(float)opacity
{
    _opacity = unit_opacity(opacity);
    [self layerChanged];
}

- (void)addSublayer:(CALayer*)layer
{
    if (!layer || layer->_surface)
    {
        return;
    }
    for (CALayer* ancestor = self; ancestor; ancestor = ancestor->_superlayer)
    {
        if (ancestor == layer)
        {
            return;
        }
    }
    [layer retain];
    [layer removeFromSuperlayer];
    [_sublayers addObject:layer];
    layer->_superlayer = self;
    [layer release];
    [self layerChanged];
}

- (void)removeFromSuperlayer
{
    CALayer* parent = _superlayer;
    if (parent)
    {
        _superlayer = nil;
        [parent->_sublayers removeObjectIdenticalTo:self];
        [parent layerChanged];
    }
}

- (void)addAnimation:(CABasicAnimation*)animation forKey:(NSString*)key
{
    (void)key;
    if (![animation isKindOfClass:[CABasicAnimation class]] ||
        ![animation.keyPath isEqualToString:@"opacity"] ||
        ![animation.fromValue isKindOfClass:[NSNumber class]] ||
        ![animation.toValue isKindOfClass:[NSNumber class]] || !isfinite(animation.duration) ||
        animation.duration < 0)
    {
        NSLog(@"QuartzCore: only basic opacity animations with numeric endpoints are supported");
        return;
    }
    // Snapshot the animation parameters. Subsequent changes to the animation
    // object or the model opacity do not change the fade.
    const double start = monotonic_seconds();
    const double end = start + (animation.duration > 0 ? animation.duration : 0.25);
    if (!isfinite(end))
    {
        NSLog(@"QuartzCore: cannot schedule an opacity animation with this clock or duration");
        return;
    }
    _fadeStart = start;
    _fadeEnd = end;
    _fadeFrom = unit_opacity([animation.fromValue doubleValue]);
    _fadeTo = unit_opacity([animation.toValue doubleValue]);
    [self layerChanged];
}

- (BOOL)animatingAtTime:(double)time
{
    if (time < _fadeEnd)
    {
        return YES;
    }
    for (CALayer* layer in _sublayers)
    {
        if ([layer animatingAtTime:time])
        {
            return YES;
        }
    }
    return NO;
}

- (void)drawAtTime:(double)time parentOpacity:(float)parentOpacity
{
    float opacity = _opacity;
    if (time < _fadeEnd)
    {
        const double progress = (time - _fadeStart) / (_fadeEnd - _fadeStart);
        opacity = _fadeFrom + (_fadeTo - _fadeFrom) * progress;
    }
    opacity *= parentOpacity;
    if (opacity <= 0)
    {
        return;
    }
    [self drawContentsWithOpacity:opacity];
    for (CALayer* layer in _sublayers)
    {
        [layer drawAtTime:time parentOpacity:opacity];
    }
}

- (void)drawContentsWithOpacity:(float)opacity
{
    (void)opacity;
}
@end

@interface CAShapeLayer : CALayer
{
    NSBezierPath* _path;
    NSColor* _fillColor;
    NSColor* _strokeColor;
    CGFloat _lineWidth;
}
- (void)setPath:(const void*)path;
- (void)setFillColor:(const void*)color;
- (void)setStrokeColor:(const void*)color;
- (void)setLineWidth:(CGFloat)width;
@end

static void replace_color(NSColor** slot, NSColor* color)
{
    if (*slot != color)
    {
        [color retain];
        [*slot release];
        *slot = color;
    }
}

@implementation CAShapeLayer
- (instancetype)init
{
    self = [super init];
    if (self)
    {
        _fillColor = [[NSColor blackColor] retain];
        _lineWidth = 1;
    }
    return self;
}

- (void)dealloc
{
    [_path release];
    [_fillColor release];
    [_strokeColor release];
    [super dealloc];
}

- (void)setPath:(const void*)path
{
    NSBezierPath* copy = [(NSBezierPath*)path copy];
    [_path release];
    _path = copy;
    [self layerChanged];
}

- (void)setFillColor:(const void*)color
{
    replace_color(&_fillColor, (NSColor*)color);
    [self layerChanged];
}

- (void)setStrokeColor:(const void*)color
{
    replace_color(&_strokeColor, (NSColor*)color);
    [self layerChanged];
}

- (void)setLineWidth:(CGFloat)width
{
    _lineWidth = width;
    [self layerChanged];
}

- (void)drawContentsWithOpacity:(float)opacity
{
    if (_fillColor)
    {
        [[_fillColor colorWithAlphaComponent:opacity * [_fillColor alphaComponent]] setFill];
        [_path fill];
    }
    if (_strokeColor && _lineWidth > 0 && isfinite(_lineWidth))
    {
        [[_strokeColor colorWithAlphaComponent:opacity * [_strokeColor alphaComponent]] setStroke];
        [_path setLineWidth:_lineWidth];
        [_path stroke];
    }
}
@end

@implementation LogicCompatLayerView
@synthesize root = _root;

- (instancetype)initWithFrame:(NSRect)frame
{
    self = [super initWithFrame:frame];
    if (self)
    {
        _root = [[CALayer alloc] init];
        [_root setRenderSurface:self];
        [self setAutoresizingMask:NSViewWidthSizable | NSViewHeightSizable];
    }
    return self;
}

- (void)dealloc
{
    [_root setRenderSurface:nil];
    [_root release];
    [super dealloc];
}

- (NSView*)hitTest:(NSPoint)point
{
    (void)point;
    return nil;
}

- (void)drawRect:(NSRect)dirty
{
    (void)dirty;
    [NSGraphicsContext saveGraphicsState];
    [_root drawAtTime:monotonic_seconds() parentOpacity:1];
    [NSGraphicsContext restoreGraphicsState];
}

- (void)animationTick:(NSTimer*)timer
{
    (void)timer;
    [self layerChanged];
}

- (void)layerChanged
{
    [self setNeedsDisplay:YES];
    if ([self window] && [_root animatingAtTime:monotonic_seconds()])
    {
        if (!_timer)
        {
            _timer = [NSTimer scheduledTimerWithTimeInterval:1.0 / 60
                                                      target:self
                                                    selector:@selector(animationTick:)
                                                    userInfo:nil
                                                     repeats:YES];
        }
    }
    else
    {
        NSTimer* timer = _timer;
        _timer = nil;
        [timer invalidate];
    }
}

- (void)viewDidMoveToWindow
{
    [super viewDidMoveToWindow];
    [self layerChanged];
}
@end

@implementation NSView (LogicCompatLayers)
- (CALayer*)layer
{
    static char surfaceKey;
    LogicCompatLayerView* surface = objc_getAssociatedObject(self, &surfaceKey);
    if (!surface || [surface superview] != self)
    {
        surface = [[[LogicCompatLayerView alloc] initWithFrame:[self bounds]] autorelease];
        objc_setAssociatedObject(self, &surfaceKey, surface, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        [self addSubview:surface positioned:NSWindowAbove relativeTo:nil];
    }
    return [surface root];
}
@end
