#import "ShareQuestion.h"

#import "Panel.h"

using Answer = updraft::legacy::Screen::Answer;

@interface ShareQuestion (Private)
- (id)initFor:(const updraft::legacy::Screen::Question&)question;
- (Answer)run;
- (void)count:(NSTimer*)timer;
@end

@implementation ShareQuestion

+ (Answer)ask:(const updraft::legacy::Screen::Question&)question
{
    ShareQuestion* one = [[[ShareQuestion alloc] initFor:question] autorelease];

    return [one run];
}

- (id)initFor:(const updraft::legacy::Screen::Question&)question
{
    self = [super init];
    m_seconds = question.seconds;
    m_panel = [[NSPanel alloc] initWithContentRect:NSMakeRect(0, 0, 440, 130)
                                         styleMask:NSTitledWindowMask
                                           backing:NSBackingStoreBuffered
                                             defer:NO];
    [m_panel setTitle:@"Updraft"];
    [m_panel setLevel:NSStatusWindowLevel];
    [m_panel setHidesOnDeactivate:NO];

    NSView* view = [m_panel contentView];
    NSTextField* who = [Panel label:NSMakeRect(17, 76, 406, 38) in:view];

    [who setStringValue:[Panel string:question.who + " wants to " + question.what + "."]];
    m_left = [Panel label:NSMakeRect(17, 52, 406, 17) in:view];
    [m_left setFont:[NSFont systemFontOfSize:[NSFont smallSystemFontSize]]];

    NSButton* deny = [Panel button:NSMakeRect(242, 12, 92, 32)
                             title:@"Deny"
                            target:self
                            action:@selector(press:)
                                in:view];
    NSButton* allow = [Panel button:NSMakeRect(334, 12, 92, 32)
                              title:@"Allow"
                             target:self
                             action:@selector(press:)
                                 in:view];

    [deny setTag:int(Answer::Denied)];
    [deny setKeyEquivalent:@"\r"];
    [allow setTag:int(Answer::Allowed)];

    if (question.narrows)
    {
        NSButton* see = [Panel button:NSMakeRect(138, 12, 104, 32)
                                title:@"Only see"
                               target:self
                               action:@selector(press:)
                                   in:view];

        [see setTag:int(Answer::OnlySeeing)];
    }

    return self;
}

- (void)dealloc
{
    [m_panel release];
    [super dealloc];
}

- (void)press:(id)sender
{
    [NSApp stopModalWithCode:[sender tag]];
}

- (void)count:(NSTimer*)timer
{
    (void)timer;

    if (--m_seconds <= 0)
    {
        [NSApp stopModalWithCode:int(Answer::Silent)];
        return;
    }

    [m_left setStringValue:[NSString stringWithFormat:@"Denied by itself in %d s.", m_seconds]];
}

- (Answer)run
{
    ++m_seconds;
    [self count:nil];
    m_timer = [NSTimer timerWithTimeInterval:1 target:self selector:@selector(count:) userInfo:nil repeats:YES];
    [[NSRunLoop currentRunLoop] addTimer:m_timer forMode:NSModalPanelRunLoopMode];
    [m_panel center];
    [NSApp activateIgnoringOtherApps:YES];
    NSBeep();

    const NSInteger said = [NSApp runModalForWindow:m_panel];

    [m_timer invalidate];
    [m_panel orderOut:nil];

    for (const Answer one : { Answer::Allowed, Answer::OnlySeeing, Answer::Silent })
    {
        if (said == NSInteger(one))
        {
            return one;
        }
    }

    return Answer::Denied;
}

@end
