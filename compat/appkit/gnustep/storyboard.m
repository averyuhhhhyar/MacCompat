// SPDX-License-Identifier: GPL-3.0-or-later
#define _GNU_SOURCE
#import "gnustep_support.h"
#import "storyboard_plist.h"

#import <AppKit/AppKit.h>
#import <GNUstepGUI/GSNibLoading.h>
#import <objc/runtime.h>

#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

static void require(BOOL condition, NSString* reason)
{
    if (!condition)
    {
        [NSException raise:NSInvalidUnarchiveOperationException format:@"%@", reason];
    }
}

static BOOL simple_name(id value)
{
    if (![value isKindOfClass:[NSString class]] || ![value length] || [value length] > 180)
    {
        return NO;
    }
    for (NSUInteger i = 0; i < [value length]; ++i)
    {
        unichar c = [value characterAtIndex:i];
        if (!(c >= 'a' && c <= 'z') && !(c >= 'A' && c <= 'Z') && !(c >= '0' && c <= '9') &&
            c != '_' && c != '-')
        {
            return NO;
        }
    }
    return YES;
}

static void close_fd(int* fd)
{
    if (*fd >= 0)
    {
        close(*fd);
    }
}

static int story_directory(const char* bundle_path, NSString* name)
{
    const int flags = O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW;
    int bundle __attribute__((cleanup(close_fd))) = open(bundle_path, flags);
    int contents __attribute__((cleanup(close_fd))) = openat(bundle, "Contents", flags);
    int resources __attribute__((cleanup(close_fd))) = openat(contents, "Resources", flags);
    require(resources >= 0, @"cannot open bundle resources");
    NSString* directory = [name stringByAppendingPathExtension:@"storyboardc"];
    for (NSString* localization in @[ @".", @"Base.lproj", @"en.lproj" ])
    {
        int parent __attribute__((cleanup(close_fd))) =
            openat(resources, localization.UTF8String, flags);
        if (parent < 0 && errno == ENOENT)
        {
            continue;
        }
        require(parent >= 0, @"invalid storyboard localization directory");
        int board = openat(parent, directory.UTF8String, flags);
        if (board >= 0)
        {
            return board;
        }
        require(errno == ENOENT, @"invalid storyboard directory");
    }
    return -1;
}

