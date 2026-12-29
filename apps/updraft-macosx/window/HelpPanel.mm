#import "HelpPanel.h"

#import "MainView.h"

using updraft::legacy::HelpText;

namespace
{

constexpr double kWidth = 600;
constexpr double kHeight = 400;
constexpr double kListWidth = 180;
constexpr double kMargin = 10;

}

@implementation HelpPanel

- (NSScrollView*)scroll:(NSRect)frame around:(NSView*)view sizing:(NSUInteger)sizing
{
    NSScrollView* scroll = [[[NSScrollView alloc] initWithFrame:frame] autorelease];

    [scroll setHasVerticalScroller:YES];
    [scroll setBorderType:NSBezelBorder];
    [scroll setAutoresizingMask:sizing];
    [scroll setDocumentView:view];
    [[m_panel contentView] addSubview:scroll];
    return scroll;
}

- (void)addTable
{
    const NSRect frame = NSMakeRect(kMargin, kMargin, kListWidth, kHeight - 2 * kMargin);
    NSTableColumn* column = [[[NSTableColumn alloc] initWithIdentifier:@"topic"] autorelease];

    m_table = [[[NSTableView alloc] initWithFrame:NSMakeRect(0, 0, frame.size.width, frame.size.height)] autorelease];
    [column setWidth:kListWidth - 24];
    [column setEditable:NO];
    [m_table addTableColumn:column];
    [m_table setHeaderView:nil];
    [m_table setAllowsEmptySelection:NO];
    [m_table setDataSource:(id)self];
    [m_table setDelegate:(id)self];
    [[m_table cell] accessibilitySetOverrideValue:@"Topics" forAttribute:NSAccessibilityDescriptionAttribute];
    [self scroll:frame around:m_table sizing:NSViewHeightSizable];
}

- (void)addText
{
    const double left = kListWidth + 2 * kMargin;
    const NSRect frame = NSMakeRect(left, kMargin, kWidth - left - kMargin, kHeight - 2 * kMargin);

    m_text =
        [[[NSTextView alloc] initWithFrame:NSMakeRect(0, 0, frame.size.width - 20, frame.size.height)] autorelease];
    [m_text setEditable:NO];
    [m_text setTextContainerInset:NSMakeSize(4, 6)];
    [m_text setFont:[NSFont systemFontOfSize:[NSFont systemFontSize]]];
    [m_text setAutoresizingMask:NSViewWidthSizable];
    [self scroll:frame around:m_text sizing:NSViewWidthSizable | NSViewHeightSizable];
}

- (id)init
{
    self = [super init];
    m_topics = new std::vector<HelpText::Topic>(HelpText::topics());
    m_panel = [[NSPanel alloc] initWithContentRect:NSMakeRect(0, 0, kWidth, kHeight)
                                         styleMask:NSTitledWindowMask | NSClosableWindowMask | NSResizableWindowMask
                                           backing:NSBackingStoreBuffered
                                             defer:NO];
    [m_panel setTitle:@"Updraft Help"];
    [m_panel setReleasedWhenClosed:NO];
    [m_panel setMinSize:NSMakeSize(420, 240)];
    [m_panel setFloatingPanel:NO];
    [self addTable];
    [self addText];
    [m_panel center];
    return self;
}

- (void)dealloc
{
    [m_table setDataSource:nil];
    [m_table setDelegate:nil];
    [m_panel release];
    delete m_topics;
    [super dealloc];
}

- (NSPanel*)panel
{
    return m_panel;
}

- (void)choose:(int)topic
{
    [m_table selectRowIndexes:[NSIndexSet indexSetWithIndex:topic] byExtendingSelection:NO];
    [self tableViewSelectionDidChange:nil];
}

- (void)open:(int)topic
{
    [self choose:topic];
    [m_panel makeKeyAndOrderFront:nil];
}

- (NSInteger)numberOfRowsInTableView:(NSTableView*)table
{
    (void)table;
    return NSInteger(m_topics->size());
}

- (id)tableView:(NSTableView*)table objectValueForTableColumn:(NSTableColumn*)column row:(NSInteger)row
{
    (void)table, (void)column;
    return [MainView string:m_topics->at(std::size_t(row)).title];
}

- (void)tableViewSelectionDidChange:(NSNotification*)note
{
    (void)note;

    const NSInteger row = [m_table selectedRow];
    if (row >= 0)
    {
        [m_text setString:[MainView string:m_topics->at(std::size_t(row)).text]];
        [m_text scrollRangeToVisible:NSMakeRange(0, 0)];
    }
}

@end
