// SPDX-License-Identifier: GPL-3.0-or-later
#import <Foundation/NSObject.h>
#import <Foundation/NSString.h>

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
