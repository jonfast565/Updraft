#include "ShelfView.h"

#import "Controller.h"
#import "MainView.h"
#import "PackageGrid.h"
#include "updraft/legacy/SoftwareIcons.h"

#include <cstring>

using updraft::legacy::Contents;
using updraft::legacy::Shelf;
using updraft::legacy::SoftwareIcons;
using Action = updraft::legacy::Contents::Action;

namespace
{

constexpr auto kTab = Contents::Tab::Software;
NSString* const kViewKey = @"SoftwareView";

}

@implementation ShelfView

- (Shelf&)shelf
{
    return [m_controller contents]->shelf();
}

// MARK: making the controls

- (void)small:(NSControl*)control
{
    [[control cell] setControlSize:NSSmallControlSize];
    [control setFont:[NSFont systemFontOfSize:[NSFont smallSystemFontSize]]];
    [self addSubview:control];
}

- (void)addTop:(NSRect)frame
{
    m_search = [[[NSSearchField alloc] initWithFrame:NSMakeRect(frame.origin.x, frame.origin.y, 118, 19)] autorelease];
    [m_search setTarget:self];
    [m_search setAction:@selector(seek:)];
    [[m_search cell] accessibilitySetOverrideValue:@"Find software" forAttribute:NSAccessibilityDescriptionAttribute];
    [self small:m_search];

    CGFloat x = frame.origin.x + 124;
    for (int i = 0; i < Shelf::kFilters; ++i, x += 104)
    {
        m_filters[i] = [[[NSPopUpButton alloc] initWithFrame:NSMakeRect(x, frame.origin.y - 1, 102, 22)
                                                   pullsDown:NO] autorelease];
        [m_filters[i] setTag:i];
        [m_filters[i] setTarget:self];
        [m_filters[i] setAction:@selector(filter:)];
        [[m_filters[i] cell] accessibilitySetOverrideValue:[MainView string:Shelf::name(Shelf::By(i))]
                                              forAttribute:NSAccessibilityDescriptionAttribute];
        [self small:m_filters[i]];
    }

    m_way = [[[NSSegmentedControl alloc] initWithFrame:NSMakeRect(NSMaxX(frame) - 90, frame.origin.y - 1, 92, 20)]
        autorelease];
    [m_way setSegmentCount:2];
    [m_way setLabel:@"Icons" forSegment:0];
    [m_way setLabel:@"List" forSegment:1];

    for (int i = 0; i < 2; ++i)
    {
        [m_way setWidth:42 forSegment:i];
    }

    [m_way setTarget:self];
    [m_way setAction:@selector(way:)];
    [[m_way cell] accessibilitySetOverrideValue:@"View" forAttribute:NSAccessibilityDescriptionAttribute];
    [self small:m_way];
}

- (void)scroll:(NSView*)inside frame:(NSRect)frame
{
    NSScrollView* scroll = [[[NSScrollView alloc] initWithFrame:frame] autorelease];

    [scroll setHasVerticalScroller:YES];
    [scroll setBorderType:NSBezelBorder];
    [scroll setDocumentView:inside];
    [scroll setDrawsBackground:YES];
    [scroll setBackgroundColor:[NSColor controlBackgroundColor]];
    [self addSubview:scroll];
}

