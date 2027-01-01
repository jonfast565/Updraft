#import "MainView.h"

#import "Controller.h"
#include "ShelfView.h"

using updraft::legacy::Contents;
using updraft::legacy::View;
using Action = updraft::legacy::Contents::Action;
using Tab = updraft::legacy::Contents::Tab;

namespace
{

// how high the text below a list is: with notes, and without
constexpr CGFloat kDetail = 154;
constexpr CGFloat kAbout = 76;

}

@implementation MainView

+ (NSString*)string:(const std::string&)text
{
    return [[[NSString alloc] initWithBytes:text.data() length:text.size()
                                   encoding:NSMacOSRomanStringEncoding] autorelease];
}

+ (std::string)bytes:(NSString*)text
{
    NSData* data = [text dataUsingEncoding:NSMacOSRomanStringEncoding allowLossyConversion:YES];

    return std::string(static_cast<const char*>([data bytes]), [data length]);
}

// MARK: making the controls

- (NSImageView*)image:(NSRect)frame in:(NSView*)view
{
    NSImageView* image = [[[NSImageView alloc] initWithFrame:frame] autorelease];

    [view addSubview:image];
    return image;
}

- (NSTextField*)label:(NSRect)frame small:(BOOL)small in:(NSView*)view
{
    NSTextField* label = [[[NSTextField alloc] initWithFrame:frame] autorelease];

    [label setEditable:NO];
    [label setSelectable:NO];
    [label setBordered:NO];
    [label setDrawsBackground:NO];
    [label setFont:[NSFont systemFontOfSize:small ? [NSFont smallSystemFontSize] : [NSFont systemFontSize]]];
    [view addSubview:label];
    return label;
}

- (NSButton*)button:(NSString*)title action:(SEL)action frame:(NSRect)frame in:(NSView*)view
{
    NSButton* button = [[[NSButton alloc] initWithFrame:frame] autorelease];

    [button setButtonType:NSMomentaryPushInButton];
    [button setBezelStyle:NSRoundedBezelStyle];
    [button setTitle:title];
    [button setTarget:m_controller];
    [button setAction:action];
    [view addSubview:button];
    return button;
}

- (NSScrollView*)scroll:(NSView*)inside frame:(NSRect)frame in:(NSView*)view
{
    NSScrollView* scroll = [[[NSScrollView alloc] initWithFrame:frame] autorelease];

    [scroll setHasVerticalScroller:YES];
    [scroll setBorderType:NSBezelBorder];
    [scroll setDocumentView:inside];
    [view addSubview:scroll];
    return scroll;
}

- (void)addTable:(int)tab frame:(NSRect)frame in:(NSView*)view
{
    NSTableView* table =
        [[[NSTableView alloc] initWithFrame:NSMakeRect(0, 0, frame.size.width, frame.size.height)] autorelease];

    const std::vector<Contents::Column>& columns = Contents::columns(Tab(tab));
    const double width = frame.size.width - 20 - 3 * double(columns.size()); // beside the scroll bar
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
        [table addTableColumn:column];
    }

    [table setRowHeight:16];
    [table setIntercellSpacing:NSMakeSize(3, 2)];
    [table setUsesAlternatingRowBackgroundColors:YES];
    [table setAllowsColumnReordering:NO];
    [table setAllowsEmptySelection:tab != int(Tab::Updates)];
    [table setDataSource:(id)self];
    [table setDelegate:(id)self];
    [table accessibilitySetOverrideValue:[MainView string:Contents::name(Tab(tab))]
                            forAttribute:NSAccessibilityDescriptionAttribute];
    [self scroll:table frame:frame in:view];
    m_tables[tab] = table;
}

