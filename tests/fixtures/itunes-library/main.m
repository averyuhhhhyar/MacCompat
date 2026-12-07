// SPDX-License-Identifier: GPL-3.0-or-later
__attribute__((objc_root_class))
@interface NSObject
@end
@interface NSString : NSObject
+ (instancetype)stringWithUTF8String:(const char*)text;
- (signed char)isEqualToString:(NSString*)other;
- (NSString*)stringByAppendingPathComponent:(NSString*)component;
- (unsigned long)length;
@end
@interface NSURL : NSObject
- (signed char)isFileURL;
- (NSString*)path;
@end
@interface NSError : NSObject
- (NSString*)localizedDescription;
@end
@interface ITLibrary : NSObject
+ (instancetype)libraryWithAPIVersion:(NSString*)version error:(NSError**)error;
- (NSURL*)musicFolderLocation;
- (NSURL*)mediaFolderLocation;
@end

int main(int argc, char** argv)
{
    if (argc < 2)
    {
        return 1;
    }
    @autoreleasepool
    {
        const char mode = argv[1][0];
        NSString* version = mode == 'v' ? @"2.0" : @"1.0";
        ITLibrary* library;
        NSError* error = 0;
        @autoreleasepool
        {
            library = [ITLibrary libraryWithAPIVersion:version error:&error];
        }
        if (mode == 'f' || mode == 'v')
        {
            if (library || !error.localizedDescription.length ||
                [ITLibrary libraryWithAPIVersion:version error:0])
            {
                return 2;
            }
            return 73;
        }
        if (!library || error)
        {
            return 3;
        }
        NSURL* folder = library.musicFolderLocation;
        if (mode == 'n')
        {
            return !folder && !library.mediaFolderLocation ? 73 : 4;
        }
        if (mode != 's' || argc != 3)
        {
            return 1;
        }
        NSString* destination = [folder.path stringByAppendingPathComponent:@"Import"];
        if (!folder.isFileURL ||
            ![destination isEqualToString:[NSString stringWithUTF8String:argv[2]]] ||
            ![library.mediaFolderLocation.path isEqualToString:folder.path])
        {
            return 5;
        }
        return 73;
    }
}
