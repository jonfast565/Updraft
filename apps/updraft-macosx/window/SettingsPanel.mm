#import "SettingsPanel.h"

#import "MainView.h"
#include "Question.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/legacy/OwnFile.h"

#include <cstdlib>
#include <unistd.h>

using updraft::base::Crypto;
using updraft::legacy::Contents;
using updraft::legacy::OwnFile;
using updraft::macosx::ClientTask;
using Book = updraft::legacy::SettingsBook;
using Control = Book::Control;
using Do = Book::Do;

namespace
{

constexpr double kWidth = 560;
constexpr double kHeight = 430;
constexpr double kEdge = 20;

}

@interface SettingsPanel (Private)
- (void)start:(const char*)verb with:(const std::string&)text;
- (void)showField;
- (void)showButtons;
@end

@implementation SettingsPanel

// MARK: making the controls

- (NSTextField*)field:(NSTextField*)field in:(NSView*)view
{
    [field setDelegate:(id)self];
    [[field cell] setScrollable:YES];
    [view addSubview:field];
    return [field autorelease];
}

- (NSTextField*)label:(NSRect)frame small:(BOOL)small in:(NSView*)view
{
    NSTextField* field = [[[NSTextField alloc] initWithFrame:frame] autorelease];

    [field setEditable:NO];
    [field setBordered:NO];
    [field setDrawsBackground:NO];

    if (small)
    {
        [field setFont:[NSFont systemFontOfSize:[NSFont smallSystemFontSize]]];
    }

    [view addSubview:field];
    return field;
}

- (NSButton*)button:(NSRect)frame does:(SEL)what in:(NSView*)view
{
    NSButton* one = [[[NSButton alloc] initWithFrame:frame] autorelease];

    [one setButtonType:NSMomentaryPushInButton];
    [one setBezelStyle:NSRoundedBezelStyle];
    [one setTarget:self];
    [one setAction:what];
    [view addSubview:one];
    return one;
}

- (NSPopUpButton*)menu:(NSRect)frame does:(SEL)what called:(NSString*)name in:(NSView*)view
{
    NSPopUpButton* button = [[[NSPopUpButton alloc] initWithFrame:frame pullsDown:NO] autorelease];

    [button setTarget:self];
    [button setAction:what];
    [[button cell] accessibilitySetOverrideValue:name forAttribute:NSAccessibilityDescriptionAttribute];
    [view addSubview:button];
    return button;
}

- (void)addTable:(NSRect)frame in:(NSView*)view
{
    m_table = [[[NSTableView alloc] initWithFrame:NSMakeRect(0, 0, frame.size.width, frame.size.height)] autorelease];

    int n = 0;
    for (NSString* title : { @"Setting", @"Value", @"From" })
    {
        NSTableColumn* column =
            [[[NSTableColumn alloc] initWithIdentifier:[NSString stringWithFormat:@"%d", n++]] autorelease];

        [[column headerCell] setStringValue:title];
        [[column dataCell] setFont:[NSFont systemFontOfSize:[NSFont smallSystemFontSize]]];
        [[column dataCell] setLineBreakMode:NSLineBreakByTruncatingTail];
        [column setEditable:NO];
        [m_table addTableColumn:column];
    }

    [m_table setRowHeight:16];
    [m_table setIntercellSpacing:NSMakeSize(3, 2)];
    [m_table setUsesAlternatingRowBackgroundColors:YES];
    [m_table setAllowsColumnReordering:NO];
    [m_table setDataSource:(id)self];
    [m_table setDelegate:(id)self];
    [m_table setTarget:self];
    [m_table setDoubleAction:@selector(openOrTick:)];
    [m_table accessibilitySetOverrideValue:@"Settings" forAttribute:NSAccessibilityDescriptionAttribute];

    NSScrollView* scroll = [[[NSScrollView alloc] initWithFrame:frame] autorelease];

    [scroll setHasVerticalScroller:YES];
    [scroll setBorderType:NSBezelBorder];
    [scroll setDocumentView:m_table];
    [view addSubview:scroll];
}

