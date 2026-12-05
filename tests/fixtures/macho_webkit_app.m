// SPDX-License-Identifier: GPL-3.0-or-later
typedef signed char BOOL;
typedef struct
{
    double x, y;
} Point;
typedef struct
{
    double width, height;
} Size;
typedef struct
{
    Point origin;
    Size size;
} Rect;

__attribute__((objc_root_class))
@interface NSObject
{
    Class isa;
}
+ (instancetype)alloc;
+ (instancetype)new;
@end
@interface NSString : NSObject
- (BOOL)isEqualToString:(NSString*)other;
@end
@interface NSArray : NSObject
- (unsigned long)count;
- (id)objectAtIndex:(unsigned long)index;
@end
@interface NSData : NSObject
+ (instancetype)dataWithBytes:(const void*)bytes length:(unsigned long)length;
@end
@interface NSURL : NSObject
+ (instancetype)URLWithString:(NSString*)text;
@end
@interface NSDate : NSObject
+ (instancetype)dateWithTimeIntervalSinceNow:(double)seconds;
@end
@interface NSError : NSObject
@end
@interface NSRunLoop : NSObject
+ (instancetype)currentRunLoop;
- (void)runUntilDate:(NSDate*)date;
@end
@interface NSApplication : NSObject
+ (instancetype)sharedApplication;
@end

@class NSWindow;
@interface NSView : NSObject
- (instancetype)initWithFrame:(Rect)rect;
- (NSArray*)subviews;
- (NSWindow*)window;
@end
@interface NSScrollView : NSView
- (id)documentView;
@end
@interface NSTextView : NSView
- (NSString*)string;
- (BOOL)isEditable;
@end
@interface NSWindow : NSObject
- (instancetype)initWithContentRect:(Rect)rect
                          styleMask:(unsigned long)style
                            backing:(unsigned long)backing
                              defer:(BOOL)defer;
- (void)setReleasedWhenClosed:(BOOL)flag;
- (void)setContentView:(NSView*)view;
- (void)orderFront:(id)sender;
- (BOOL)isVisible;
- (BOOL)makeFirstResponder:(id)responder;
- (void)close;
@end

@interface WKUserScript : NSObject
- (instancetype)initWithSource:(NSString*)source
                 injectionTime:(long)time
              forMainFrameOnly:(BOOL)main;
@end
@interface WKUserContentController : NSObject
- (void)addUserScript:(WKUserScript*)script;
- (void)addContentRuleList:(id)rule;
- (NSArray*)userScripts;
@end
@interface WKWebViewConfiguration : NSObject
@property(nonatomic, strong) WKUserContentController* userContentController;
@end
@interface WKContentRuleListStore : NSObject
+ (instancetype)defaultStore;
- (void)compileContentRuleListForIdentifier:(NSString*)identifier
                     encodedContentRuleList:(NSString*)encoded
                          completionHandler:(void (^)(id, NSError*))completion;
@end
@interface WKWebView : NSView
- (instancetype)initWithFrame:(Rect)rect configuration:(WKWebViewConfiguration*)configuration;
- (WKWebViewConfiguration*)configuration;
- (void)setNavigationDelegate:(id)delegate;
- (id)loadHTMLString:(NSString*)html baseURL:(NSURL*)url;
- (id)loadData:(NSData*)data
                 MIMEType:(NSString*)type
    characterEncodingName:(NSString*)encoding
                  baseURL:(NSURL*)url;
- (void)stopLoading;
@end

@interface WebPreferences : NSObject
- (instancetype)initWithIdentifier:(NSString*)identifier;
- (void)setJavaScriptEnabled:(BOOL)enabled;
@end
@interface WebView : NSView
- (void)setPreferences:(WebPreferences*)preferences;
- (void)setFrameLoadDelegate:(id)delegate;
- (id)mainFrame;
@end
@interface NSObject (WebFrameMessages)
- (id)parentFrame;
- (void)loadData:(NSData*)data
            MIMEType:(NSString*)type
    textEncodingName:(NSString*)encoding
             baseURL:(NSURL*)url;
@end

@interface NotesDelegate : NSObject
@property(nonatomic, strong) id finished;
@property(nonatomic, strong) id failed;
@property(nonatomic, strong) id frame;
@end
@implementation NotesDelegate
- (void)webView:(WKWebView*)view didFinishNavigation:(id)navigation
{
    (void)view;
    self.finished = navigation;
}
- (void)webView:(WKWebView*)view didFailNavigation:(id)navigation withError:(NSError*)error
{
    (void)view;
    if (error)
    {
        self.failed = navigation;
    }
}
- (void)webView:(WebView*)view didFinishLoadForFrame:(id)frame
{
    (void)view;
    self.frame = frame;
}
@end

static void service_run_loop(void)
{
    [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.05]];
}

static BOOL displays_text(NSView* view, NSString* expected)
{
    NSArray* children = view.subviews;
    if (children.count != 1)
    {
        return 0;
    }
    NSScrollView* scroll = [children objectAtIndex:0];
    NSTextView* text = [scroll documentView];
    return ![text isEditable] && view.window && text.window == view.window &&
           [[text string] isEqualToString:expected];
}

