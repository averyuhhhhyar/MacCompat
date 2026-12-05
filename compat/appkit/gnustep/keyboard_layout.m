// SPDX-License-Identifier: GPL-3.0-or-later
#import <Foundation/NSData.h>
#import <Foundation/NSDictionary.h>
#import <Foundation/NSString.h>
#import <logic_compat/appkit/gnustep_support.h>

#include <X11/XKBlib.h>
#include <pthread.h>
#include <stdlib.h>

const void* const logic_compat_tis_unicode_layout_data = @"TISPropertyUnicodeKeyLayoutData";
const void* const logic_compat_tis_keyboard_source_changed =
    @"com.apple.Carbon.TISNotifySelectedKeyboardInputSourceChanged";

enum
{
    key_count = 128,
    modifier_count = 256,
    shift = 0x02,
    caps_lock = 0x04,
    right_shift = 0x20,
    command = 0x01,
    printable_table_count = 4,
    unsupported_table = printable_table_count,
    table_count = printable_table_count + 1,
    no_character = 0xfffe
};

// Single-keyboard-type 'uchr' layout for Intel guests. Offsets are relative
// to the start of the data and the optional state/sequence tables are absent.
typedef struct
{
    uint16_t header_format;
    uint16_t data_version;
    uint32_t feature_offset;
    uint32_t keyboard_type_count;
    struct
    {
        uint32_t first_type, last_type;
        uint32_t modifiers_offset, index_offset;
        uint32_t state_records_offset, state_terminators_offset, sequences_offset;
    } keyboard_type;
    struct
    {
        uint16_t format, reserved;
        uint32_t maximum_output_length;
    } features;
    struct
    {
        uint16_t format, default_table;
        uint32_t count;
        uint8_t tables[modifier_count];
    } modifiers;
    struct
    {
        uint16_t format, table_size;
        uint32_t table_count;
        uint32_t table_offsets[table_count];
    } index;
    uint16_t characters[table_count][key_count];
} KeyboardLayout;

static_assert(offsetof(KeyboardLayout, features) == 40, "layout header size");
static_assert(offsetof(KeyboardLayout, modifiers.tables) == offsetof(KeyboardLayout, modifiers) + 8,
              "modifier map header size");
static_assert(offsetof(KeyboardLayout, index.table_offsets) == offsetof(KeyboardLayout, index) + 8,
              "table index header size");

typedef struct LayoutSnapshot
{
    KeyboardLayout layout;
    struct LayoutSnapshot* next;
} LayoutSnapshot;

// The NSData owns each allocation. Lookup and its deallocator share a lock
// so UCKeyTranslate can read a live snapshot without dereferencing guest pointers.
static pthread_mutex_t snapshots_lock = PTHREAD_MUTEX_INITIALIZER;
static LayoutSnapshot* snapshots;

static void free_snapshot(void* bytes, NSUInteger length)
{
    (void)length;
    LayoutSnapshot* snapshot = bytes;
    pthread_mutex_lock(&snapshots_lock);
    LayoutSnapshot** entry = &snapshots;
    while (*entry && *entry != snapshot)
    {
        entry = &(*entry)->next;
    }
    if (*entry)
    {
        *entry = snapshot->next;
    }
    pthread_mutex_unlock(&snapshots_lock);
    free(snapshot);
}

static uint16_t layout_character(KeySym symbol)
{
    if ((symbol >= 0x20 && symbol <= 0x7e) || (symbol >= 0xa0 && symbol <= 0xff))
    {
        return (uint16_t)symbol;
    }
    if (symbol >= 0x01000100 && symbol <= 0x0100fffd)
    {
        const uint16_t character = (uint16_t)symbol;
        // These ranges are index tags or UTF-16 surrogates, not direct output.
        if ((character < 0x4000 || character >= 0xc000) &&
            (character < 0xd800 || character >= 0xe000))
        {
            return character;
        }
    }
    return no_character;
}

