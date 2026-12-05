// SPDX-License-Identifier: GPL-3.0-or-later
__attribute__((objc_root_class))
@interface NSObject
@end

@interface NSDate : NSObject
+ (instancetype)dateWithTimeIntervalSinceNow:(double)seconds;
- (double)timeIntervalSinceNow;
@end

@interface NSRunLoop : NSObject
+ (instancetype)currentRunLoop;
- (void)runUntilDate:(NSDate*)date;
@end

@interface NSThread : NSObject
+ (signed char)isMainThread;
@end

typedef void (*NotificationCallback)(const void*, void*, const void*, const void*, const void*);
extern const void* CFNotificationCenterGetDistributedCenter(void);
extern void CFNotificationCenterAddObserver(const void*, const void*, NotificationCallback,
                                            const void*, const void*, long);
extern void CFNotificationCenterRemoveObserver(const void*, const void*, const void*, const void*);
extern const void* TISCopyCurrentKeyboardLayoutInputSource(void);
extern const void* TISGetInputSourceProperty(const void*, const void*);
extern const void* const kTISPropertyUnicodeKeyLayoutData;
extern const void* const kTISNotifySelectedKeyboardInputSourceChanged;
extern const void* CFDataGetBytePtr(const void*);
extern void CFRelease(const void*);
extern int UCKeyTranslate(const void*, unsigned short, unsigned short, unsigned, unsigned, unsigned,
                          unsigned*, unsigned long, unsigned long*, unsigned short*);
extern long write(int descriptor, const void* buffer, unsigned long length);

typedef struct
{
    unsigned count;
    unsigned short character;
} Observer;

static const void* center;
static int invalid_callback;

static unsigned short current_character(void)
{
    const void* source = TISCopyCurrentKeyboardLayoutInputSource();
    if (!source)
    {
        return 0;
    }
    const void* data = TISGetInputSourceProperty(source, kTISPropertyUnicodeKeyLayoutData);
    const void* bytes = data ? CFDataGetBytePtr(data) : 0;
    unsigned state = 0;
    unsigned long length = 0;
    unsigned short output = 0;
    const int result = UCKeyTranslate(bytes, 16, 3, 0, 0, 0, &state, 1, &length, &output);
    CFRelease(source);
    return result == 0 && length == 1 ? output : 0;
}

static void layout_changed(const void* sender, void* context, const void* name, const void* object,
                           const void* user_info)
{
    if (sender != center || name != kTISNotifySelectedKeyboardInputSourceChanged || object ||
        user_info || ![NSThread isMainThread])
    {
        invalid_callback = 1;
    }
    Observer* observer = context;
    ++observer->count;
    observer->character = current_character();
}

static int wait_for(Observer* first, Observer* second, unsigned short expected)
{
    NSDate* deadline = [NSDate dateWithTimeIntervalSinceNow:4.0];
    while ([deadline timeIntervalSinceNow] > 0)
    {
        [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
        if (first->character == expected && second->character == expected)
        {
            return !invalid_callback;
        }
    }
    return 0;
}

int main(void)
{
    if (current_character() != 'y')
    {
        return 1;
    }
    center = CFNotificationCenterGetDistributedCenter();
    if (!center || center != CFNotificationCenterGetDistributedCenter())
    {
        return 2;
    }
    Observer first = {0};
    Observer second = {0};
    const void* name = kTISNotifySelectedKeyboardInputSourceChanged;
    CFNotificationCenterAddObserver(center, &first, layout_changed, name, 0, 4);
    CFNotificationCenterAddObserver(center, &second, layout_changed, name, 0, 4);
    if (write(1, "ready\n", 6) != 6 || !wait_for(&first, &second, 'z'))
    {
        return 3;
    }
    CFNotificationCenterRemoveObserver(center, &first, name, 0);
    const unsigned removed_count = first.count;
    Observer expected = {.character = 'y'};
    if (write(1, "removed\n", 8) != 8 || !wait_for(&expected, &second, 'y') ||
        first.count != removed_count)
    {
        return 4;
    }
    CFNotificationCenterRemoveObserver(center, &second, 0, 0);
    return 0;
}
