// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/platform/x11_keyboard.h>

#include <X11/XKBlib.h>
#include <stdlib.h>
#include <string.h>

bool logic_x11_read_keyboard(
    unsigned long symbols[LOGIC_X11_KEYCODE_COUNT][LOGIC_X11_KEYBOARD_LEVEL_COUNT])
{
    Display* display = XOpenDisplay(NULL);
    if (!display)
    {
        return false;
    }
    XkbDescPtr keyboard = XkbGetMap(display, XkbAllClientInfoMask, XkbUseCoreKbd);
    XkbStateRec state;
    const bool found = keyboard && XkbGetState(display, XkbUseCoreKbd, &state) == Success;
    if (found)
    {
        memset(symbols, 0, LOGIC_X11_KEYCODE_COUNT * sizeof(*symbols));
        const unsigned masks[] = {0, ShiftMask, LockMask, ShiftMask | LockMask};
        for (unsigned code = keyboard->min_key_code; code <= keyboard->max_key_code; ++code)
        {
            for (unsigned level = 0; level < LOGIC_X11_KEYBOARD_LEVEL_COUNT; ++level)
            {
                unsigned consumed = 0;
                KeySym symbol = NoSymbol;
                if (XkbTranslateKeyCode(keyboard, (KeyCode)code,
                                        XkbBuildCoreState(masks[level], state.group), &consumed,
                                        &symbol))
                {
                    symbols[code][level] = symbol;
                }
            }
        }
    }
    if (keyboard)
    {
        XkbFreeKeyboard(keyboard, 0, True);
    }
    XCloseDisplay(display);
    return found;
}

typedef struct
{
    Display* display;
    int event;
} KeyboardWatch;

void* logic_x11_open_keyboard_watch(void)
{
    Display* display = XOpenDisplay(NULL);
    if (!display)
    {
        return NULL;
    }
    int major = XkbMajorVersion;
    int minor = XkbMinorVersion;
    int event;
    const unsigned events = XkbMapNotifyMask | XkbNewKeyboardNotifyMask;
    if (!XkbQueryExtension(display, NULL, &event, NULL, &major, &minor) ||
        !XkbSelectEvents(display, XkbUseCoreKbd, events, events) ||
        !XkbSelectEventDetails(display, XkbUseCoreKbd, XkbStateNotify, XkbAllStateComponentsMask,
                               XkbGroupStateMask))
    {
        XCloseDisplay(display);
        return NULL;
    }
    KeyboardWatch* watch = malloc(sizeof(*watch));
    if (!watch)
    {
        XCloseDisplay(display);
        return NULL;
    }
    *watch = (KeyboardWatch){.display = display, .event = event};
    // Confirm event selection before the caller can signal another X client.
    XSync(display, False);
    return watch;
}

void logic_x11_close_keyboard_watch(void* handle)
{
    KeyboardWatch* watch = handle;
    XCloseDisplay(watch->display);
    free(watch);
}

int logic_x11_keyboard_watch_fd(const void* handle)
{
    const KeyboardWatch* watch = handle;
    return ConnectionNumber(watch->display);
}

bool logic_x11_keyboard_watch_has_buffered_events(const void* handle)
{
    const KeyboardWatch* watch = handle;
    return XEventsQueued(watch->display, QueuedAlready) != 0;
}

bool logic_x11_keyboard_watch_drain_changes(void* handle)
{
    KeyboardWatch* watch = handle;
    bool changed = false;
    for (int pending = XEventsQueued(watch->display, QueuedAfterReading); pending > 0; --pending)
    {
        XkbEvent event;
        XNextEvent(watch->display, &event.core);
        if (event.type == watch->event &&
            (event.any.xkb_type == XkbMapNotify || event.any.xkb_type == XkbNewKeyboardNotify ||
             (event.any.xkb_type == XkbStateNotify &&
              (event.state.changed & XkbGroupStateMask) != 0)))
        {
            changed = true;
        }
    }
    return changed;
}
