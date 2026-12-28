#import "PackageGrid.h"

#import "PackageCell.h"
#include "updraft/legacy/Shelf.h"

#include <algorithm>

namespace
{

constexpr float kWide = 102;
constexpr float kHigh = 70;

}

@implementation PackageGrid

- (id)initWithWidth:(float)width finder:(id)finder
{
    PackageCell* cell = [[[PackageCell alloc] initTextCell:@""] autorelease];

    [cell setButtonType:NSRadioButton];

    const int columns = std::max(1, int(width / kWide));

    self = [super initWithFrame:NSMakeRect(0, 0, width, kHigh)
                           mode:NSRadioModeMatrix
                      prototype:cell
                   numberOfRows:0
                numberOfColumns:columns];
    m_finder = finder;
    m_typed = [[NSMutableString alloc] init];
    [self setCellSize:NSMakeSize(width / columns, kHigh)];
    [self setIntercellSpacing:NSMakeSize(0, 0)];
    [self setAllowsEmptySelection:YES];
    [self setDrawsBackground:YES];
    [self setBackgroundColor:[NSColor controlBackgroundColor]];
    return self;
}

- (void)dealloc
{
    [m_typed release];
    [super dealloc];
}

- (NSCell*)cellOf:(int)index
{
    return [self cellAtRow:index / [self numberOfColumns] column:index % [self numberOfColumns]];
}

- (void)setCount:(int)count
{
    const int columns = int([self numberOfColumns]);
    const int rows = (count + columns - 1) / columns;

    m_count = count;
    [self deselectAllCells];
    [self renewRows:rows columns:columns];

    for (int i = count; i < rows * columns; ++i)
    {
        NSCell* cell = [self cellOf:i];

        [cell setEnabled:NO];
        [cell setTitle:@""];
        [cell setRepresentedObject:nil];
        [cell setImage:nil];
    }

    [self sizeToCells];
    [self setNeedsDisplay:YES];
}

- (void)setImage:(NSImage*)image name:(NSString*)name state:(NSString*)state shown:(BOOL)shown at:(int)index
{
    NSCell* cell = [self cellOf:index];

    [cell setEnabled:YES];
    [cell setImage:image];
    [cell setTitle:name];
    [cell setRepresentedObject:shown ? state : nil];
    [cell accessibilitySetOverrideValue:[NSString stringWithFormat:@"%@, %@", name, state]
                           forAttribute:NSAccessibilityDescriptionAttribute];
}

- (void)choose:(int)index
{
    if (index < 0 || index >= m_count)
    {
        return [self deselectAllCells];
    }

    [self selectCellAtRow:index / [self numberOfColumns] column:index % [self numberOfColumns]];
    [self scrollCellToVisibleAtRow:index / [self numberOfColumns] column:index % [self numberOfColumns]];
}

- (int)chosen
{
    if (![self selectedCell] || [self selectedRow] < 0)
    {
        return -1;
    }

    const int index = int([self selectedRow] * [self numberOfColumns] + [self selectedColumn]);

    return index < m_count ? index : -1;
}

- (void)choosePerson:(int)index
{
    if (index < 0 || index >= m_count)
    {
        return;
    }

    [self choose:index];
    [self sendAction];
}

- (BOOL)type:(NSString*)letters at:(NSTimeInterval)when
{
    if ([letters length] != 1 || [letters characterAtIndex:0] < ' ' || [letters characterAtIndex:0] == 0x7f ||
        [letters characterAtIndex:0] >= 0xF700)
    {
        return NO;
    }

    if (when - m_typedAt > 1)
    {
        [m_typed setString:@""];
    }

    m_typedAt = when;
    [m_typed appendString:letters];
    [self choosePerson:[m_finder rowStarting:m_typed]];
    return YES;
}

- (void)keyDown:(NSEvent*)event
{
    NSString* letters = [event charactersIgnoringModifiers];
    const unichar key = [letters length] > 0 ? [letters characterAtIndex:0] : 0;
    const int columns = int([self numberOfColumns]);
    const int at = [self chosen];

    const struct
    {
        unichar key;
        int to;
    } moves[] =
    {
        { NSUpArrowFunctionKey, at - columns },
        { NSDownArrowFunctionKey, at + columns },
        { NSLeftArrowFunctionKey, at - 1 },
        { NSRightArrowFunctionKey, at + 1 },
        { NSHomeFunctionKey, 0 },
        { NSEndFunctionKey, m_count - 1 }
    };

    for (const auto& m : moves)
    {
        if (m.key == key)
        {
            return [self choosePerson:at < 0 ? 0 : m.to];
        }
    }

    if (([event modifierFlags] & (NSCommandKeyMask | NSControlKeyMask)) == 0 && [self type:[event characters]
                                                                                        at:[event timestamp]])
    {
        return;
    }

    [super keyDown:event];
}

- (BOOL)becomeFirstResponder
{
    [self setNeedsDisplay:YES];
    return [super becomeFirstResponder];
}

- (BOOL)resignFirstResponder
{
    [self setNeedsDisplay:YES];
    return [super resignFirstResponder];
}

@end
