// SPDX-License-Identifier: GPL-3.0-or-later
// WKUserScript and WKWebViewConfiguration adapted from Darling.
/*
 This file is part of Darling.

 Copyright (C) 2017 Lubos Dolezel

 Darling is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.

 Darling is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with Darling.  If not, see <http://www.gnu.org/licenses/>.
*/
#import <AppKit/AppKit.h>
#import <objc/blocks_runtime.h>

#include "webkit_notes.h"

@interface WKUserScript : NSObject <NSCopying>
@property(nonatomic, readonly, copy) NSString* source;
@property(nonatomic, readonly) NSInteger injectionTime;
@property(nonatomic, readonly, getter=isForMainFrameOnly) BOOL forMainFrameOnly;
- (instancetype)initWithSource:(NSString*)source
                 injectionTime:(NSInteger)time
              forMainFrameOnly:(BOOL)mainFrameOnly;
@end

@implementation WKUserScript
- (instancetype)initWithSource:(NSString*)source
                 injectionTime:(NSInteger)time
              forMainFrameOnly:(BOOL)mainFrameOnly
{
    if ((self = [super init]))
    {
        _source = [source copy];
        _injectionTime = time;
        _forMainFrameOnly = mainFrameOnly;
    }
    return self;
}

- (id)copyWithZone:(NSZone*)zone
{
    (void)zone;
    return self;
}
@end

@interface WKContentRuleList : NSObject
@end
@implementation WKContentRuleList
@end

@interface WKUserContentController : NSObject
- (void)addUserScript:(WKUserScript*)script;
- (void)addContentRuleList:(WKContentRuleList*)rules;
@property(nonatomic, readonly, copy) NSArray* userScripts;
@end
@implementation WKUserContentController
{
    NSMutableArray* _scripts;
}
- (instancetype)init
{
    if ((self = [super init]))
    {
        _scripts = [NSMutableArray new];
    }
    return self;
}
- (void)addUserScript:(WKUserScript*)script
{
    if (script)
    {
        [_scripts addObject:script];
    }
}
- (NSArray*)userScripts
{
    return [_scripts copy];
}
- (void)addContentRuleList:(WKContentRuleList*)rules
{
    // The block-all policy is intrinsic to the renderer.
    (void)rules;
}
@end

@interface WKPreferences : NSObject
@property(nonatomic, getter=isJavaScriptEnabled) BOOL javaScriptEnabled;
@property(nonatomic) BOOL javaScriptCanOpenWindowsAutomatically;
@end
@implementation WKPreferences
@end

@interface WKWebViewConfiguration : NSObject <NSCopying>
@property(nonatomic, strong) WKPreferences* preferences;
@property(nonatomic, strong) WKUserContentController* userContentController;
@end
@implementation WKWebViewConfiguration
- (instancetype)init
{
    if ((self = [super init]))
    {
        _preferences = [WKPreferences new];
        _userContentController = [WKUserContentController new];
    }
    return self;
}
- (id)copyWithZone:(NSZone*)zone
{
    WKWebViewConfiguration* copy = [[[self class] allocWithZone:zone] init];
    copy.preferences = self.preferences;
    copy.userContentController = self.userContentController;
    return copy;
}
@end

static NSError* notes_error(void)
{
    return [NSError
        errorWithDomain:@"WKErrorDomain"
                   code:1
               userInfo:@{NSLocalizedDescriptionKey : @"Unsupported release notes content"}];
}

typedef void (^RuleCompletion)(WKContentRuleList*, NSError*);

@interface LogicCompatRuleResult : NSObject
- (instancetype)initWithCompletion:(__unsafe_unretained RuleCompletion)completion
                          blockAll:(BOOL)blockAll;
