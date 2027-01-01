#import "Controller.h"

#import "HelpPanel.h"
#import "MainView.h"
#include "Question.h"
#import "SettingsPanel.h"
#include "ShelfView.h"
#include "updraft/base/BuildVersion.h"
#include "updraft/base/Time.h"
#include "updraft/legacy/FileLine.h"

using updraft::legacy::Contents;
using updraft::macosx::ClientTask;
using Action = updraft::legacy::Contents::Action;

@implementation Controller

- (id)initWithFolder:(NSString*)folder
{
    self = [super init];
    m_contents = new Contents;
    m_programs = new updraft::macosx::MacPrograms;
    m_folder = new std::string([folder fileSystemRepresentation]);
    m_client = new ClientTask(*m_folder);
    m_stopper = new ClientTask(*m_folder);
    m_view = [[MainView alloc] initWithController:self];
    m_window =
        [[NSWindow alloc] initWithContentRect:[m_view frame]
                                    styleMask:NSTitledWindowMask | NSClosableWindowMask | NSMiniaturizableWindowMask
                                      backing:NSBackingStoreBuffered
                                        defer:NO];
    [m_window setTitle:[MainView string:std::string("Updraft ") + updraft::base::BuildVersion::text()]];
    [m_window setContentView:m_view];
    [[m_view tabs] setDelegate:(id)self];
    [m_window setDefaultButtonCell:[[m_view defaultButton] cell]];
    [m_window setInitialFirstResponder:[m_view firstControl]];
    [m_window center];
    return self;
}

- (void)dealloc
{
    [m_timer invalidate];
    [m_looks invalidate];
    [NSObject cancelPreviousPerformRequestsWithTarget:self];
    [[m_view tabs] setDelegate:nil];
    [m_help release];
    [m_window release];
    [m_view release];
    delete m_client;
    delete m_stopper;
    delete m_folder;
    delete m_programs;
    delete m_contents;
    [super dealloc];
}

- (Contents*)contents
{
    return m_contents;
}

- (std::string)file:(const std::string&)name
{
    return m_client->file(name.c_str());
}

- (void)reload
{
    m_contents->read(m_client->file("status.ini"));
    [m_view showAll];
}

// Return presses what the open tab is about.
- (void)tabView:(NSTabView*)tabs didSelectTabViewItem:(NSTabViewItem*)item
{
    (void)tabs, (void)item;

    constexpr double kLookAgain = 3;
    constexpr double kFilesAgain = 1;

    [m_window setDefaultButtonCell:[[m_view defaultButton] cell]];
    [m_looks invalidate];
    m_looks = nil;

    const BOOL files = [m_view isOpen:Contents::Tab::Files];

    if (!files && ![m_view isOpen:Contents::Tab::Programs])
    {
        return;
    }

    [self look];
    m_looks = [NSTimer scheduledTimerWithTimeInterval:files ? kFilesAgain : kLookAgain
                                               target:self
                                             selector:@selector(lookAgain:)
                                             userInfo:nil
                                              repeats:YES];
}

- (void)look
{
    if (![m_view isOpen:Contents::Tab::Files])
    {
        m_contents->look(*m_programs);
        return [m_view showLive:Contents::Tab::Programs];
    }

    if (m_contents->files().read(m_client->file(updraft::legacy::FileLine::kList)))
    {
        [m_view showLive:Contents::Tab::Files];
    }
}

- (void)lookAgain:(NSTimer*)timer
{
    (void)timer;
    [self look];
}

- (void)end:(id)sender
{
    (void)sender;

    constexpr double kUntilItIsGone = 0.7;

    const auto question = m_contents->question(Action::End, updraft::base::Time::now());
    if (!question || ![Question ask:*question about:Action::End])
    {
        return;
    }

    m_contents->endProgram(*m_programs);
    [m_view showLive:Contents::Tab::Programs];
    [self performSelector:@selector(look) withObject:nil afterDelay:kUntilItIsGone];
}

