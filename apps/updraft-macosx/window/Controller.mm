#include "Controller.h"

#include "MainView.h"

using updraft::lite::Contents;
using updraft::macosx::ClientTask;
using Action = updraft::lite::Contents::Action;

@implementation Controller

- (id)initWithFolder:(NSString *)folder
{
    self = [super init];
    m_contents = new Contents;
    m_client = new ClientTask([folder fileSystemRepresentation]);
    m_view = [[MainView alloc] initWithController:self];
    m_window = [[NSWindow alloc] initWithContentRect:[m_view frame] styleMask:NSTitledWindowMask | NSClosableWindowMask | NSMiniaturizableWindowMask
                                             backing:NSBackingStoreBuffered defer:NO];
    [m_window setTitle:@"Updraft"];
    [m_window setContentView:m_view];
    [m_window setDefaultButtonCell:[[m_view defaultButton] cell]];
    [m_window setInitialFirstResponder:[m_view firstControl]];
    [m_window center];
    return self;
}

- (void)dealloc
{
    [m_timer invalidate];
    [m_window release];
    [m_view release];
    delete m_client;
    delete m_contents;
    [super dealloc];
}

- (Contents *)contents { return m_contents; }

- (void)reload
{
    m_contents->read(m_client->status());
    [m_view showAll];
}

- (void)applicationDidFinishLaunching:(NSNotification *)note
{
    (void)note;
    [self reload];
    [m_window makeKeyAndOrderFront:nil];
}

// launchd may have checked meanwhile.
- (void)applicationDidBecomeActive:(NSNotification *)note
{
    (void)note;
    if (!m_contents->isBusy()) [self reload];
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)application
{
    (void)application;
    return YES;
}

- (void)say:(NSString *)what
{
    NSAlert *alert = [[[NSAlert alloc] init] autorelease];
    [alert setMessageText:what];
    [alert runModal];
}

- (void)start:(Action)action
{
    if (!m_contents->can(action)) return;
    const Contents::Task task = m_contents->task(action);
    if (!m_client->start(task.arguments)) return [self say:@"Updraft's client is not installed on this Mac. Run setup.sh first."];
    m_contents->busy(task.saying);
    m_timer = [NSTimer scheduledTimerWithTimeInterval:0.15 target:self selector:@selector(watch:) userInfo:nil repeats:YES];
    [m_view showState];
}

- (void)watch:(NSTimer *)timer
{
    if (m_client->running()) return;
    [timer invalidate];
    m_timer = nil;
    std::string error;
    const ClientTask::End end = m_client->finish(&error);
    m_contents->busy("");
    [self reload];
    if (end == ClientTask::End::Busy) [self say:@"Updraft is already working. Try again in a while."];
    if (end == ClientTask::End::Failed) [self say:[MainView string:"Updraft could not start: " + error]];
}

// Without the build number, which is the version again.
- (void)about:(id)sender
{
    (void)sender;
    [NSApp orderFrontStandardAboutPanelWithOptions:[NSDictionary dictionaryWithObject:@"" forKey:@"Version"]];
}

- (void)check:(id)sender { (void)sender; [self start:Action::Check]; }
- (void)install:(id)sender { (void)sender; [self start:Action::Install]; }
- (void)updateAll:(id)sender { (void)sender; [self start:Action::UpdateAll]; }

// The menu's commands rest with the buttons.
- (BOOL)validateMenuItem:(NSMenuItem *)item
{
    if ([item action] == @selector(check:)) return m_contents->can(Action::Check);
    if ([item action] == @selector(install:)) return m_contents->can(Action::Install);
    return [item action] != @selector(updateAll:) || m_contents->can(Action::UpdateAll);
}

@end
