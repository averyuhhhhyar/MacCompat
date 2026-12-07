// SPDX-License-Identifier: GPL-3.0-or-later
#import <Foundation/Foundation.h>

#import "storyboard_plist.h"

typedef struct
{
    const uint8_t* payload;
    size_t length;
    uint8_t kind;
} Record;

typedef struct
{
    Record* records;
    size_t count;
    unsigned ref_width;
    size_t visits_left;
    size_t bytes_left;
} Table;

static uint64_t big_endian(const uint8_t* bytes, unsigned width)
{
    uint64_t result = 0;
    for (unsigned i = 0; i < width; ++i)
    {
        result = (result << 8) | bytes[i];
    }
    return result;
}

static bool record(const uint8_t* start, const uint8_t* end, unsigned ref_width, Record* result)
{
    const unsigned marker = *start++;
    const unsigned kind = marker >> 4;
    size_t count = marker & 15;
    unsigned unit = 1;
    if (kind == 4 || kind == 5 || kind == 6 || kind == 10 || kind == 13)
    {
        if (count == 15)
        {
            if (start == end || *start < 0x10 || *start > 0x12)
            {
                return false;
            }
            const unsigned width = 1U << (*start++ & 15);
            if ((size_t)(end - start) < width)
            {
                return false;
            }
            count = big_endian(start, width);
            start += width;
        }
        unit = kind == 6 ? 2 : kind == 10 ? ref_width : kind == 13 ? 2 * ref_width : 1;
    }
    else if (marker == 8 || marker == 9)
    {
        count = 0;
    }
    else if ((kind == 1 && count <= 3) || marker == 0x22 || marker == 0x23)
    {
        count = 1U << count;
    }
    else if (marker == 0x80 || marker == 0x81)
    {
        ++count;
    }
    else
    {
        return false;
    }
    if (count * unit != (size_t)(end - start))
    {
        return false;
    }
    *result = (Record){start, count, kind};
    return true;
}

static bool visit(Table* table, size_t index, unsigned depth)
{
    if (depth > 32 || table->visits_left == 0 || index >= table->count)
    {
        return false;
    }
    --table->visits_left;
    Record node = table->records[index];
    if (node.length > table->bytes_left)
    {
        return false;
    }
    table->bytes_left -= node.length;
    if (node.kind != 10 && node.kind != 13)
    {
        return true;
    }
    if (node.length > 4096)
    {
        return false;
    }
    // GNUstep materializes shared plist containers once per reference. Charge every visit.
    size_t refs = node.length;
    if (node.kind == 13)
    {
        NSMutableSet* keys = [NSMutableSet setWithCapacity:node.length];
        for (size_t i = 0; i < node.length; ++i)
        {
            size_t ref = big_endian(node.payload + i * table->ref_width, table->ref_width);
            if (ref >= table->count)
            {
                return false;
            }
            Record key = table->records[ref];
            if (key.kind != 5 || !key.length || key.length > 255)
            {
                return false;
            }
            NSString* name = [[NSString alloc] initWithBytes:key.payload
                                                      length:key.length
                                                    encoding:NSASCIIStringEncoding];
            if (!name || [name isEqual:@"CF$UID"] || [keys containsObject:name])
            {
                return false;
            }
            [keys addObject:name];
        }
        refs *= 2;
    }
    for (size_t i = 0; i < refs; ++i)
    {
        size_t ref = big_endian(node.payload + i * table->ref_width, table->ref_width);
        if (!visit(table, ref, depth + 1))
        {
            return false;
        }
    }
    return true;
}

bool logic_compat_valid_storyboard_plist(NSData* data)
{
    const uint8_t* bytes = data.bytes;
    const size_t length = data.length;
    if (length < 41 || length > 1024 * 1024 || memcmp(bytes, "bplist00", 8))
    {
        return false;
    }
    const uint8_t* trailer = bytes + length - 32;
    const unsigned width = trailer[6];
    const unsigned ref_width = trailer[7];
    const uint64_t count = big_endian(trailer + 8, 8);
    const uint64_t root = big_endian(trailer + 16, 8);
    const uint64_t offsets = big_endian(trailer + 24, 8);
    if (!width || width > 4 || !ref_width || ref_width > 4 || !count || count > 16384 ||
        root >= count || offsets <= 8 || offsets > length - 32 ||
        count * width != length - 32 - offsets)
    {
        return false;
    }
    __attribute__((objc_precise_lifetime)) NSMutableData* storage =
        [NSMutableData dataWithLength:count * sizeof(Record)];
    Table table = {storage.mutableBytes, count, ref_width, 65536, 4 * 1024 * 1024};
    uint64_t start = big_endian(bytes + offsets, width);
    if (start != 8)
    {
        return false;
    }
    for (size_t i = 0; i < count; ++i)
    {
        uint64_t end =
            i + 1 == count ? offsets : big_endian(bytes + offsets + (i + 1) * width, width);
        if (end <= start || end > offsets ||
            !record(bytes + start, bytes + end, ref_width, &table.records[i]))
        {
            return false;
        }
        start = end;
    }
    return visit(&table, root, 0);
}