- (id)initWithFolder:(const std::string&)folder
{
    self = [super init];
    m_book = new Book(updraft::legacy::Charset::Name::MacRoman);
    m_client = new ClientTask(folder);
    m_lines = new std::vector<Book::Line>;
    m_book->asks(access(folder.c_str(), W_OK) != 0); // then ClientTask asks for the password
    m_book->read(m_client->file(OwnFile::kShown));
    m_panel = [[NSPanel alloc] initWithContentRect:NSMakeRect(0, 0, kWidth, kHeight)
                                         styleMask:NSTitledWindowMask
                                           backing:NSBackingStoreBuffered
                                             defer:NO];
    [m_panel setTitle:@"Preferences"];

    NSView* view = [m_panel contentView];
    const double wide = kWidth - 2 * kEdge;
    const double right = kWidth - kEdge - 150;

    m_views = [self menu:NSMakeRect(kEdge - 3, 389, 240, 26) does:@selector(view:) called:@"Which settings" in:view];
    m_where = [self label:NSMakeRect(kEdge - 3, 393, wide, 17) small:NO in:view];
    [self addTable:NSMakeRect(kEdge, 192, wide, 190) in:view];
    m_label = [self label:NSMakeRect(kEdge - 3, 164, 330, 17) small:NO in:view];
    m_check = [self button:NSMakeRect(kEdge - 2, 138, 340, 20) does:@selector(check:) in:view];
    [m_check setButtonType:NSSwitchButton];
    [m_check setTitle:@"On"];
    m_choice = [self menu:NSMakeRect(kEdge - 3, 134, 260, 26) does:@selector(pick:) called:@"Value" in:view];
    m_typed = [self field:[[NSTextField alloc] initWithFrame:NSMakeRect(kEdge, 137, 340, 22)] in:view];
    m_secret = (NSSecureTextField*)[self field:[[NSSecureTextField alloc] initWithFrame:NSMakeRect(kEdge, 137, 340, 22)]
                                            in:view];

    for (int i = 0; i < Book::kMostButtons; ++i)
    {
        m_do[i] = [self button:NSMakeRect(right - 6, 156 - 30 * i, 162, 32) does:@selector(press:) in:view];
        [m_do[i] setTag:i];
    }

    m_said = [self label:NSMakeRect(kEdge - 3, 58, 340, 70) small:YES in:view];
    m_join = [self button:NSMakeRect(kEdge - 6, 12, 130, 32) does:@selector(chooseFleet:) in:view];
    m_discard = [self button:NSMakeRect(kWidth - 302, 12, 96, 32) does:@selector(discard:) in:view];
    m_close = [self button:NSMakeRect(kWidth - 206, 12, 96, 32) does:@selector(leave:) in:view];
    m_yes = [self button:NSMakeRect(kWidth - 110, 12, 96, 32) does:@selector(enter:) in:view];
    [m_yes setKeyEquivalent:@"\r"];
    [m_close setKeyEquivalent:@"\033"];
    [m_panel setInitialFirstResponder:m_table];
    [self show];
    return self;
}

- (void)dealloc
{
    [m_timer invalidate];
    [m_table setDataSource:nil];
    [m_table setDelegate:nil];
    [m_given release];
    [m_panel release];
    delete m_lines;
    delete m_client;
    delete m_book;
    [super dealloc];
}

- (NSPanel*)panel
{
    return m_panel;
}

- (Book*)book
{
    return m_book;
}

- (BOOL)isSaving
{
    return m_timer != nil;
}

- (void)run
{
    [m_panel center];
    [NSApp runModalForWindow:m_panel];
    [m_panel orderOut:nil];
}

// MARK: what the person does

- (void)view:(id)sender
{
    m_book->setView(int([sender indexOfSelectedItem]));
    [self show];
}

- (void)pick:(id)sender
{
    m_book->pick(int([sender indexOfSelectedItem]));
    [self show];
}

- (void)check:(id)sender
{
    m_book->check([sender state] == NSOnState);
    [self show];
}

- (void)discard:(id)sender
{
    (void)sender;
    m_book->press(Do::Discard);
    [self show];
}

- (void)controlTextDidChange:(NSNotification*)note
{
    if (m_filling)
    {
        return;
    }

    m_book->type([MainView bytes:[[note object] stringValue]]);

    *m_lines = m_book->lines();

    [m_table reloadData];
    [self showButtons];
}

- (void)press:(id)sender
{
    const auto all = m_book->buttons();
    const std::size_t n = std::size_t([sender tag]);

    if (n >= all.size())
    {
        return;
    }

    if (all[n].what != Do::Choose)
    {
        m_book->press(all[n].what);
        [self show];
        return;
    }

    NSOpenPanel* panel = [NSOpenPanel openPanel];

    [panel setCanChooseFiles:NO];
    [panel setCanChooseDirectories:YES];

    if ([panel runModal] != NSOKButton)
    {
        return;
    }

    m_book->type([MainView bytes:[panel filename]]);
    [self show];
}

- (void)openOrTick:(id)sender
{
    (void)sender;

    const auto field = m_book->field();

    if (field.control == Control::Check)
    {
        m_book->check(!field.on);
    }
    else if (field.control == Control::Nothing)
    {
        m_book->press(Do::Open);
    }
    else
    {
        [m_panel makeFirstResponder:field.control == Control::Choice ? (NSView*)m_choice
                                    : field.secret                   ? (NSView*)m_secret
                                                                     : (NSView*)m_typed];
    }

    if (field.control == Control::Check || field.control == Control::Nothing)
    {
        [self show];
    }
}