static int modern_notes(NSWindow* window, Rect rect, NotesDelegate* delegate)
{
    WKWebViewConfiguration* configuration = [WKWebViewConfiguration new];
    WKUserContentController* controller = [WKUserContentController new];
    WKUserScript* script = [[WKUserScript alloc] initWithSource:@"document.write('BAD')"
                                                  injectionTime:1
                                               forMainFrameOnly:1];
    [controller addUserScript:script];
    configuration.userContentController = controller;
    WKWebView* view = [[WKWebView alloc] initWithFrame:rect configuration:configuration];
    [view setNavigationDelegate:delegate];
    [window setContentView:view];
    [window orderFront:0];
    if ([view configuration].userContentController != controller ||
        [[controller userScripts] objectAtIndex:0] != script || ![window isVisible])
    {
        return 1;
    }

    WKContentRuleListStore* store = [WKContentRuleListStore defaultStore];
    __block int rules = 0;
    [store
        compileContentRuleListForIdentifier:@"fixture"
                     encodedContentRuleList:
                         @"[{\"trigger\":{\"url-filter\":\".*\"},\"action\":{\"type\":\"block\"}}]"
                          completionHandler:^(id rule, NSError* error) {
                            if (rule && !error)
                            {
                                [controller addContentRuleList:rule];
                                ++rules;
                            }
                          }];
    [store compileContentRuleListForIdentifier:@"fixture-unsupported"
                        encodedContentRuleList:@"[]"
                             completionHandler:^(id rule, NSError* error) {
                               if (!rule && error)
                               {
                                   ++rules;
                               }
                             }];
    if (rules)
    {
        return 2;
    }
    service_run_loop();
    if (rules != 2)
    {
        return 3;
    }

    id navigation =
        [view loadHTMLString:@"<!DOCTYPE html SYSTEM 'file:///nonexistent.dtd'>"
                             @"<head><title>Hidden</title></head><h1>Release &amp; notes</h1>"
                             @"<script>BAD</script><p>New <b>features</b>.</p>"
                             @"<img src='file:///nonexistent.png'><ul><li>One</li></ul>"
                     baseURL:[NSURL URLWithString:@"https://example.invalid/"]];
    if (!navigation || delegate.finished)
    {
        return 4;
    }
    service_run_loop();
    if (delegate.finished != navigation ||
        !displays_text(view, @"Release & notes\nNew features.\n- One"))
    {
        return 5;
    }

    const char sample[] = "Plain text";
    NSData* data = [NSData dataWithBytes:sample length:sizeof(sample) - 1];
    id rejected = [view loadData:data
                        MIMEType:@"image/png"
           characterEncodingName:@"utf-8"
                         baseURL:0];
    service_run_loop();
    if (!rejected || delegate.failed != rejected)
    {
        return 6;
    }
    id canceled = [view loadData:data
                        MIMEType:@"text/plain"
           characterEncodingName:@"utf-8"
                         baseURL:0];
    [view stopLoading];
    service_run_loop();
    if (!canceled || delegate.finished == canceled || delegate.finished != navigation ||
        !displays_text(view, @"Release & notes\nNew features.\n- One"))
    {
        return 7;
    }
    id plain = [view loadData:data MIMEType:@"text/plain" characterEncodingName:@"utf-8" baseURL:0];
    service_run_loop();
    return delegate.finished == plain && displays_text(view, @"Plain text") ? 0 : 8;
}

int main(void)
{
    [NSApplication sharedApplication];
    const Rect rect = {{80, 80}, {420, 260}};
    NSWindow* window = [[NSWindow alloc] initWithContentRect:rect styleMask:3 backing:2 defer:0];
    [window setReleasedWhenClosed:0];
    NotesDelegate* delegate = [NotesDelegate new];
    const int result = modern_notes(window, rect, delegate);
    if (result)
    {
        return result;
    }
    WebView* legacy = [[WebView alloc] initWithFrame:rect];
    WebPreferences* preferences = [[WebPreferences alloc] initWithIdentifier:@"fixture"];
    [preferences setJavaScriptEnabled:0];
    [legacy setPreferences:preferences];
    [legacy setFrameLoadDelegate:delegate];
    [window makeFirstResponder:window];
    [window setContentView:legacy];
    const char html[] = "<div>Legacy &lt;notes&gt;</div>";
    id frame = [legacy mainFrame];
    [frame loadData:[NSData dataWithBytes:html length:sizeof(html) - 1]
                MIMEType:@"text/html"
        textEncodingName:@"UTF-8"
                 baseURL:0];
    service_run_loop();
    const BOOL valid = frame && frame == delegate.frame && ![frame parentFrame] &&
                       displays_text(legacy, @"Legacy <notes>");
    [window makeFirstResponder:window];
    [window close];
    return valid && ![window isVisible] ? 0 : 9;
}