static NSNumber* uid(id reference, NSUInteger count)
{
    if (![reference isKindOfClass:[NSDictionary class]] || [reference count] != 1)
    {
        return nil;
    }
    NSNumber* index = reference[@"CF$UID"];
    return index && index.unsignedIntegerValue < count ? index : nil;
}

static id member(NSArray* objects, id reference)
{
    NSNumber* index = uid(reference, objects.count);
    return index ? objects[index.unsignedIntegerValue] : nil;
}

static NSArray* entries(NSArray* objects, id reference)
{
    id array = member(objects, reference);
    if (![array isKindOfClass:[NSDictionary class]])
    {
        return nil;
    }
    id values = array[@"NS.objects"];
    return [values isKindOfClass:[NSArray class]] ? values : nil;
}

static BOOL supported_record(NSArray* objects, NSDictionary* record, NSString* kind,
                             NSSet* supported)
{
    if (![supported containsObject:kind])
    {
        return NO;
    }
    if ([kind isEqual:@"NSCustomResource"])
    {
        id name = member(objects, record[@"NSResourceName"]);
        // The same two system images used by GNUstep to initialize a menu item.
        return [member(objects, record[@"NSClassName"]) isEqual:@"NSImage"] &&
               ([name isEqual:@"NSMenuCheckmark"] || [name isEqual:@"NSMenuMixedState"]);
    }
    if ([kind isEqual:@"NSWindowTemplate"])
    {
        return [member(objects, record[@"NSWindowClass"]) isEqual:@"NSWindow"];
    }
    if ([kind isEqual:@"NSCustomObject"])
    {
        id name = member(objects, record[@"NSClassName"]);
        return [name isEqual:@"NSObject"] || [name isEqual:@"NSApplication"];
    }
    return YES;
}

static BOOL valid_references(NSDictionary* record, NSUInteger count)
{
    for (NSString* key in record)
    {
        id field = record[key];
        if ([field isKindOfClass:[NSDictionary class]] && !uid(field, count))
        {
            return NO;
        }
        if ([field isKindOfClass:[NSArray class]])
        {
            if (![key isEqual:@"NS.objects"] && ![key isEqual:@"NS.keys"])
            {
                return NO;
            }
            for (id ref in field)
            {
                if (![uid(ref, count) unsignedIntegerValue])
                {
                    return NO;
                }
            }
        }
    }
    return YES;
}