// The client may be at work: what it is to stop is written down for it. Where its folder is an administrator's, a
// client of its own writes it, after the question for the password.
- (void)stopFiles:(id)sender
{
    (void)sender;

    using updraft::legacy::FileLine;

    if (!m_contents->can(Action::Stop) || m_stopper->running())
    {
        return;
    }

    const FileLine::Wished wished = m_contents->files().stop();
    if (!m_client->append(FileLine::kWishes, FileLine::line(wished)))
    {
        m_stopper->start({ "stop-files", std::to_string(wished.number) });
    }

    [m_view showLive:Contents::Tab::Files];
}

+ (void)addSubjects:(NSMenu*)menu to:(id)target
{
    int number = 0;
    for (const std::string& s : Contents::subjects())
    {
        NSMenuItem* item = [menu addItemWithTitle:[MainView string:s + "..."]
                                           action:@selector(askForHelp:)
                                    keyEquivalent:@""];

        [item setTarget:target];
        [item setTag:number++];
    }
}

- (void)chooseSubject:(id)sender
{
    NSMenu* menu = [[[NSMenu alloc] initWithTitle:@""] autorelease];

    [Controller addSubjects:menu to:self];

    const NSPoint corner = [sender convertPoint:NSMakePoint(6, [sender isFlipped] ? NSMaxY([sender bounds]) : 0)
                                         toView:nil];
    NSEvent* there = [NSEvent mouseEventWithType:NSLeftMouseDown
                                        location:corner
                                   modifierFlags:0
                                       timestamp:[[NSApp currentEvent] timestamp]
                                    windowNumber:[m_window windowNumber]
                                         context:nil
                                     eventNumber:0
                                      clickCount:1
                                        pressure:1]; // it may have been the keyboard

    [NSMenu popUpContextMenu:menu withEvent:there forView:sender];
}

- (void)askForHelp:(id)sender
{
    m_contents->about(int([sender tag]));
    [self start:Action::Help];
}

- (void)applicationDidFinishLaunching:(NSNotification*)note
{
    (void)note;
    [self reload];
    [m_window makeKeyAndOrderFront:nil];
}

// launchd may have checked meanwhile.
- (void)applicationDidBecomeActive:(NSNotification*)note
{
    (void)note;

    if (!m_contents->isBusy())
    {
        [self reload];
    }
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication*)application
{
    (void)application;
    return YES;
}

- (void)say:(NSString*)what
{
    NSAlert* alert = [[[NSAlert alloc] init] autorelease];

    [alert setMessageText:what];
    [alert runModal];
}

- (void)start:(Action)action
{
    if (!m_contents->can(action))
    {
        return;
    }

    std::string answer;

    if (const auto question = m_contents->question(action, updraft::base::Time::now()))
    {
        NSString* said = [Question ask:*question about:action];

        if (!said || !m_contents->can(action))
        {
            return;
        }

        answer = [said UTF8String];
    }

    const Contents::Task task = m_contents->task(action, answer);

    if (!m_client->start(task.arguments))
    {
        return [self say:@"Updraft's client is not installed on this Mac. Run setup.sh first."];
    }

    m_contents->busy(task.saying);
    m_timer = [NSTimer scheduledTimerWithTimeInterval:0.15
                                               target:self
                                             selector:@selector(watch:)
                                             userInfo:nil
                                              repeats:YES];
    [m_view showState];
}

- (void)watch:(NSTimer*)timer
{
    if (m_client->running())
    {
        if (m_contents->readProgress(m_client->file("progress.ini")))
        {
            [m_view showProgress];
        }

        return;
    }

    [timer invalidate];
    m_timer = nil;

    std::string error;
    const ClientTask::End end = m_client->finish(&error);

    m_contents->busy("");
    [self reload];

    if (end == ClientTask::End::Busy)
    {
        [self say:@"Updraft is already working. Try again in a while."];
    }

    if (end == ClientTask::End::Failed)
    {
        [self say:[MainView string:"Updraft could not start: " + error]];
    }
}

// Without the build number, which is the version again.
- (void)about:(id)sender
{
    (void)sender;
    [NSApp orderFrontStandardAboutPanelWithOptions:[NSDictionary dictionaryWithObject:@"" forKey:@"Version"]];
}

