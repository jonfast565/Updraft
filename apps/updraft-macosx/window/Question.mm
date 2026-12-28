#include "Question.h"

#import "MainView.h"
#include "updraft/base/Time.h"

using updraft::legacy::Contents;

@interface Question (Private)
- (id)initFor:(const Contents::Question&)question about:(Contents::Action)action;
- (NSString*)run;
- (void)check; // says why the line cannot be used
@end

@implementation Question

+ (BOOL)confirm:(const Contents::Question&)question
{
    NSAlert* alert = [[[NSAlert alloc] init] autorelease];

    [alert setMessageText:[MainView string:question.title]];
    [alert setInformativeText:[MainView string:question.text]];
    [[alert addButtonWithTitle:[MainView string:question.button]] setKeyEquivalent:@""];
    [[alert addButtonWithTitle:@"Cancel"] setKeyEquivalent:@"\r"]; // Return changes nothing
    return [alert runModal] == NSAlertFirstButtonReturn;
}

+ (NSString*)ask:(const Contents::Question&)question about:(Contents::Action)action
{
    if (!question.line)
    {
        return [self confirm:question] ? @"" : nil;
    }

    Question* one = [[[Question alloc] initFor:question about:action] autorelease];

    return [one run];
}

- (NSTextField*)label:(NSRect)frame text:(NSString*)text in:(NSView*)view
{
    NSTextField* field = [[[NSTextField alloc] initWithFrame:frame] autorelease];

    [field setStringValue:text];
    [field setEditable:NO];
    [field setBordered:NO];
    [field setDrawsBackground:NO];
    [view addSubview:field];
    return field;
}

- (NSButton*)button:(NSRect)frame title:(NSString*)title key:(NSString*)key action:(SEL)action in:(NSView*)view
{
    NSButton* one = [[[NSButton alloc] initWithFrame:frame] autorelease];

    [one setBezelStyle:NSRoundedBezelStyle];
    [one setTitle:title];
    [one setKeyEquivalent:key];
    [one setTarget:self];
    [one setAction:action];
    [view addSubview:one];
    return one;
}

- (id)initFor:(const Contents::Question&)question about:(Contents::Action)action
{
    self = [super init];
    m_action = action;
    m_needed = question.needed;
    m_panel = [[NSPanel alloc] initWithContentRect:NSMakeRect(0, 0, 420, 168)
                                         styleMask:NSTitledWindowMask
                                           backing:NSBackingStoreBuffered
                                             defer:YES];
    [m_panel setTitle:[MainView string:question.title]];

    NSView* view = [m_panel contentView];

    [self label:NSMakeRect(17, 111, 386, 40) text:[MainView string:question.text] in:view];
    m_line = [[[NSTextField alloc] initWithFrame:NSMakeRect(20, 80, 380, 22)] autorelease];
    [m_line setStringValue:[MainView string:question.answer]];
    [m_line setDelegate:(id)self];
    [view addSubview:m_line];
    m_problem = [self label:NSMakeRect(17, 54, 386, 17) text:@"" in:view];
    [m_problem setFont:[NSFont systemFontOfSize:[NSFont smallSystemFontSize]]];
    m_yes = [self button:NSMakeRect(314, 12, 92, 32)
                   title:[MainView string:question.button]
                     key:@"\r"
                  action:@selector(yes:)
                      in:view];
    [self button:NSMakeRect(222, 12, 92, 32) title:@"Cancel" key:@"\033" action:@selector(no:) in:view];
    [m_panel setInitialFirstResponder:m_line];
    [self check];
    return self;
}

- (void)dealloc
{
    [m_panel release];
    [super dealloc];
}

- (NSString*)typed
{
    return [[m_line stringValue] stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceCharacterSet]];
}

- (void)controlTextDidChange:(NSNotification*)note
{
    (void)note;
    [self check];
}

- (void)check
{
    const std::string why =
        Contents::problem(m_action, [[self typed] UTF8String], updraft::base::Time::now(), m_needed);

    [m_problem setStringValue:[MainView string:why]];
    [m_yes setEnabled:why.empty()];
}

- (void)yes:(id)sender
{
    [self check]; // once more: a time can pass meanwhile

    if ([m_yes isEnabled])
    {
        [NSApp stopModalWithCode:1];
    }

    (void)sender;
}

- (void)no:(id)sender
{
    (void)sender;
    [NSApp stopModalWithCode:0];
}

- (NSString*)run
{
    [m_panel center];

    const BOOL yes = [NSApp runModalForWindow:m_panel] == 1;
    NSString* answer = [[[self typed] retain] autorelease];

    [m_panel orderOut:nil];
    return yes ? answer : nil;
}

@end