bool logic_compat_valid_storyboard_archive(NSDictionary* archive)
{
    NSArray* objects = archive[@"$objects"];
    if (![archive[@"$archiver"] isEqual:@"NSKeyedArchiver"] ||
        ![archive[@"$version"] isEqual:@100000] || ![objects isKindOfClass:[NSArray class]] ||
        objects.count > 4096 || ![[objects firstObject] isEqual:@"$null"] ||
        ![archive[@"$top"] isKindOfClass:[NSDictionary class]])
    {
        return false;
    }
    id root = member(objects, archive[@"$top"][@"IB.objectdata"]);
    id root_class =
        [root isKindOfClass:[NSDictionary class]] ? member(objects, root[@"$class"]) : nil;
    if (![root_class isKindOfClass:[NSDictionary class]] ||
        ![root_class[@"$classname"] isEqual:@"NSIBObjectData"])
    {
        return false;
    }
    for (NSString* table in @[ @"NSObjects", @"NSOids", @"NSNames", @"NSClasses" ])
    {
        id key_ref = root[[table stringByAppendingString:@"Keys"]];
        id value_ref = root[[table stringByAppendingString:@"Values"]];
        if (key_ref || value_ref)
        {
            NSArray* keys = entries(objects, key_ref);
            NSArray* values = entries(objects, value_ref);
            if (!keys || !values || keys.count != values.count ||
                [NSSet setWithArray:keys].count != keys.count)
            {
                return false;
            }
        }
    }
    NSMutableDictionary* parents = [NSMutableDictionary dictionary];
    NSMutableSet* outlets = [NSMutableSet set];
    NSSet* supported = [NSSet setWithArray:@[
        @"NSArray",
        @"NSDictionary",
        @"NSMutableArray",
        @"NSMutableDictionary",
        @"NSMutableSet",
        @"NSMutableString",
        @"NSCustomObject",
        @"NSCustomResource",
        @"NSClassSwapper",
        @"NSIBObjectData",
        @"NSLocalizableString",
        @"NSWindowController",
        @"NSWindowTemplate",
        @"NSNibOutletConnector",
        @"NSNibControlConnector",
        @"NSNibExternalObjectPlaceholder",
        @"NSIBUserDefinedRuntimeAttributesConnector",
        @"NSIBHelpConnector",
        @"NSNibAXAttributeConnector",
        @"NSMenu",
        @"NSMenuItem",
        @"NSView",
        @"NSTabView",
        @"NSTabViewItem",
        @"NSSplitView",
        @"NSTextField",
        @"NSTextFieldCell",
        @"NSTextView",
        @"NSTextViewSharedData",
        @"NSTextStorage",
        @"NSTextContainer",
        @"NSLayoutManager",
        @"NSLayoutConstraint",
        @"NSColor",
        @"NSCursor",
        @"NSFont",
        @"NSClipView",
        @"NSScrollView",
        @"NSScroller",
        @"NSPanGestureRecognizer"
    ]];
    for (NSUInteger i = 1; i < objects.count; ++i)
    {
        id object = objects[i];
        if (![object isKindOfClass:[NSDictionary class]])
        {
            continue;
        }
        if (object[@"$classname"])
        {
            if (object[@"$class"] || ![object[@"$classname"] isKindOfClass:[NSString class]] ||
                ![object[@"$classes"] isKindOfClass:[NSArray class]])
            {
                return false;
            }
            continue;
        }
        id descriptor = member(objects, object[@"$class"]);
        if (!valid_references(object, objects.count) ||
            ![descriptor isKindOfClass:[NSDictionary class]] ||
            !supported_record(objects, object, descriptor[@"$classname"], supported))
        {
            return false;
        }
        if (object[@"NS.keys"])
        {
            NSArray* keys = object[@"NS.keys"];
            NSArray* values = object[@"NS.objects"];
            if (![keys isKindOfClass:[NSArray class]] || ![values isKindOfClass:[NSArray class]] ||
                keys.count != values.count)
            {
                return false;
            }
            NSMutableSet* seen = [NSMutableSet set];
            for (id ref in keys)
            {
                id key = member(objects, ref);
                if (![key isKindOfClass:[NSString class]] || [seen containsObject:key])
                {
                    return false;
                }
                [seen addObject:key];
            }
        }
        if ([descriptor[@"$classname"] isEqual:@"NSNibOutletConnector"])
        {
            NSNumber* source = uid(object[@"NSSource"], objects.count);
            id source_key = source;
            id source_record = member(objects, object[@"NSSource"]);
            if (![source_record isKindOfClass:[NSDictionary class]])
            {
                return false;
            }
            id source_class = member(objects, source_record[@"$class"]);
            if ([source_class isKindOfClass:[NSDictionary class]] &&
                [source_class[@"$classname"] isEqual:@"NSNibExternalObjectPlaceholder"])
            {
                source_key =
                    member(objects, source_record[@"NSExternalObjectPlaceholderIdentifier"]);
                if (![source_key isKindOfClass:[NSString class]])
                {
                    return false;
                }
            }
            id label = member(objects, object[@"NSLabel"]);
            if (![label isKindOfClass:[NSString class]] ||
                !member(objects, object[@"NSDestination"]) ||
                [outlets containsObject:@[ source_key, label ]])
            {
                return false;
            }
            [outlets addObject:@[ source_key, label ]];
        }
        if (object[@"NSSubviews"])
        {
            NSArray* children = entries(objects, object[@"NSSubviews"]);
            if (!children)
            {
                return false;
            }
            for (id ref in children)
            {
                NSNumber* child = uid(ref, objects.count);
                if (!child || !child.unsignedIntegerValue || parents[child])
                {
                    return false;
                }
                parents[child] = @(i);
            }
        }
    }
    // Superview links and other ordinary backreferences are valid; the owning view tree is acyclic.
    for (NSNumber* child in parents)
    {
        NSNumber* parent = parents[child];
        for (unsigned depth = 0; parent; ++depth)
        {
            if (depth == 128 || [parent isEqual:child])
            {
                return false;
            }
            parent = parents[parent];
        }
    }
    return true;
}