- (void)addList:(NSRect)frame
{
    constexpr float kPicture = 18;

    m_list = [[[NSTableView alloc] initWithFrame:NSMakeRect(0, 0, frame.size.width, frame.size.height)] autorelease];

    const std::vector<Contents::Column>& columns = Contents::columns(kTab);
    NSTableColumn* picture = [[[NSTableColumn alloc] initWithIdentifier:@"-1"] autorelease];

    [[picture headerCell] setStringValue:@""];
    [picture setDataCell:[[[NSImageCell alloc] initImageCell:nil] autorelease]];
    [picture setWidth:kPicture];
    [m_list addTableColumn:picture];

    const double width = frame.size.width - 20 - kPicture - 3 * double(columns.size() + 1); // beside the scroll bar
    int n = 0;
    for (const Contents::Column& c : columns)
    {
        NSTableColumn* column =
            [[[NSTableColumn alloc] initWithIdentifier:[NSString stringWithFormat:@"%d", n++]] autorelease];

        [[column headerCell] setStringValue:[MainView string:c.title]];
        [[column dataCell] setFont:[NSFont systemFontOfSize:[NSFont smallSystemFontSize]]];
        [[column dataCell] setLineBreakMode:NSLineBreakByTruncatingTail];
        [column setWidth:CGFloat(width * c.percent / 100)];
        [column setEditable:NO];
        [m_list addTableColumn:column];
    }

    [m_list setRowHeight:18];
    [m_list setIntercellSpacing:NSMakeSize(3, 2)];
    [m_list setUsesAlternatingRowBackgroundColors:YES];
    [m_list setAllowsColumnReordering:NO];
    [m_list setDataSource:(id)self];
    [m_list setDelegate:(id)self];
    [m_list accessibilitySetOverrideValue:@"Software" forAttribute:NSAccessibilityDescriptionAttribute];
    [self scroll:m_list frame:frame];
}

- (NSButton*)button:(NSString*)title action:(SEL)action frame:(NSRect)frame
{
    NSButton* button = [[[NSButton alloc] initWithFrame:frame] autorelease];

    [button setButtonType:NSMomentaryPushInButton];
    [button setBezelStyle:NSRoundedBezelStyle];
    [button setTitle:title];
    [button setTarget:m_controller];
    [button setAction:action];
    [[m_detail contentView] addSubview:button];
    return button;
}

- (void)addDetail:(NSRect)frame
{
    m_detail = [[[NSBox alloc] initWithFrame:frame] autorelease];
    [self addSubview:m_detail];

    const NSSize size = [[m_detail contentView] bounds].size;

    m_text = [[[NSTextField alloc] initWithFrame:NSMakeRect(6, size.height - 60, size.width - 140, 58)] autorelease];
    [m_text setEditable:NO];
    [m_text setSelectable:NO];
    [m_text setBordered:NO];
    [m_text setDrawsBackground:NO];
    [m_text setFont:[NSFont systemFontOfSize:[NSFont smallSystemFontSize]]];
    [[m_detail contentView] addSubview:m_text];
    m_first = [self button:@"Install"
                    action:@selector(get:)
                     frame:NSMakeRect(size.width - 122, size.height - 34, 118, 32)];
    m_remove = [self button:@"Remove..."
                     action:@selector(perform:)
                      frame:NSMakeRect(size.width - 122, size.height - 62, 118, 32)];
    [m_remove setTag:int(Action::Remove)];
}

- (id)initWithFrame:(NSRect)frame controller:(Controller*)controller
{
    self = [super initWithFrame:frame];
    m_controller = controller;
    m_pictures = [[NSMutableDictionary alloc] init];

    constexpr float kGap = 10;
    constexpr float kDetail = 88;
    constexpr float kTop = 20;
    const float width = float(frame.size.width) - 2 * kGap;
    const float top = float(frame.size.height) - kGap - kTop + 4;
    const NSRect middle = NSMakeRect(kGap, kGap + kDetail + 6, width, top - 6 - (kGap + kDetail + 6));

    [self addTop:NSMakeRect(kGap, top, width, kTop)];
    m_grid = [[[PackageGrid alloc] initWithWidth:width - 19 finder:self] autorelease];
    [m_grid setTarget:self];
    [m_grid setAction:@selector(picked:)];
    [m_grid accessibilitySetOverrideValue:@"Software" forAttribute:NSAccessibilityDescriptionAttribute];
    [self scroll:m_grid frame:middle];
    [self addList:middle];
    [self addDetail:NSMakeRect(kGap, kGap - 4, width, kDetail + 4)];
    [self shelf].icons(![[[NSUserDefaults standardUserDefaults] stringForKey:kViewKey] isEqualToString:@"list"]);
    [self fill];
    return self;
}

- (void)dealloc
{
    [m_list setDataSource:nil];
    [m_list setDelegate:nil];
    [m_pictures release];
    [super dealloc];
}

- (NSButton*)firstButton
{
    return m_first;
}