- (void)addSearch:(int)tab frame:(NSRect)frame in:(NSView*)view
{
    NSSearchField* search = [[[NSSearchField alloc] initWithFrame:frame] autorelease];

    [[search cell] setControlSize:NSSmallControlSize];
    [search setFont:[NSFont systemFontOfSize:[NSFont smallSystemFontSize]]];
    [search setTag:tab];
    [search setTarget:self];
    [search setAction:@selector(seek:)];
    [[search cell] accessibilitySetOverrideValue:tab == int(Tab::Updates)    ? @"Find updates"
                                                 : tab == int(Tab::Programs) ? @"Find programs"
                                                 : tab == int(Tab::Files)    ? @"Find files"
                                                                             : @"Find in the history"
                                    forAttribute:NSAccessibilityDescriptionAttribute];
    [view addSubview:search];
    m_search[tab] = search;
}

- (void)addDetail:(NSRect)frame in:(NSView*)view
{
    m_detail = [[[NSBox alloc] initWithFrame:frame] autorelease];
    [view addSubview:m_detail];

    NSView* inside = [m_detail contentView];
    const NSSize size = [inside bounds].size;

    m_icon = [self image:NSMakeRect(8, size.height - 40, 32, 32) in:inside];
    m_text = [self label:NSMakeRect(50, size.height - 48, size.width - 180, 42) small:YES in:inside];
    m_install = [self button:@"Install Now"
                      action:@selector(install:)
                       frame:NSMakeRect(size.width - 122, size.height - 38, 118, 32)
                          in:inside];

    const NSRect notes = NSMakeRect(50, 8, size.width - 62, size.height - 60);

    m_notes =
        [[[NSTextView alloc] initWithFrame:NSMakeRect(0, 0, notes.size.width - 18, notes.size.height)] autorelease];
    [m_notes setEditable:NO];
    [m_notes setFont:[NSFont systemFontOfSize:[NSFont smallSystemFontSize]]];
    [m_notes accessibilitySetOverrideValue:@"Release notes" forAttribute:NSAccessibilityDescriptionAttribute];

    NSView* scroll = [self scroll:m_notes frame:notes in:inside];
    for (NSView* v : { (NSView*)m_icon, (NSView*)m_text, (NSView*)m_install, scroll })
    {
        [v setAutoresizingMask:NSViewMinYMargin]; // the box may be lower
    }
}

// Without notes, what is said needs less room, and the list has the rest.
- (void)arrange
{
    const CGFloat gap = 10;
    NSRect said = [m_detail frame];
    said.size.height = [m_controller contents]->hasNotes() ? kDetail : kAbout;

    if (NSEqualRects(said, [m_detail frame]))
    {
        return;
    }

    [m_detail setFrame:said];

    NSScrollView* list = [m_tables[int(Tab::Updates)] enclosingScrollView];
    NSRect rows = [list frame];
    const CGFloat top = NSMaxY(rows);
    rows.origin.y = NSMaxY(said) + gap;
    rows.size.height = top - rows.origin.y;

    [list setFrame:rows];
    [[list superview] setNeedsDisplay:YES];

    if ([m_tables[int(Tab::Updates)] selectedRow] >= 0)
    {
        [m_tables[int(Tab::Updates)] scrollRowToVisible:[m_tables[int(Tab::Updates)] selectedRow]];
    }
}

- (void)addAbout:(int)tab frame:(NSRect)frame in:(NSView*)view
{
    NSBox* box = m_abouts[tab] = [[[NSBox alloc] initWithFrame:frame] autorelease];

    [view addSubview:box];

    NSView* inside = [box contentView];
    const NSSize size = [inside bounds].size;

    m_marks[tab] = [self image:NSMakeRect(8, size.height - 40, 32, 32) in:inside];
    m_saids[tab] = [self label:NSMakeRect(50, size.height - 48, size.width - 200, 42) small:YES in:inside];

    const SEL does = tab == int(Tab::Programs) ? @selector(end:)
                     : tab == int(Tab::Files)  ? @selector(stopFiles:)
                                               : @selector(chooseSubject:);

    m_acts[tab] = [self button:@"" action:does frame:NSMakeRect(size.width - 142, size.height - 38, 138, 32) in:inside];
}