- (void)enter:(id)sender
{
    (void)sender;

    for (const auto& b : m_book->buttons())
    {
        if (b.what == Do::Add && b.can && [m_typed currentEditor])
        {
            m_book->press(Do::Add);
            [self show];
            return;
        } // the name just typed
    }

    if (m_book->first())
    {
        [self start:"settings" with:m_book->changes()];
        return;
    }

    m_book->press(Do::Done);
    [self show];
}

- (BOOL)ask:(const std::string&)text called:(const std::string&)title button:(const std::string&)button
{
    return [Question ask:{ title, text, button, {} } about:Contents::Action::Check] != nil;
}

- (void)leave:(id)sender
{
    (void)sender;

    if (!m_book->first())
    {
        m_book->press(m_book->foot().back().what);
        [self show];
        return;
    } // Cancel, or Done where there is only that

    const int n = m_book->waiting();
    if (n > 0 && ![self ask:n == 1 ? "One change is not saved." : std::to_string(n) + " changes are not saved."
                     called:"Discard the changes?"
                     button:"Discard"])
    {
        return;
    }

    [NSApp stopModal];
}

- (void)chooseFleet:(id)sender
{
    (void)sender;

    NSOpenPanel* panel = [NSOpenPanel openPanel];

    [panel setTitle:@"Join a Fleet"];

    if ([panel runModal] != NSOKButton)
    {
        return;
    }

    NSData* data = [NSData dataWithContentsOfFile:[panel filename]];
    const std::string file(static_cast<const char*>([data bytes]), [data length]);
    const auto joining = m_book->joining(file);

    if (joining.problem.empty())
    {
        if ([self ask:joining.question called:"Join a Fleet" button:"Join"])
        {
            [self join:file];
        }

        return;
    }

    NSAlert* alert = [[[NSAlert alloc] init] autorelease];

    [alert setMessageText:[MainView string:joining.problem]];
    [alert runModal];
}

- (void)join:(const std::string&)file
{
    [self start:"join" with:file];
}

// MARK: the client does it

- (NSString*)give:(const std::string&)text // in a file that only this person can read
{
    std::string path = std::string([NSTemporaryDirectory() fileSystemRepresentation]) + "/updraft.XXXXXX";
    const int result = mkstemp(path.data());

    if (result < 0)
    {
        return nil;
    }

    const bool all = write(result, text.data(), text.size()) == ssize_t(text.size());
    if (close(result) == 0 && all)
    {
        return [NSString stringWithUTF8String:path.c_str()];
    }

    unlink(path.c_str());
    return nil;
}

- (void)takeBack
{
    if (m_given)
    {
        unlink([m_given fileSystemRepresentation]);
    }

    [m_given release];
    m_given = nil;
}

- (void)start:(const char*)verb with:(const std::string&)text
{
    m_given = [[self give:text] retain];

    if (m_given && m_client->start({ verb, [m_given fileSystemRepresentation], Crypto::sha256Hex(text) }))
    {
        m_book->busy(true);
        m_timer = [NSTimer timerWithTimeInterval:0.15 target:self selector:@selector(watch:) userInfo:nil repeats:YES];

        for (NSString* mode : { NSDefaultRunLoopMode, NSModalPanelRunLoopMode })
        {
            [[NSRunLoop currentRunLoop] addTimer:m_timer forMode:mode];
        }
    }
    else
    {
        m_book->failed(m_given ? "Updraft's client is not installed on this Mac. Run setup.sh first."
                               : "The changes can't be written to a temporary file.");
        [self takeBack];
    }

    [self show];
}

- (void)watch:(NSTimer*)timer
{
    if (m_client->running())
    {
        return;
    }

    [timer invalidate];
    m_timer = nil;
    [self takeBack];

    std::string error;
    const ClientTask::End end = m_client->finish(&error);
    if (end == ClientTask::End::Cancelled)
    {
        m_book->failed("");
    }
    else if (end == ClientTask::End::Failed)
    {
        m_book->failed("Updraft could not start: " + error);
    }
    else
    {
        m_book->ended(m_client->code(), m_client->file("status.ini"));
    }

    m_book->read(m_client->file(OwnFile::kShown));
    [self show];
}

// MARK: what shows

- (NSInteger)numberOfRowsInTableView:(NSTableView*)table
{
    (void)table;
    return NSInteger(m_lines->size());
}

- (id)tableView:(NSTableView*)table objectValueForTableColumn:(NSTableColumn*)column row:(NSInteger)row
{
    (void)table;

    if (row < 0 || std::size_t(row) >= m_lines->size())
    {
        return @"";
    }

    const Book::Line& line = (*m_lines)[std::size_t(row)];
    const int n = [[column identifier] intValue];

    return [MainView string:n == 0 ? line.name : n == 1 ? line.value : line.from];
}