- (void)deliver:(id)unused;
@end
@implementation LogicCompatRuleResult
{
    void* _completion;
    BOOL _blockAll;
}
- (instancetype)initWithCompletion:(__unsafe_unretained RuleCompletion)completion
                          blockAll:(BOOL)blockAll
{
    if ((self = [super init]))
    {
        // The timed performer retains ordinary objects, so give it an owner
        // for the copied guest block rather than passing the block itself.
        _completion = _Block_copy((__bridge const void*)completion);
        _blockAll = blockAll;
    }
    return self;
}
- (void)dealloc
{
    _Block_release(_completion);
}
- (void)deliver:(id)unused
{
    (void)unused;
    __unsafe_unretained RuleCompletion completion = (__bridge RuleCompletion)_completion;
    completion(_blockAll ? [WKContentRuleList new] : nil, _blockAll ? nil : notes_error());
}
@end

@interface WKContentRuleListStore : NSObject
+ (instancetype)defaultStore;
- (void)compileContentRuleListForIdentifier:(NSString*)identifier
                     encodedContentRuleList:(NSString*)encoded
                          completionHandler:(__unsafe_unretained RuleCompletion)completion;
@end
@implementation WKContentRuleListStore
+ (instancetype)defaultStore
{
    return [self new];
}
- (void)compileContentRuleListForIdentifier:(NSString*)identifier
                     encodedContentRuleList:(NSString*)encoded
                          completionHandler:(__unsafe_unretained RuleCompletion)completion
{
    if (!completion)
    {
        return;
    }
    id rules = nil;
    if (identifier.length && encoded.length && encoded.length <= 1024)
    {
        NSData* data = [encoded dataUsingEncoding:NSUTF8StringEncoding];
        if (data)
        {
            rules = [NSJSONSerialization JSONObjectWithData:data options:0 error:NULL];
        }
    }
    const BOOL blockAll = [rules
        isEqual:@[ @{@"trigger" : @{@"url-filter" : @".*"}, @"action" : @{@"type" : @"block"}} ]];
    LogicCompatRuleResult* delivery = [[LogicCompatRuleResult alloc] initWithCompletion:completion
                                                                               blockAll:blockAll];
    [delivery performSelector:@selector(deliver:) withObject:nil afterDelay:0];
}
@end

@interface WKNavigation : NSObject
@property(nonatomic, copy) NSString* text;
@end
@implementation WKNavigation
@end

static void append_notes(void* context, const char* text, size_t length)
{
    [(__bridge NSMutableData*)context appendBytes:text length:length];
}

static NSString* text_from_data(NSData* data, NSString* type, NSString* encoding)
{
    if (!data || data.length > logic_notes_input_limit ||
        (encoding && [encoding caseInsensitiveCompare:@"utf-8"] != NSOrderedSame))
    {
        return nil;
    }
    if ([type caseInsensitiveCompare:@"text/html"] == NSOrderedSame && type)
    {
        NSMutableData* text = [NSMutableData data];
        if (!logic_compat_extract_html_notes(data.bytes, data.length, append_notes,
                                             (__bridge void*)text))
        {
            return nil;
        }
        data = text;
    }
    else if (!type || [type caseInsensitiveCompare:@"text/plain"] != NSOrderedSame)
    {
        return nil;
    }
    return [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding];
}

static NSString* text_from_html(NSString* html)
{
    return html.length <= logic_notes_input_limit
               ? text_from_data([html dataUsingEncoding:NSUTF8StringEncoding], @"text/html", nil)
               : nil;
}