- (void)addTabs
{
    m_tabs = [[[NSTabView alloc] initWithFrame:NSMakeRect(13, 58, 574, 358)] autorelease];
    [self addSubview:m_tabs];

    const NSRect all = [m_tabs contentRect];
    const CGFloat gap = 10;
    const CGFloat width = all.size.width - 2 * gap;
    const CGFloat detail = kDetail;
    const CGFloat about = kAbout;
    const NSRect inside = NSMakeRect(0, 0, all.size.width, all.size.height);
    for (int i = 0; i < Contents::kTabs; ++i)
    {
        const bool software = i == int(Tab::Software);
        NSTabViewItem* item = [[[NSTabViewItem alloc] initWithIdentifier:nil] autorelease];

        if (software)
        {
            m_shelf = [[[ShelfView alloc] initWithFrame:inside controller:m_controller] autorelease];
        }

        NSView* view = software ? (NSView*)m_shelf : [[[NSView alloc] initWithFrame:inside] autorelease];

        [item setLabel:[MainView string:Contents::name(Tab(i))]];
        [item setView:view];

        const bool acts = i >= int(Tab::Computer);
        const CGFloat bottom = i == int(Tab::Updates) ? detail + 2 * gap : acts ? about + 2 * gap : gap;
        const bool seeks = !software && Contents::canSeek(Tab(i));
        const CGFloat top = all.size.height - gap - (seeks ? 24 : 0);

        if (seeks)
        {
            [self addSearch:i frame:NSMakeRect(gap, top + 7, 200, 19) in:view];
        }

        if (!software)
        {
            [self addTable:i frame:NSMakeRect(gap, bottom, width, top - bottom) in:view];
        }

        if (i == int(Tab::Updates))
        {
            [self addDetail:NSMakeRect(gap, gap, width, detail) in:view];
        }

        if (acts)
        {
            [self addAbout:i frame:NSMakeRect(gap, gap, width, about) in:view];
        }

        [m_tabs addTabViewItem:item];
    }
}

// The logo is read from its file: as the program's own icon, macOS 26 and later put it on a grey plate.
- (void)addHeader
{
    NSImageView* logo = [self image:NSMakeRect(20, 424, 40, 40) in:self];

    [logo setImage:[[[NSImage alloc] initWithContentsOfFile:[[NSBundle mainBundle] pathForResource:@"Updraft"
                                                                                            ofType:@"icns"]]
                       autorelease]];
    [[logo cell] accessibilitySetOverrideValue:@"Logo" forAttribute:NSAccessibilityDescriptionAttribute];

    NSTextField* name = [self label:NSMakeRect(67, 442, 510, 22) small:NO in:self];

    [name setFont:[NSFont boldSystemFontOfSize:16]];
    [name setStringValue:@"Updraft"];
    m_place = [self label:NSMakeRect(67, 425, 510, 17) small:YES in:self];
    [m_place setTextColor:[NSColor darkGrayColor]];
}

- (NSProgressIndicator*)bar:(NSRect)frame named:(NSString*)name
{
    NSProgressIndicator* bar = [[[NSProgressIndicator alloc] initWithFrame:frame] autorelease];

    [bar setControlSize:NSSmallControlSize];
    [bar setHidden:YES];
    [bar accessibilitySetOverrideValue:name forAttribute:NSAccessibilityDescriptionAttribute];
    [self addSubview:bar];
    return bar;
}

- (id)initWithController:(Controller*)controller
{
    self = [super initWithFrame:NSMakeRect(0, 0, 600, 476)];
    m_controller = controller;
    m_rows = new std::vector<Contents::Row>[Contents::kTabs];
    [self addHeader];
    [self addTabs];
    m_status = [self label:NSMakeRect(17, 25, 315, 17) small:YES in:self];
    m_progress = [self bar:NSMakeRect(18, 9, 220, 14) named:@"This package"];
    m_all = [self bar:NSMakeRect(18, 9, 220, 14) named:@"All packages"];
    [m_all setIndeterminate:NO];
    m_check = [self button:@"Check Now" action:@selector(check:) frame:NSMakeRect(340, 16, 120, 32) in:self];
    m_update = [self button:@"Update Now" action:@selector(updateAll:) frame:NSMakeRect(466, 16, 120, 32) in:self];
    return self;
}