- (void)tableViewSelectionDidChange:(NSNotification*)note
{
    (void)note;

    if (m_filling || [m_table selectedRow] < 0)
    {
        return;
    }

    m_book->choose(int([m_table selectedRow]));
    [self show];
}

- (void)fill:(NSPopUpButton*)menu with:(const std::vector<std::string>&)names at:(int)chosen
{
    [menu removeAllItems];

    for (const std::string& n : names)
    {
        [[menu menu] addItemWithTitle:[MainView string:n]
                               action:NULL
                        keyEquivalent:@""]; // the button itself would leave out a second of the same name
    }

    [menu selectItemAtIndex:chosen];
}

- (void)show
{
    constexpr double kParts[2][3] =
    {
        { 0.50, 0.30, 0.20 },
        { 0.42, 0.58, 0 }
    }; // of the first list, and of those that open in it

    m_filling = YES;

    const bool first = m_book->first();

    [m_views setHidden:!first];
    [m_where setHidden:first];
    [m_where setStringValue:[MainView string:m_book->title()]];

    if (first)
    {
        [self fill:m_views with:m_book->views() at:m_book->view()];
    }

    *m_lines = m_book->lines();

    const double wide = [[m_table enclosingScrollView] contentSize].width - 12;
    int n = 0;
    for (NSTableColumn* column in [m_table tableColumns])
    {
        [column setMinWidth:0];
        [column setWidth:CGFloat(wide * kParts[!first][n++])];
    }

    [m_table reloadData];

    if (m_book->chosen() >= 0)
    {
        [m_table selectRowIndexes:[NSIndexSet indexSetWithIndex:NSUInteger(m_book->chosen())] byExtendingSelection:NO];
        [m_table scrollRowToVisible:m_book->chosen()];
    }
    else
    {
        [m_table deselectAll:nil];
    }

    [self showField];
    [self showButtons];
    m_filling = NO;
}

- (void)showField
{
    const Book::Field otherField = m_book->field();

    const struct
    {
        NSControl* control;
        bool there;
    } fields[] =
    {
        { m_check, otherField.control == Control::Check },
        { m_choice, otherField.control == Control::Choice },
        { m_typed, otherField.control == Control::Text && !otherField.secret },
        { m_secret, otherField.control == Control::Text && otherField.secret }
    };

    for (const auto& [control, there] : fields)
    {
        const BOOL typing = [control currentEditor] != nil;
        if (typing && (!there || !otherField.can))
        {
            [m_panel makeFirstResponder:m_table];
        }

        [control setHidden:!there];
        [control setEnabled:otherField.can];
    }

    [m_label setStringValue:[MainView string:otherField.label]];
    [[m_check cell] accessibilitySetOverrideValue:[MainView string:otherField.label]
                                     forAttribute:NSAccessibilityDescriptionAttribute];
    [m_check setState:otherField.on ? NSOnState : NSOffState];

    if (otherField.control == Control::Choice)
    {
        [self fill:m_choice with:otherField.choices at:otherField.choice];
    }

    for (NSTextField* field : { m_typed, (NSTextField*)m_secret })
    {
        [[field cell] accessibilitySetOverrideValue:[MainView string:otherField.label]
                                       forAttribute:NSAccessibilityDescriptionAttribute];

        NSString* text = otherField.control == Control::Text ? [MainView string:otherField.text] : @"";
        if (![[field stringValue] isEqualToString:text])
        {
            [field setStringValue:text];
        }
    }
}

- (void)set:(NSButton*)button to:(const Book::Button*)b
{
    [button setHidden:b == nullptr];
    [button setEnabled:b && b->can];

    if (b)
    {
        [button setTitle:[MainView string:b->title]];
    }
}

- (void)showButtons
{
    const auto all = m_book->buttons();
    const auto foot = m_book->foot();

    for (std::size_t i = 0; i < std::size_t(Book::kMostButtons); ++i)
    {
        [self set:m_do[i] to:i < all.size() ? &all[i] : nullptr];
    }

    const auto of = [&foot](Do what)
    {
        for (const auto& b : foot)
        {
            if (b.what == what)
            {
                return &b;
            }
        }

        return static_cast<const Book::Button*>(nullptr);
    };

    const Book::Button close
    {
        Do::Cancel,
        "Close",
        m_timer == nil
    };

    [self set:m_join to:of(Do::Join)];
    [self set:m_discard to:of(Do::Discard)];
    [self set:m_yes to:m_book->first() ? of(Do::Save) : of(Do::Done)];
    [self set:m_close to:m_book->first() ? &close : of(Do::Cancel)];
    [m_said setStringValue:m_timer ? @"Saving..." : [MainView string:m_book->about()]];
}

@end