@interface LogicCompatWebNotesView : NSView
- (WKNavigation*)queueNotes:(NSString*)text;
- (void)finishNotes:(WKNavigation*)navigation;
- (void)cancelNotes;
@property(nonatomic) BOOL drawsBackground;
@end
@implementation LogicCompatWebNotesView
{
    WKNavigation* _pending;
    NSTextView* _textView;
    NSScrollView* _scrollView;
    NSTextStorage* _textStorage;
}
- (instancetype)initWithFrame:(NSRect)frame
{
    if ((self = [super initWithFrame:frame]))
    {
        _drawsBackground = YES;
    }
    return self;
}
- (void)setDrawsBackground:(BOOL)drawsBackground
{
    _drawsBackground = drawsBackground;
    _scrollView.drawsBackground = drawsBackground;
    _textView.drawsBackground = drawsBackground;
}
- (void)displayNotes:(NSString*)text
{
    if (!_textView)
    {
        _scrollView = [[NSScrollView alloc] initWithFrame:self.bounds];
        _scrollView.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
        _scrollView.hasVerticalScroller = YES;
        const NSSize viewport = _scrollView.contentSize;
        NSTextContainer* container =
            [[NSTextContainer alloc] initWithContainerSize:NSMakeSize(viewport.width, 1e7)];
        NSLayoutManager* layout = [NSLayoutManager new];
        [layout addTextContainer:container];
        // Own the text network here so GNUstep can tear it down with the view.
        _textStorage = [NSTextStorage new];
        [_textStorage addLayoutManager:layout];
        _textView = [[NSTextView alloc] initWithFrame:(NSRect){NSZeroPoint, viewport}
                                        textContainer:container];
        _textView.editable = NO;
        _textView.richText = NO;
        _textView.horizontallyResizable = NO;
        _textView.verticallyResizable = YES;
        _textView.autoresizingMask = NSViewWidthSizable;
        _textView.textContainer.widthTracksTextView = YES;
        _textView.textContainerInset = NSMakeSize(8, 8);
        _scrollView.documentView = _textView;
        self.drawsBackground = _drawsBackground;
        [self addSubview:_scrollView];
    }
    _textView.string = text;
    [_scrollView.contentView scrollToPoint:NSZeroPoint];
}
- (WKNavigation*)queueNotes:(NSString*)text
{
    [self cancelNotes];
    WKNavigation* navigation = [WKNavigation new];
    navigation.text = text;
    _pending = navigation;
    [self performSelector:@selector(commitNotes:) withObject:navigation afterDelay:0];
    return navigation;
}
- (void)commitNotes:(WKNavigation*)navigation
{
    if (_pending == navigation)
    {
        _pending = nil;
        if (navigation.text)
        {
            [self displayNotes:navigation.text];
        }
        [self finishNotes:navigation];
    }
}
- (void)finishNotes:(WKNavigation*)navigation
{
    (void)navigation;
}
- (void)cancelNotes
{
    if (_pending)
    {
        [NSObject cancelPreviousPerformRequestsWithTarget:self
                                                 selector:@selector(commitNotes:)
                                                   object:_pending];
        _pending = nil;
    }
}
@end

@class WKWebView;
@protocol LogicCompatWKNavigationDelegate <NSObject>
@optional
- (void)webView:(WKWebView*)view didFinishNavigation:(WKNavigation*)navigation;
- (void)webView:(WKWebView*)view
    didFailNavigation:(WKNavigation*)navigation
            withError:(NSError*)error;
@end
@interface WKWebView : LogicCompatWebNotesView
@property(nonatomic, readonly, copy) WKWebViewConfiguration* configuration;
@property(nonatomic, weak) id<LogicCompatWKNavigationDelegate> navigationDelegate;
- (instancetype)initWithFrame:(NSRect)frame configuration:(WKWebViewConfiguration*)configuration;
@end
@implementation WKWebView
{
    WKWebViewConfiguration* _configuration;
}
- (instancetype)initWithFrame:(NSRect)frame configuration:(WKWebViewConfiguration*)configuration
{
    if ((self = [super initWithFrame:frame]))
    {
        _configuration = configuration ? [configuration copy] : [WKWebViewConfiguration new];
    }
    return self;
}
- (instancetype)initWithFrame:(NSRect)frame
{
    return [self initWithFrame:frame configuration:nil];
}
- (WKWebViewConfiguration*)configuration
{
    return [_configuration copy];
}
- (WKNavigation*)loadHTMLString:(NSString*)html baseURL:(NSURL*)url
{
    (void)url;
    return [self queueNotes:text_from_html(html)];
}
- (WKNavigation*)loadData:(NSData*)data
                 MIMEType:(NSString*)type
    characterEncodingName:(NSString*)encoding
                  baseURL:(NSURL*)url
{
    (void)url;
    return [self queueNotes:text_from_data(data, type, encoding)];
}
- (void)_setDrawsBackground:(BOOL)drawsBackground
{
    self.drawsBackground = drawsBackground;
}
- (void)stopLoading
{
    [self cancelNotes];
}
- (void)finishNotes:(WKNavigation*)navigation
{
    id<LogicCompatWKNavigationDelegate> delegate = self.navigationDelegate;
    if (navigation.text)
    {
        if ([delegate respondsToSelector:@selector(webView:didFinishNavigation:)])
        {
            [delegate webView:self didFinishNavigation:navigation];
        }
    }
    else if ([delegate respondsToSelector:@selector(webView:didFailNavigation:withError:)])
    {
        [delegate webView:self didFailNavigation:navigation withError:notes_error()];
    }
}
@end

