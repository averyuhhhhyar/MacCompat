// SPDX-License-Identifier: GPL-3.0-or-later
#import <Foundation/NSObject.h>
#import <Foundation/NSString.h>
#include <logic_compat/coredata/descriptors.h>
#include <objc/runtime.h>

@interface NSPropertyDescription : NSObject
@property(nonatomic, copy) NSString* name;
@end

@implementation NSPropertyDescription
@end

@interface NSAttributeDescription : NSPropertyDescription
@property(nonatomic) NSUInteger attributeType;
@property(nonatomic, retain) id defaultValue;
@end

@implementation NSAttributeDescription
@end

void* logic_compat_coredata_property_description_class(void)
{
    return (__bridge void*)objc_lookUpClass("NSPropertyDescription");
}

void* logic_compat_coredata_attribute_description_class(void)
{
    return (__bridge void*)objc_lookUpClass("NSAttributeDescription");
}
