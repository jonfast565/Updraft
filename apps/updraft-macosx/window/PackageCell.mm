#import "PackageCell.h"

#include "updraft/legacy/Shelf.h"

#include <algorithm>

namespace
{

constexpr float kPicture = 32;
constexpr float kLine = 14;

}

@implementation PackageCell

- (void)line:(NSString*)text in:(NSRect)frame marked:(BOOL)marked ink:(NSColor*)ink
{
    NSMutableParagraphStyle* style = [[[NSMutableParagraphStyle alloc] init] autorelease];

    [style setAlignment:NSCenterTextAlignment];
    [style setLineBreakMode:NSLineBreakByTruncatingTail];

    NSDictionary* look = [NSDictionary
        dictionaryWithObjectsAndKeys:[NSFont systemFontOfSize:[NSFont smallSystemFontSize]], NSFontAttributeName,
                                     marked ? [NSColor alternateSelectedControlTextColor] : ink,
                                     NSForegroundColorAttributeName, style, NSParagraphStyleAttributeName, nil];

    if (marked)
    {
        const double wide = std::min(double(frame.size.width), double([text sizeWithAttributes:look].width) + 8);

        [[NSColor alternateSelectedControlColor] set];
        NSRectFill(NSMakeRect(CGFloat(NSMidX(frame) - wide / 2), frame.origin.y, CGFloat(wide), frame.size.height));
    }

    [text drawInRect:NSInsetRect(frame, 2, 0) withAttributes:look];
}

// What of a long name goes to the second line, nil when all of it is on the first.
- (NSString*)restOf:(NSString*)name in:(double)width
{
    NSDictionary* look = [NSDictionary dictionaryWithObject:[NSFont systemFontOfSize:[NSFont smallSystemFontSize]]
                                                     forKey:NSFontAttributeName];

    const auto fits = [&](const std::string& s)
    {
        return [[NSString stringWithUTF8String:s.c_str()] sizeWithAttributes:look].width <= width;
    };

    const auto lines = updraft::legacy::Shelf::wrapped([name UTF8String], fits);

    return lines.size() > 1 ? [NSString stringWithUTF8String:lines[1].c_str()] : nil;
}

- (void)drawWithFrame:(NSRect)frame inView:(NSView*)view
{
    if (![self isEnabled])
    {
        return; // a place without a package
    }

    const BOOL chosen = [self state] == NSOnState;
    NSImage* image = [self image];

    [image setFlipped:[view isFlipped]];
    [image drawInRect:NSMakeRect(NSMidX(frame) - kPicture / 2, frame.origin.y + 4, kPicture, kPicture)
             fromRect:NSZeroRect
            operation:NSCompositeSourceOver
             fraction:1];

    const NSRect first = NSMakeRect(frame.origin.x + 1, frame.origin.y + 39, frame.size.width - 2, kLine);
    const NSRect second = NSOffsetRect(first, 0, kLine);
    NSString* said = [self representedObject];
    NSString* name = [self title];
    NSString* rest = said ? nil : [self restOf:name in:first.size.width - 4];

    if (rest)
    {
        name = [name substringToIndex:[name length] - [rest length] - 1];
    }

    [self line:name in:first marked:chosen ink:[NSColor controlTextColor]];

    if (rest)
    {
        [self line:rest in:second marked:chosen ink:[NSColor controlTextColor]];
    }

    if (said)
    {
        [self line:said in:second marked:NO ink:[NSColor darkGrayColor]];
    }

    if (!chosen || [[view window] firstResponder] != view)
    {
        return;
    }

    [NSGraphicsContext saveGraphicsState];
    NSSetFocusRingStyle(NSFocusRingOnly);
    NSRectFill(NSInsetRect(frame, 3, 2));
    [NSGraphicsContext restoreGraphicsState];
}

@end
