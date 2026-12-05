// SPDX-License-Identifier: GPL-3.0-or-later
__attribute__((objc_root_class))
@interface NSObject
+ (instancetype)new;
+ (Class)class;
- (Class)class;
@end

@interface NSString : NSObject
- (signed char)isEqualToString:(NSString*)string;
@end

@interface NSMutableString : NSString
+ (instancetype)stringWithString:(NSString*)string;
- (void)appendString:(NSString*)string;
@end

@interface NSPropertyDescription : NSObject
- (NSString*)name;
- (void)setName:(NSString*)name;
@end

@interface NSAttributeDescription : NSPropertyDescription
- (unsigned long)attributeType;
- (void)setAttributeType:(unsigned long)type;
- (id)defaultValue;
- (void)setDefaultValue:(id)value;
@end

extern Class objc_lookUpClass(const char* name);
extern Class objc_getMetaClass(const char* name);
extern Class object_getClass(id object);
extern Class class_getSuperclass(Class classObject);

enum
{
    NSStringAttributeType = 700,
};

int main(void)
{
    @autoreleasepool
    {
        Class attribute = [NSAttributeDescription class];
        Class property = [NSPropertyDescription class];
        if (!attribute || !property || attribute != objc_lookUpClass("NSAttributeDescription") ||
            property != objc_lookUpClass("NSPropertyDescription") ||
            class_getSuperclass(attribute) != property ||
            class_getSuperclass(property) != [NSObject class] ||
            object_getClass(attribute) != objc_getMetaClass("NSAttributeDescription") ||
            object_getClass(property) != objc_getMetaClass("NSPropertyDescription"))
        {
            return 1;
        }

        NSAttributeDescription* transformer = [NSAttributeDescription new];
        NSAttributeDescription* transformerName = [NSAttributeDescription new];
        if ([transformer class] != attribute || [transformerName class] != attribute ||
            transformer == transformerName || [transformer attributeType] != 0 ||
            [transformer defaultValue] || [transformer name])
        {
            return 2;
        }

        // Use the binding option names without linking AppKit.
        NSMutableString* name = [NSMutableString stringWithString:@"NSValueTransformer"];
        [transformer setName:name];
        [transformer setAttributeType:NSStringAttributeType];
        [transformer setDefaultValue:@""];
        [transformerName setName:@"NSValueTransformerName"];
        [transformerName setAttributeType:NSStringAttributeType];
        [transformerName setDefaultValue:@""];
        [name appendString:@"-changed"];
        if (![[transformer name] isEqualToString:@"NSValueTransformer"] ||
            ![[transformerName name] isEqualToString:@"NSValueTransformerName"] ||
            [transformer attributeType] != NSStringAttributeType ||
            [transformerName attributeType] != NSStringAttributeType ||
            ![[transformer defaultValue] isEqualToString:@""] ||
            ![[transformerName defaultValue] isEqualToString:@""])
        {
            return 3;
        }

        __weak id retainedDefault;
        @autoreleasepool
        {
            // A plain NSObject has no NSCopying implementation.
            id value = [NSObject new];
            retainedDefault = value;
            [transformer setDefaultValue:value];
        }
        @autoreleasepool
        {
            id value = retainedDefault;
            if (!value || [transformer defaultValue] != value ||
                ![[transformerName defaultValue] isEqualToString:@""])
            {
                return 4;
            }
        }
        [transformer setDefaultValue:0];
        if (retainedDefault || [transformer defaultValue])
        {
            return 5;
        }

        const unsigned long wideType = 1UL << 63;
        [transformer setAttributeType:wideType];
        if ([transformer attributeType] != wideType ||
            [transformerName attributeType] != NSStringAttributeType)
        {
            return 6;
        }
    }
    return 0;
}