static NSData* copy_layout_data(XkbDescPtr keyboard, unsigned group)
{
    KeyboardLayout layout = {
        .header_format = 0x1002,
        .data_version = 0x0100,
        .feature_offset = offsetof(KeyboardLayout, features),
        .keyboard_type_count = 1,
        .keyboard_type = {.modifiers_offset = offsetof(KeyboardLayout, modifiers),
                          .index_offset = offsetof(KeyboardLayout, index)},
        .features = {.format = 0x2001, .maximum_output_length = 1},
        .modifiers = {.format = 0x3001, .count = modifier_count},
        .index = {.format = 0x4001, .table_size = key_count, .table_count = table_count},
    };
    for (unsigned mods = 0; mods < modifier_count; ++mods)
    {
        const unsigned table = ((mods & (shift | right_shift)) != 0) | ((mods & caps_lock) >> 1);
        layout.modifiers.tables[mods] =
            (mods & ~(command | shift | right_shift | caps_lock)) ? unsupported_table : table;
    }
    for (unsigned table = 0; table < table_count; ++table)
    {
        layout.index.table_offsets[table] =
            offsetof(KeyboardLayout, characters) + table * sizeof(layout.characters[0]);
        for (unsigned key = 0; key < key_count; ++key)
        {
            layout.characters[table][key] = no_character;
        }
    }
    const unsigned masks[] = {0, ShiftMask, LockMask, ShiftMask | LockMask};
    for (unsigned code = keyboard->min_key_code; code <= keyboard->max_key_code; ++code)
    {
        const uint16_t key = logic_compat_macos_key_code(code);
        if (key >= key_count)
        {
            continue;
        }
        for (unsigned table = 0; table < printable_table_count; ++table)
        {
            unsigned consumed = 0;
            KeySym symbol = NoSymbol;
            if (XkbTranslateKeyCode(keyboard, (KeyCode)code, XkbBuildCoreState(masks[table], group),
                                    &consumed, &symbol))
            {
                layout.characters[table][key] = layout_character(symbol);
            }
        }
    }
    LayoutSnapshot* snapshot = malloc(sizeof(*snapshot));
    if (!snapshot)
    {
        return nil;
    }
    snapshot->layout = layout;
    // Expose only the layout prefix, not the registry link.
    NSData* data = [[NSData alloc] initWithBytesNoCopy:snapshot
                                                length:sizeof(layout)
                                          freeFunction:free_snapshot];
    if (data == nil)
    {
        free(snapshot);
        return nil;
    }
    pthread_mutex_lock(&snapshots_lock);
    snapshot->next = snapshots;
    snapshots = snapshot;
    pthread_mutex_unlock(&snapshots_lock);
    return data;
}

uint8_t logic_compat_LMGetKbdType(void)
{
    // The layout uses the default keyboard type rather than a physical model.
    return 0;
}

const void* logic_compat_TISCopyCurrentKeyboardLayoutInputSource(void)
{
    Display* display = XOpenDisplay(NULL);
    if (display == NULL)
    {
        return NULL;
    }
    XkbDescPtr keyboard = XkbGetMap(display, XkbAllClientInfoMask, XkbUseCoreKbd);
    XkbStateRec state;
    NSData* data = nil;
    if (keyboard != NULL)
    {
        if (XkbGetState(display, XkbUseCoreKbd, &state) == Success)
        {
            data = copy_layout_data(keyboard, state.group);
        }
        XkbFreeKeyboard(keyboard, 0, True);
    }
    XCloseDisplay(display);
    if (data == nil)
    {
        return NULL;
    }
    NSDictionary* source = [[NSDictionary alloc]
        initWithObjectsAndKeys:data, (id)logic_compat_tis_unicode_layout_data, nil];
    [data release];
    return source;
}

const void* logic_compat_TISGetInputSourceProperty(const void* source, const void* key)
{
    return key != NULL ? [(NSDictionary*)source objectForKey:(id)key] : NULL;
}

/*
 Direct-character translation adapted from Darling's UnicodeUtilities.cpp.

 Copyright (C) 2013 Lubos Dolezel

 Darling is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.

 Darling is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with Darling. If not, see <http://www.gnu.org/licenses/>.
*/
int32_t logic_compat_UCKeyTranslate(const void* layout, uint16_t key, uint16_t action,
                                    uint32_t modifiers, uint32_t keyboard_type, uint32_t options,
                                    uint32_t* dead_key_state, unsigned long capacity,
                                    unsigned long* length, uint16_t* output)
{
    enum
    {
        param_error = -50,
        output_buffer_too_small = -25340,
        auto_key = 2,
        display = 3
    };

    // The one default keyboard type has neither dead states nor sequences.
    (void)keyboard_type;
    (void)options;
    if (length)
    {
        *length = 0;
    }
    if (!layout || !dead_key_state || !length || !output || action > display)
    {
        return param_error;
    }

    pthread_mutex_lock(&snapshots_lock);
    const LayoutSnapshot* snapshot = snapshots;
    while (snapshot && snapshot != layout)
    {
        snapshot = snapshot->next;
    }
    if (!snapshot)
    {
        pthread_mutex_unlock(&snapshots_lock);
        return param_error;
    }
    const unsigned table = snapshot->layout.modifiers.tables[modifiers & 0xff];
    // The API has no buffer length. Read the known layout, never guest offsets.
    const uint16_t character = key < key_count && table < table_count
                                   ? snapshot->layout.characters[table][key]
                                   : no_character;
    pthread_mutex_unlock(&snapshots_lock);

    if (action != auto_key)
    {
        *dead_key_state = 0;
    }
    if (character == no_character || character == UINT16_MAX)
    {
        return 0;
    }
    if (!capacity)
    {
        return output_buffer_too_small;
    }
    output[0] = character;
    *length = 1;
    return 0;
}