- (void)settings:(id)sender
{
    (void)sender;

    SettingsPanel* panel = [[SettingsPanel alloc] initWithFolder:*m_folder];

    [panel run];
    [panel release];

    if (!m_contents->isBusy())
    {
        [self reload]; // saving them checks as well
    }
}

- (void)help:(id)sender
{
    (void)sender;

    NSTabView* tabs = [m_view tabs];
    const auto page = Contents::Tab([tabs indexOfTabViewItem:[tabs selectedTabViewItem]]);

    if (!m_help)
    {
        m_help = [[HelpPanel alloc] init];
    }

    [m_help open:updraft::legacy::HelpText::of(page)];
}

- (void)check:(id)sender
{
    (void)sender;
    [self start:Action::Check];
}

- (void)install:(id)sender
{
    (void)sender;
    [self start:Action::Install];
}

- (void)updateAll:(id)sender
{
    (void)sender;
    [self start:Action::UpdateAll];
}

- (void)pause:(id)sender
{
    (void)sender;
    [self start:m_contents->isPaused() ? Action::Resume : Action::Pause];
}

- (void)perform:(id)sender
{
    [self start:Action([sender tag])];
}

- (void)get:(id)sender
{
    (void)sender;
    [self start:m_contents->mainButton(Contents::Tab::Software).action];
}

- (ShelfView*)software
{
    [[m_view tabs] selectTabViewItemAtIndex:int(Contents::Tab::Software)];
    return [m_view shelf];
}

- (void)find:(id)sender
{
    (void)sender;

    if (![m_view find])
    {
        [[self software] find];
    }
}

- (void)showEverything:(id)sender
{
    (void)sender;
    [[self software] showEverything];
}

- (void)view:(id)sender
{
    [[self software] setIcons:[sender tag] == 0];
}

- (void)sort:(id)sender
{
    [[self software] sort:int([sender tag])];
}

- (void)filter:(id)sender
{
    m_contents->filter(Contents::Filter([sender tag]));
    [m_view showAll];
}

- (void)copy:(id)sender
{
    (void)sender;

    const std::string text = m_contents->copied([m_view historyRow]);

    if (text.empty())
    {
        return;
    }

    NSPasteboard* board = [NSPasteboard generalPasteboard];

    [board declareTypes:[NSArray arrayWithObject:NSStringPboardType] owner:nil];
    [board setString:[MainView string:text] forType:NSStringPboardType];
}

// The menu's commands rest with the buttons.
- (BOOL)validateMenuItem:(NSMenuItem*)item
{
    if ([item action] == @selector(check:))
    {
        return m_contents->can(Action::Check);
    }

    if ([item action] == @selector(askForHelp:))
    {
        return m_contents->can(Action::Help);
    }

    if ([item action] == @selector(end:))
    {
        return [m_view isOpen:Contents::Tab::Programs] && m_contents->can(Action::End);
    }

    if ([item action] == @selector(stopFiles:))
    {
        return [m_view isOpen:Contents::Tab::Files] && m_contents->can(Action::Stop);
    }

    if ([item action] == @selector(perform:))
    {
        return m_contents->can(Action([item tag]));
    }

    if ([item action] == @selector(copy:))
    {
        return !m_contents->copied([m_view historyRow]).empty();
    }

    if ([item action] == @selector(filter:))
    {
        [item setState:[item tag] == int(m_contents->filter()) ? NSOnState : NSOffState];
    }

    if ([item action] == @selector(view:))
    {
        [item setState:([item tag] == 0) == m_contents->shelf().icons() ? NSOnState : NSOffState];
    }

    if ([item action] == @selector(sort:))
    {
        [item setState:[item tag] == m_contents->shelf().sorted() ? NSOnState : NSOffState];
    }

    if ([item action] == @selector(pause:))
    {
        [item setState:m_contents->isPaused() ? NSOnState : NSOffState];
    }

    if ([item action] == @selector(pause:))
    {
        return !m_contents->isBusy();
    }

    return [item action] != @selector(updateAll:) || m_contents->can(Action::UpdateAll);
}

@end