- (NSView*)packages
{
    return [self shelf].icons() ? (NSView*)m_grid : (NSView*)m_list;
}

// MARK: the pictures

// Both sizes of a package's picture, as they are: Mac OS X lays them on any colour.
- (NSImage*)pictureOf:(const Shelf::Package&)p small:(BOOL)small
{
    NSString* key = [NSString stringWithFormat:@"%s/%s/%d", p.icon.c_str(), p.top.c_str(), small ? -1 : int(p.mark())];

    if (NSImage* known = [m_pictures objectForKey:key])
    {
        return known;
    }

    const std::string kept =
        p.icon.empty() ? std::string()
                       : [m_controller file:std::string(SoftwareIcons::kFolder) + "/" + SoftwareIcons::file(p.icon)];
    const std::string bytes = SoftwareIcons::marked(SoftwareIcons::picture(kept, p.icon, p.top), p.mark());
    const int side = small ? updraft::SoftwareIcon::kSmall : updraft::SoftwareIcon::kLarge;
    NSBitmapImageRep* dots = [[[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL
                                                                      pixelsWide:side
                                                                      pixelsHigh:side
                                                                   bitsPerSample:8
                                                                 samplesPerPixel:4
                                                                        hasAlpha:YES
                                                                        isPlanar:NO
                                                                  colorSpaceName:NSDeviceRGBColorSpace
                                                                     bytesPerRow:4 * side
                                                                    bitsPerPixel:32] autorelease];

    unsigned char* to = [dots bitmapData];
    for (int y = 0; y < side; ++y)
    {
        for (int x = 0; x < side; ++x, to += 4)
        {
            const updraft::SoftwareIcon::Pixel at = updraft::SoftwareIcon::at(bytes, side, x, y);
            const unsigned char dot[] =
            {
                (unsigned char)(at.red * at.opacity / 255), (unsigned char)(at.green * at.opacity / 255),
                (unsigned char)(at.blue * at.opacity / 255), at.opacity
            };

            std::memcpy(to, dot, sizeof dot);
        }
    }

    NSImage* image = [[[NSImage alloc] initWithSize:NSMakeSize(side, side)] autorelease];

    [image addRepresentation:dots];
    [m_pictures setObject:image forKey:key];
    return image;
}

// MARK: filling it

- (void)read
{
    [m_pictures removeAllObjects]; // one that was drawn for want of a picture may be there now
    [self fill];
}

- (void)fillFilters
{
    const Shelf& shelf = [self shelf];
    for (int i = 0; i < Shelf::kFilters; ++i)
    {
        [m_filters[i] removeAllItems];

        // through the menu: the button itself would drop what is there twice
        for (const std::string& name : shelf.choices(Shelf::By(i)))
        {
            [[m_filters[i] menu] addItemWithTitle:[MainView string:name] action:NULL keyEquivalent:@""];
        }

        [m_filters[i] selectItemAtIndex:shelf.filter(Shelf::By(i))];
    }
}

- (void)fillGrid
{
    const Shelf& shelf = [self shelf];

    [m_grid setCount:shelf.count()];

    for (int i = 0; i < shelf.count(); ++i)
    {
        [m_grid setImage:[self pictureOf:shelf.at(i) small:NO]
                    name:[MainView string:shelf.at(i).name]
                   state:[MainView string:shelf.at(i).state.text]
                   shown:!shelf.at(i).said().empty()
                      at:i];
    }

    [m_grid choose:shelf.row()];
}

- (void)fillList
{
    const Shelf& shelf = [self shelf];

    [m_list reloadData];

    for (NSUInteger i = 0; i < [[m_list tableColumns] count]; ++i)
    {
        // no `in`: Mac OS X 10.4 does not have what it needs
        NSTableColumn* column = [[m_list tableColumns] objectAtIndex:i];
        const bool sorted = [[column identifier] intValue] == shelf.sorted();

        [m_list setIndicatorImage:sorted ? [NSImage imageNamed:shelf.descending() ? @"NSDescendingSortIndicator"
                                                                                  : @"NSAscendingSortIndicator"]
                                         : nil
                    inTableColumn:column];

        if (sorted)
        {
            [m_list setHighlightedTableColumn:column];
        }
    }

    if (shelf.row() < 0)
    {
        return [m_list deselectAll:nil];
    }

    [m_list selectRowIndexes:[NSIndexSet indexSetWithIndex:NSUInteger(shelf.row())] byExtendingSelection:NO];
    [m_list scrollRowToVisible:shelf.row()];
}

- (void)fill
{
    const bool icons = [self shelf].icons();

    m_filling = YES;
    [self fillFilters];
    [self fillGrid];
    [self fillList];
    [m_way setSelectedSegment:icons ? 0 : 1];
    [[m_grid enclosingScrollView] setHidden:!icons];
    [[m_list enclosingScrollView] setHidden:icons];
    m_filling = NO;
    [self showState];
}

- (void)showState
{
    const Contents* contents = [m_controller contents];
    const Contents::Detail detail = contents->detail(kTab);
    const Contents::Button first = contents->mainButton(kTab);

    [m_detail
        setTitlePosition:NSNoTitle]; // off and on, or a later Mac OS X cuts the title to the width of the one before
    [m_detail setTitle:[MainView string:detail.title]];
    [m_detail setTitlePosition:NSAtTop];
    [m_text setStringValue:[MainView string:detail.text]];
    [m_first setTitle:first.title.empty() ? @"Install" : [MainView string:first.title]];
    [m_first setEnabled:!first.title.empty() && contents->can(first.action)];
    [m_remove setEnabled:contents->can(Action::Remove)];
}

// MARK: what somebody does

- (void)chosen:(int)row
{
    if (m_filling)
    {
        return;
    }

    [m_controller contents]->choose(row);
    [self showState];
}

- (void)picked:(id)sender
{
    (void)sender;
    [self chosen:[m_grid chosen]];
}

- (void)seek:(id)sender
{
    (void)sender;
    [self shelf].seek([MainView bytes:[m_search stringValue]]);
    [self fill];
}

- (void)filter:(id)sender
{
    [self shelf].filter(Shelf::By([sender tag]), int([sender indexOfSelectedItem]));
    [self fill];
}

- (void)way:(id)sender
{
    [self setIcons:[sender selectedSegment] == 0];
}

- (void)setIcons:(BOOL)icons
{
    NSWindow* window = [self window];
    const BOOL had = [window firstResponder] == [self packages];

    [self shelf].icons(icons);
    [[NSUserDefaults standardUserDefaults] setObject:icons ? @"icons" : @"list" forKey:kViewKey];
    [self fill];

    if (had)
    {
        [window makeFirstResponder:[self packages]];
    }
}

- (void)sort:(int)column
{
    [self shelf].sort(column);
    [self fill];
}

- (void)find
{
    [[self window] makeFirstResponder:m_search];
}

- (void)showEverything
{
    [m_search setStringValue:@""];
    [self shelf].showAll();
    [self fill];
}

- (int)rowStarting:(NSString*)text
{
    return [self shelf].starting([MainView bytes:text]);
}

// MARK: what the list asks and tells

- (NSInteger)numberOfRowsInTableView:(NSTableView*)table
{
    (void)table;
    return [self shelf].count();
}

- (id)tableView:(NSTableView*)table objectValueForTableColumn:(NSTableColumn*)column row:(NSInteger)row
{
    (void)table;

    const Shelf& shelf = [self shelf];
    const int at = [[column identifier] intValue];

    if (row >= shelf.count())
    {
        return nil;
    }

    if (at < 0)
    {
        return [self pictureOf:shelf.at(int(row)) small:YES];
    }

    const std::vector<Contents::Row> rows = [m_controller contents]->rows(kTab);

    return [MainView string:rows[std::size_t(row)][std::size_t(at)]];
}

- (void)tableView:(NSTableView*)table didClickTableColumn:(NSTableColumn*)column
{
    (void)table;

    if ([[column identifier] intValue] >= 0)
    {
        [self sort:[[column identifier] intValue]];
    }
}

- (void)tableViewSelectionDidChange:(NSNotification*)note
{
    (void)note;
    [self chosen:int([m_list selectedRow])];
}

@end