- (void)dealloc
{
    for (NSTableView* table : m_tables)
    {
        [table setDataSource:nil];
        [table setDelegate:nil];
    }

    delete[] m_rows;
    [super dealloc];
}

- (NSTabView*)tabs
{
    return m_tabs;
}

- (ShelfView*)shelf
{
    return m_shelf;
}

- (BOOL)isOpen:(Tab)tab
{
    return [m_tabs indexOfTabViewItem:[m_tabs selectedTabViewItem]] == int(tab);
}

- (int)historyRow
{
    return [self isOpen:Tab::History] ? int([m_tables[int(Tab::History)] selectedRow]) : -1;
}

- (NSView*)firstControl
{
    return m_tables[int(Tab::Updates)];
}

- (NSButton*)defaultButton
{
    return [self isOpen:Tab::Software] ? [m_shelf firstButton] : m_update;
}

// MARK: filling them

- (void)show:(const Contents::Detail&)detail box:(NSBox*)box icon:(NSImageView*)image text:(NSTextField*)text
{
    const bool stop = detail.tone == View::Tone::Danger;
    const bool caution = detail.tone == View::Tone::Warning;
    const OSType icon = stop ? kAlertStopIcon : caution ? kAlertCautionIcon : kAlertNoteIcon;

    [box setTitlePosition:NSNoTitle]; // off and on, or a later Mac OS X cuts the title to the width of the one before
    [box setTitle:[MainView string:detail.title]];
    [box setTitlePosition:NSAtTop];
    [[image cell] accessibilitySetOverrideValue:stop      ? @"Problem"
                                                : caution ? @"Caution"
                                                          : @"Note"
                                   forAttribute:NSAccessibilityDescriptionAttribute];
    [image setImage:[[NSWorkspace sharedWorkspace] iconForFileType:NSFileTypeForHFSTypeCode(icon)]];
    [text setStringValue:[MainView string:detail.text]];
}

- (void)showAbout:(int)tab
{
    const Contents* contents = [m_controller contents];
    const Contents::Button act = contents->mainButton(Tab(tab));

    [self show:contents->detail(Tab(tab)) box:m_abouts[tab] icon:m_marks[tab] text:m_saids[tab]];
    [m_acts[tab] setTitle:[MainView string:act.title]];
    [m_acts[tab] setHidden:act.title.empty()];
    [m_acts[tab] setEnabled:contents->can(act.action)];
}

- (void)showLive:(Contents::Tab)tab
{
    [self fill:int(tab)];
    [self showAbout:int(tab)];
}

- (void)showDetail
{
    [self arrange];

    const Contents::Detail detail = [m_controller contents]->detail();

    [self show:detail box:m_detail icon:m_icon text:m_text];
    [m_notes setString:[MainView string:detail.notes]];
    [m_notes scrollRangeToVisible:NSMakeRange(0, 0)];
    [[m_notes enclosingScrollView] setHidden:detail.notes.empty()];
}

- (void)showProgress
{
    const Contents* contents = [m_controller contents];
    const updraft::legacy::Bars& bars = contents->bars();
    const bool busy = contents->isBusy();
    const bool two = busy && bars.several();

    [m_status setStringValue:[MainView string:contents->status()]];
    [m_status setFrameOrigin:NSMakePoint(17, two ? 39 : 25)];
    [m_progress setFrameOrigin:NSMakePoint(18, two ? 24 : 9)];
    [m_progress setHidden:!busy];
    [m_progress setIndeterminate:bars.percent() < 0];
    [m_progress setDoubleValue:bars.percent()];
    busy&& bars.percent() < 0 ? [m_progress startAnimation:nil] : [m_progress stopAnimation:nil];
    [m_all setHidden:!two];
    [m_all setDoubleValue:bars.all()];
}

- (void)showState
{
    const Contents* contents = [m_controller contents];

    [self showProgress];
    [m_place setStringValue:[MainView string:contents->place()]];
    [m_install setEnabled:contents->can(Action::Install)];
    [m_check setEnabled:contents->can(Action::Check)];
    [m_update setEnabled:contents->can(Action::UpdateAll)];

    for (const Tab tab : { Tab::Computer, Tab::Programs, Tab::Files })
    {
        [self showAbout:int(tab)];
    }

    [m_shelf showState];
}