static NSData* read_resource(int directory, NSString* file, size_t maximum)
{
    int fd __attribute__((cleanup(close_fd))) =
        openat(directory, file.UTF8String, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    struct stat status;
    require(
        fd >= 0 && fstat(fd, &status) == 0 && S_ISREG(status.st_mode) && status.st_size > 0 &&
            (uint64_t)status.st_size <= maximum,
        [NSString stringWithFormat:@"missing, unsafe or oversized storyboard resource %@", file]);
    NSUInteger length = (NSUInteger)status.st_size;
    NSMutableData* data = [NSMutableData dataWithLength:length + 1];
    NSUInteger offset = 0;
    while (offset <= length)
    {
        ssize_t size = read(fd, (char*)data.mutableBytes + offset, length + 1 - offset);
        if (size < 0 && errno == EINTR)
        {
            continue;
        }
        require(size >= 0, @"error reading storyboard resource");
        if (!size)
        {
            break;
        }
        offset += size;
    }
    require(offset == length, @"storyboard resource changed while reading");
    [data setLength:length];
    require(logic_compat_valid_storyboard_plist(data),
            [NSString stringWithFormat:@"invalid binary storyboard resource %@", file]);
    return data;
}

static NSDictionary* dictionary(NSData* data)
{
    id value = [NSPropertyListSerialization propertyListWithData:data
                                                         options:NSPropertyListImmutable
                                                          format:NULL
                                                           error:NULL];
    require([value isKindOfClass:[NSDictionary class]], @"expected a storyboard dictionary");
    return value;
}

@interface NSKeyedUnarchiver (LogicCompatKeyedObject)
- (id)_decodeObject:(unsigned)index;
- (BOOL)replaceObject:(id)old withObject:(id)replacement;
@end

@interface LogicStoryboardCoder : NSKeyedUnarchiver
@property(nonatomic, copy) NSDictionary* externalObjects;
@property(nonatomic, retain) NSViewController* viewController;
@property(nonatomic, copy) NSString* viewNibName;
@property(nonatomic, copy) NSDictionary* viewExternalObjects;
@property(nonatomic, copy) NSDictionary* viewIdentifiers;
@end

@implementation LogicStoryboardCoder
{
    unsigned _depth;
}
- (id)_decodeObject:(unsigned)index
{
    require(_depth < 128, @"storyboard keyed object nesting limit");
    ++_depth;
    @try
    {
        return [super _decodeObject:index];
    }
    @finally
    {
        --_depth;
    }
}
- (void)dealloc
{
    [_externalObjects release];
    [_viewController release];
    [_viewNibName release];
    [_viewExternalObjects release];
    [_viewIdentifiers release];
    [super dealloc];
}
@end

@interface LogicStoryboardPlaceholder : NSObject
@property(nonatomic, retain) id target;
@end

@implementation LogicStoryboardPlaceholder
- (id)initWithCoder:(LogicStoryboardCoder*)coder
{
    self = [super init];
    if (self)
    {
        NSString* name = [coder decodeObjectForKey:@"NSExternalObjectPlaceholderIdentifier"];
        require(simple_name(name), @"invalid storyboard placeholder identifier");
        self.target = coder.externalObjects[name];
        require(_target != nil, @"unresolved storyboard placeholder");
    }
    return self;
}
- (id)nibInstantiate
{
    return _target;
}
- (void)dealloc
{
    [_target release];
    [super dealloc];
}
@end

@interface LogicStoryboardSwapper : NSClassSwapper
@end

@implementation LogicStoryboardSwapper
- (id)initWithCoder:(LogicStoryboardCoder*)coder
{
    NSString* name = [coder decodeObjectForKey:@"NSClassName"];
    NSString* base = [coder decodeObjectForKey:@"NSOriginalClassName"];
    Class wanted = NSClassFromString(name);
    require(
        wanted && [wanted isSubclassOfClass:NSClassFromString(base)],
        [NSString stringWithFormat:@"invalid storyboard class substitution %@ for %@", name, base]);
    BOOL plain = [coder decodeBoolForKey:@"NSInitializeWithInit"];
    BOOL external = [coder containsValueForKey:@"NSNibName"];
    require([base isEqual:plain      ? @"NSObject"
                          : external ? @"NSViewController"
                                     : @"NSView"],
            @"unsupported storyboard class-swapper base");
    if (!plain && !external)
    {
        return [super initWithCoder:coder];
    }
    require(!external || (!plain && [wanted isSubclassOfClass:[NSViewController class]] &&
                          !coder.viewController),
            @"unsupported storyboard controller relationship");
    id instance = plain ? [[wanted alloc] init] : [[wanted alloc] initWithCoder:coder];
    [instance autorelease];
    require(instance != nil, @"could not instantiate storyboard class");
    if (external)
    {
        // The external table's value refers back to this very swapper.
        [coder replaceObject:self withObject:instance];
        coder.viewController = instance;
        coder.viewNibName = [coder decodeObjectForKey:@"NSNibName"];
        id table = [coder decodeObjectForKey:@"NSExternalObjectsTableForViewLoading"];
        require(simple_name(coder.viewNibName) && [table isKindOfClass:[NSDictionary class]] &&
                    [table count] == 1,
                @"invalid external view nib or object table");
        id key = [[table allKeys] firstObject];
        require(simple_name(key) && [table objectForKey:key] == instance,
                @"external view placeholder does not identify its controller");
        coder.viewExternalObjects = table;
    }
    [self release];
    return [instance retain];
}
@end

@interface LogicStoryboardString : NSObject
@end
@implementation LogicStoryboardString
- (id)initWithCoder:(NSCoder*)coder
{
    NSString* value = [coder decodeObjectForKey:@"NSDev"];
    require([value isKindOfClass:[NSString class]], @"invalid storyboard development string");
    [self release];
    return [(id)value retain];
}
@end

@interface LogicStoryboardTabs : NSTabView
@end
@implementation LogicStoryboardTabs
- (BOOL)_gsUsesCenteredTabStrip
{
    return YES;
}
@end

@interface LogicStoryboardConstraint : NSLayoutConstraint
@end
@implementation LogicStoryboardConstraint
- (BOOL)_gsUsesTopDownAnchorOffsets
{
    return YES;
}
@end

@interface NSWindowController (LogicCompatStoryboard)
- (void)_setStoryboard:(NSStoryboard*)board;
@end

static char main_storyboard_key;

@implementation NSStoryboard (LogicCompatMain)
+ (void)load
{
    method_exchangeImplementations(
        class_getClassMethod(self, @selector(mainStoryboard)),
        class_getClassMethod(self, @selector(logicCompatMainStoryboard)));
}
+ (NSStoryboard*)logicCompatMainStoryboard
{
    NSStoryboard* board = objc_getAssociatedObject([NSStoryboard class], &main_storyboard_key);
    return board ? board : [self logicCompatMainStoryboard];
}
@end

static char content_controller_key;

typedef struct
{
    NSWindow* window;
    NSView* view;
    NSViewController* controller;
} ContentAssignment;

static _Thread_local ContentAssignment* pending_content;

@implementation NSWindow (LogicCompatStoryboardContent)
+ (void)load
{
    method_exchangeImplementations(
        class_getInstanceMethod(self, @selector(setContentView:)),
        class_getInstanceMethod(self, @selector(logicCompatSetContentView:)));
}
- (void)logicCompatSetContentView:(NSView*)view
{
    NSViewController* controller = nil;
    if (pending_content && pending_content->window == self && pending_content->view == view)
    {
        controller = pending_content->controller;
        pending_content = NULL;
    }
    if (controller || objc_getAssociatedObject(self, &content_controller_key))
    {
        objc_setAssociatedObject(self, &content_controller_key, controller,
                                 OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
    [self logicCompatSetContentView:view];
}
- (NSViewController*)contentViewController
{
    return objc_getAssociatedObject(self, &content_controller_key);
}
- (void)logicCompatInstallStoryboardController:(NSViewController*)controller
{
    // Attaching the view calls viewDidAppear synchronously inside the native setter.
    ContentAssignment assignment = {self, [controller view], controller};
    ContentAssignment* previous = pending_content;
    pending_content = &assignment;
    @try
    {
        [self setContentView:assignment.view];
    }
    @finally
    {
        pending_content = previous;
    }
}
@end

@interface LogicStoryboardOutlet : NSNibOutletConnector
@end
@implementation LogicStoryboardOutlet
- (void)establishConnection
{
    NSString* label = [self label];
    id source = [self source];
    id destination = [self destination];
    require(simple_name(label) && source && destination, @"invalid storyboard outlet");
    if ([label isEqual:@"storyboard"] && [source respondsToSelector:@selector(_setStoryboard:)] &&
        [destination isKindOfClass:[NSStoryboard class]])
    {
        [source _setStoryboard:destination];
        return;
    }
    SEL setter = NSSelectorFromString(
        [NSString stringWithFormat:@"set%@%@:", [[label substringToIndex:1] uppercaseString],
                                   [label substringFromIndex:1]]);
    if ([source respondsToSelector:setter])
    {
        NSMethodSignature* signature = [source methodSignatureForSelector:setter];
        require(signature.numberOfArguments == 3 &&
                    [signature getArgumentTypeAtIndex:2][0] == '@' &&
                    signature.methodReturnType[0] == 'v',
                @"invalid storyboard outlet setter signature");
        NSInvocation* invocation = [NSInvocation invocationWithMethodSignature:signature];
        [invocation setSelector:setter];
        [invocation setArgument:&destination atIndex:2];
        [invocation invokeWithTarget:source];
        return;
    }
    Ivar ivar = class_getInstanceVariable([source class], label.UTF8String);
    const char* type = ivar ? ivar_getTypeEncoding(ivar) : NULL;
    require(type && type[0] == '@',
            [NSString
                stringWithFormat:@"unconnected storyboard outlet %@ on %@", label, [source class]]);
    [super establishConnection];
}
@end

@interface LogicStoryboardContent : NSIBUserDefinedRuntimeAttributesConnector
@end
@implementation LogicStoryboardContent
- (void)establishConnection
{
    NSWindow* window = [self object];
    require([window isKindOfClass:[NSWindow class]] &&
                [[self keyPaths] isEqual:@[ @"contentViewController" ]] &&
                [[self values] count] == 1,
            @"unsupported storyboard runtime attributes");
    NSViewController* controller = [[self values] firstObject];
    require([controller isKindOfClass:[NSViewController class]] && [controller isViewLoaded],
            @"storyboard content controller has no view");
    [window logicCompatInstallStoryboardController:controller];
}
@end

@interface LogicCompiledStoryboard : NSStoryboard
@property(nonatomic, retain) NSWindowController* sceneController;
@property(nonatomic, retain) NSMutableArray* sceneObjects;
@end
@implementation LogicCompiledStoryboard
- (void)setSceneController:(NSWindowController*)controller
{
    require(!_sceneController && [controller isKindOfClass:[NSWindowController class]],
            @"invalid or duplicate storyboard scene controller");
    _sceneController = [controller retain];
}
- (void)dealloc
{
    [_sceneController release];
    [_sceneObjects release];
    [super dealloc];
}
@end

static LogicStoryboardCoder* open_scene(int directory, NSString* name, NSDictionary* externals)
{
    NSData* data =
        read_resource(directory, [name stringByAppendingPathExtension:@"nib"], 1024 * 1024);
    NSDictionary* archive = dictionary(data);
    require(logic_compat_valid_storyboard_archive(archive), @"invalid storyboard keyed archive");
    LogicStoryboardCoder* coder =
        [[[LogicStoryboardCoder alloc] initForReadingWithData:data] autorelease];
    coder.externalObjects = externals;
    NSArray* objects = archive[@"$objects"];
    NSMutableDictionary* identifiers = [NSMutableDictionary dictionary];
    for (NSUInteger i = 0; i < objects.count; ++i)
    {
        id record = objects[i];
        if (![record isKindOfClass:[NSDictionary class]] || !record[@"$class"])
        {
            continue;
        }
        NSUInteger class_index = [record[@"$class"][@"CF$UID"] unsignedIntegerValue];
        if ([objects[class_index][@"$classname"] isEqual:@"NSNibExternalObjectPlaceholder"])
        {
            NSNumber* index = record[@"NSExternalObjectPlaceholderIdentifier"][@"CF$UID"];
            require(index && index.unsignedIntegerValue < objects.count,
                    @"invalid storyboard placeholder");
            id key = objects[index.unsignedIntegerValue];
            require(simple_name(key) && externals[key], @"unresolved storyboard placeholder");
        }
        if (!record[@"NSReuseIdentifierKey"])
        {
            continue;
        }
        id ref = record[@"NSReuseIdentifierKey"][@"CF$UID"];
        require(ref && [ref unsignedIntegerValue] < objects.count,
                @"invalid view identifier reference");
        id identifier = objects[[ref unsignedIntegerValue]];
        require([identifier isKindOfClass:[NSString class]] && [identifier length] <= 255,
                @"invalid view identifier");
        identifiers[@(i)] = identifier;
    }
    coder.viewIdentifiers = identifiers;
    [coder setClass:[LogicStoryboardTabs class] forClassName:@"NSTabView"];
    [coder setClass:[LogicStoryboardConstraint class] forClassName:@"NSLayoutConstraint"];
    [coder setClass:[LogicStoryboardPlaceholder class]
        forClassName:@"NSNibExternalObjectPlaceholder"];
    [coder setClass:[LogicStoryboardSwapper class] forClassName:@"NSClassSwapper"];
    [coder setClass:[LogicStoryboardString class] forClassName:@"NSLocalizableString"];
    [coder setClass:[LogicStoryboardOutlet class] forClassName:@"NSNibOutletConnector"];
    [coder setClass:[LogicStoryboardContent class]
        forClassName:@"NSIBUserDefinedRuntimeAttributesConnector"];
    return coder;
}

static NSIBObjectData* container(LogicStoryboardCoder* coder, NSMapTable* previous_identifiers)
{
    NSIBObjectData* objects = [coder decodeObjectForKey:@"IB.objectdata"];
    require([objects isKindOfClass:[NSIBObjectData class]], @"storyboard nib has no object data");
    for (NSNumber* index in coder.viewIdentifiers)
    {
        NSView* view = [coder _decodeObject:index.unsignedIntValue];
        require([view isKindOfClass:[NSView class]],
                @"identifier is not attached to a storyboard view");
        NSString* previous = [view identifier];
        [previous_identifiers setObject:previous ? (id)previous : [NSNull null] forKey:view];
        [view setIdentifier:coder.viewIdentifiers[index]];
    }
    return objects;
}

static void awaken(NSIBObjectData* data, id owner, NSMutableArray* scene_objects)
{
    NSMutableArray* top = [NSMutableArray array];
    @try
    {
        [data awakeWithContext:@{NSNibOwner : owner, NSNibTopLevelObjects : top}];
        [scene_objects addObjectsFromArray:top];
    }
    @finally
    {
        // GNUstep's nib instantiator gives the caller an extra retain on each top-level object.
        for (id object in top)
        {
            [object release];
        }
    }
}

bool logic_compat_appkit_load_storyboard(const char* bundle, const char* name, void* application)
{
    @autoreleasepool
    {
        NSMapTable* previous_identifiers = [NSMapTable strongToStrongObjectsMapTable];
        id previous_board = [[objc_getAssociatedObject([NSStoryboard class], &main_storyboard_key)
            retain] autorelease];
        @try
        {
            NSString* resource = [NSString stringWithUTF8String:name];
            require(simple_name(resource), @"invalid storyboard resource name");
            int directory __attribute__((cleanup(close_fd))) = story_directory(bundle, resource);
            require(directory >= 0, @"compiled storyboard not found");
            NSDictionary* info = dictionary(read_resource(directory, @"Info.plist", 64 * 1024));
            NSDictionary* scenes = info[@"NSViewControllerIdentifiersToNibNames"];
            NSString* menu = info[@"NSStoryboardMainMenu"];
            NSString* initial = info[@"NSStoryboardDesignatedEntryPointIdentifier"];
            require([info[@"NSStoryboardVersion"] isEqual:@1] &&
                        [scenes isKindOfClass:[NSDictionary class]] && scenes.count <= 64 &&
                        simple_name(menu) && simple_name(initial),
                    @"invalid storyboard scene manifest");
            NSMutableSet* names = [NSMutableSet set];
            for (id key in scenes)
            {
                require(simple_name(key) && simple_name(scenes[key]) &&
                            ![names containsObject:scenes[key]],
                        @"invalid or duplicate storyboard scene name");
                [names addObject:scenes[key]];
            }
            require(scenes[menu] && scenes[initial] && ![menu isEqual:initial],
                    @"missing or ambiguous storyboard entry scene");
            LogicCompiledStoryboard* board = [[[LogicCompiledStoryboard alloc] init] autorelease];
            board.sceneObjects = [NSMutableArray array];
            // GNUstep's private setter only installs the first board and cannot roll back a failed
            // load.
            objc_setAssociatedObject([NSStoryboard class], &main_storyboard_key, board,
                                     OBJC_ASSOCIATION_RETAIN);
            NSDictionary* externals = @{@"NSStoryboardPlaceholder" : board};
            LogicStoryboardCoder* menu_coder = open_scene(directory, scenes[menu], externals);
            NSIBObjectData* menu_data = container(menu_coder, previous_identifiers);
            LogicStoryboardCoder* window = open_scene(directory, scenes[initial], externals);
            NSIBObjectData* window_data = container(window, previous_identifiers);
            require(!menu_coder.viewController && window.viewController &&
                        ![names containsObject:window.viewNibName],
                    @"missing or cyclic external view nib");
            LogicStoryboardCoder* view =
                open_scene(directory, window.viewNibName, window.viewExternalObjects);
            NSIBObjectData* view_data = container(view, previous_identifiers);
            require(!view.viewController, @"nested external view nib");
            awaken(menu_data, (id)application, board.sceneObjects);
            [window.viewController viewWillLoad];
            awaken(view_data, window.viewController, board.sceneObjects);
            require([window.viewController isViewLoaded],
                    @"external view outlet was not connected");
            awaken(window_data, board, board.sceneObjects);
            NSWindow* initial_window = [board.sceneController window];
            require(initial_window && initial_window.contentView == [window.viewController view],
                    @"initial storyboard window has no connected content view");
            [board.sceneObjects addObject:window.viewController];
            // A content view already at the window's size gets no resize-driven layout pass.
            [initial_window layoutIfNeeded];
            [board.sceneController showWindow:nil];
            return true;
        }
        @catch (NSException* exception)
        {
            objc_setAssociatedObject([NSStoryboard class], &main_storyboard_key, previous_board,
                                     OBJC_ASSOCIATION_RETAIN);
            // GNUstep's NSView retains its identifier but doesn't release it in dealloc.
            for (NSView* view in previous_identifiers)
            {
                id previous = [previous_identifiers objectForKey:view];
                [view setIdentifier:previous == [NSNull null] ? nil : previous];
            }
            NSLog(@"storyboard %s: %@", name, exception.reason);
            return false;
        }
    }
}
