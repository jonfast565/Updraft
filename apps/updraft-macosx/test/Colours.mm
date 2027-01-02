#import "Colours.h"

#import <Cocoa/Cocoa.h>
#include <cstdio>
#include <dlfcn.h>

@implementation Colours

- (void)drawRect:(NSRect)all
{
    NSColor* const three[] = { [NSColor redColor], [NSColor greenColor], [NSColor blueColor] };
    for (int i = 0; i < 3; ++i)
    {
        [three[i] set];
        NSRectFill(NSMakeRect(i * all.size.width / 3, 0, all.size.width / 3, all.size.height));
    }
}

@end