- (void)showAll
{
    for (int i = 0; i < Contents::kTabs; ++i)
    {
        [self fill:i];
    }

    [m_shelf read];
    [self showDetail];
    [self showState];
}

- (void)fill:(int)tab
{
    if (tab >= int(Tab::Programs))
    {
        return [self fillLive:Tab(tab)];
    }

    Contents* contents = [m_controller contents];
    const int row = contents->row();

    m_rows[tab] = contents->rows(Tab(tab));
    [m_tables[tab] reloadData];

    if (tab == int(Tab::Updates) && row < int(m_rows[tab].size()))
    {
        [m_tables[tab] selectRowIndexes:[NSIndexSet indexSetWithIndex:NSUInteger(row)] byExtendingSelection:NO];
        [m_tables[tab] scrollRowToVisible:row];
    }

    contents->select(row); // the table may have chosen another meanwhile
}

// What changes by itself: only what is new is drawn, and the choice stays.
- (void)fillLive:(Tab)tab
{
    const Contents* contents = [m_controller contents];
    NSTableView* table = m_tables[int(tab)];
    std::vector<Contents::Row>& shown = m_rows[int(tab)];
    std::vector<Contents::Row> rows = contents->rows(tab);
    const int row = tab == Tab::Files ? contents->files().row() : contents->running().row();

    if (rows != shown)
    {
        shown.clear();
        [table deselectAll:nil]; // while there is nothing to choose, so nobody takes it for a choice
        shown = std::move(rows);
        [table reloadData];
    }

    if (row < 0)
    {
        [table deselectAll:nil];
    }
    else if ([table selectedRow] != row)
    {
        [table selectRowIndexes:[NSIndexSet indexSetWithIndex:NSUInteger(row)] byExtendingSelection:NO];
    }
}

- (void)seek:(id)sender
{
    const int tab = int([sender tag]);

    [m_controller contents]->seek(Tab(tab), [MainView bytes:[sender stringValue]]);
    [self fill:tab];
    [self showDetail];
    [self showState];
}

- (BOOL)find
{
    for (NSSearchField* search : m_search)
    {
        if (search && [self isOpen:Tab([search tag])])
        {
            return [[self window] makeFirstResponder:search];
        }
    }

    return NO;
}

// MARK: what the tables ask and tell

- (int)tabOf:(id)table
{
    for (int i = 0; i < Contents::kTabs; ++i)
    {
        if (m_tables[i] == table)
        {
            return i;
        }
    }

    return 0;
}

- (NSInteger)numberOfRowsInTableView:(NSTableView*)table
{
    return NSInteger(m_rows[[self tabOf:table]].size());
}

- (id)tableView:(NSTableView*)table objectValueForTableColumn:(NSTableColumn*)column row:(NSInteger)row
{
    const std::vector<Contents::Row>& rows = m_rows[[self tabOf:table]];
    const std::size_t at = std::size_t([[column identifier] intValue]);

    return std::size_t(row) < rows.size() && at < rows[std::size_t(row)].size() ? [MainView
                                                                                      string:rows[std::size_t(row)][at]]
                                                                                : @"";
}

- (void)tableViewSelectionDidChange:(NSNotification*)note
{
    NSTableView* table = [note object];

    if (table == m_tables[int(Tab::Programs)] && [table selectedRow] >= 0)
    {
        [m_controller contents]->running().choose(int([table selectedRow]));
        return [self showAbout:int(Tab::Programs)];
    }

    if (table == m_tables[int(Tab::Files)] && [table selectedRow] >= 0)
    {
        [m_controller contents]->files().choose(int([table selectedRow]));
        return [self showAbout:int(Tab::Files)];
    }

    if (table != m_tables[int(Tab::Updates)] || [table selectedRow] < 0)
    {
        return;
    }

    [m_controller contents]->select(int([table selectedRow]));
    [self showDetail];
    [self showState];
}

@end
