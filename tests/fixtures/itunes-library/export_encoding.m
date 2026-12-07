// SPDX-License-Identifier: GPL-3.0-or-later
#import "library_export.h"

int main(int argc, char** argv)
{
    @autoreleasepool
    {
        if (argc != 2)
        {
            return 1;
        }
        NSDictionary* export =
            logic_itunes_read_library_export([NSString stringWithUTF8String:argv[1]]);
        return [export[@"Library Name"] isEqualToString:@"Café"] ? 0 : 2;
    }
}