@interface WebPreferences : NSObject
@property(nonatomic) BOOL autosaves;
@property(nonatomic, getter=isJavaScriptEnabled) BOOL javaScriptEnabled;
@property(nonatomic, getter=isJavaEnabled) BOOL javaEnabled;
@property(nonatomic) BOOL plugInsEnabled;
@property(nonatomic) BOOL loadsImagesAutomatically;
@property(nonatomic) BOOL allowsAnimatedImages;
@property(nonatomic) BOOL allowsAnimatedImageLooping;
@property(nonatomic) BOOL userStyleSheetEnabled;
@property(nonatomic, copy) NSURL* userStyleSheetLocation;
@property(nonatomic, copy) NSString* standardFontFamily;
@property(nonatomic) int defaultFontSize;
- (instancetype)initWithIdentifier:(NSString*)identifier;
@end
@implementation WebPreferences
- (instancetype)initWithIdentifier:(NSString*)identifier
{
    (void)identifier;
    return [self init];
}
@end

@class WebView;
@interface WebFrame : NSObject
@property(nonatomic, weak) WebView* webView;
@end
@protocol LogicCompatWebFrameLoadDelegate <NSObject>
@optional
- (void)webView:(WebView*)view didFinishLoadForFrame:(WebFrame*)frame;
- (void)webView:(WebView*)view didFailLoadWithError:(NSError*)error forFrame:(WebFrame*)frame;
@end
@interface WebView : LogicCompatWebNotesView
@property(nonatomic, strong) WebPreferences* preferences;
@property(nonatomic, weak) id policyDelegate;
@property(nonatomic, weak) id UIDelegate;
@property(nonatomic, weak) id<LogicCompatWebFrameLoadDelegate> frameLoadDelegate;
@property(nonatomic, readonly) WebFrame* mainFrame;
@end
@implementation WebFrame
- (WebFrame*)parentFrame
{
    return nil;
}
- (void)loadHTMLString:(NSString*)html baseURL:(NSURL*)url
{
    (void)url;
    [self.webView queueNotes:text_from_html(html)];
}
- (void)loadData:(NSData*)data
            MIMEType:(NSString*)type
    textEncodingName:(NSString*)encoding
             baseURL:(NSURL*)url
{
    (void)url;
    [self.webView queueNotes:text_from_data(data, type, encoding)];
}
@end
@implementation WebView
- (instancetype)initWithFrame:(NSRect)frame
{
    if ((self = [super initWithFrame:frame]))
    {
        _preferences = [WebPreferences new];
        _mainFrame = [WebFrame new];
        _mainFrame.webView = self;
    }
    return self;
}
- (void)stopLoading:(id)sender
{
    (void)sender;
    [self cancelNotes];
}
- (void)finishNotes:(WKNavigation*)navigation
{
    id<LogicCompatWebFrameLoadDelegate> delegate = self.frameLoadDelegate;
    if (navigation.text)
    {
        if ([delegate respondsToSelector:@selector(webView:didFinishLoadForFrame:)])
        {
            [delegate webView:self didFinishLoadForFrame:self.mainFrame];
        }
    }
    else if ([delegate respondsToSelector:@selector(webView:didFailLoadWithError:forFrame:)])
    {
        [delegate webView:self didFailLoadWithError:notes_error() forFrame:self.mainFrame];
    }
}
@end
