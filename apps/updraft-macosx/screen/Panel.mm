#import "Panel.h"

@implementation Panel

+ (NSString*)string:(const std::string&)text
{
    NSString* out = [NSString stringWithUTF8String:text.c_str()];

    return out ? out : @"";
}

+ (NSTextField*)label:(NSRect)frame in:(NSView*)view
{
    NSTextField* field = [[[NSTextField alloc] initWithFrame:frame] autorelease];

    [field setEditable:NO];
    [field setSelectable:NO];
    [field setBordered:NO];
    [field setDrawsBackground:NO];
    [field setFont:[NSFont systemFontOfSize:[NSFont systemFontSize]]];
    [view addSubview:field];
    return field;
}

+ (NSButton*)button:(NSRect)frame title:(NSString*)title target:(id)target action:(SEL)action in:(NSView*)view
{
    NSButton* one = [[[NSButton alloc] initWithFrame:frame] autorelease];

    [one setBezelStyle:NSRoundedBezelStyle];
    [one setTitle:title];
    [one setTarget:target];
    [one setAction:action];
    [view addSubview:one];
    return one;
}

@end
