#include "MacPrograms.h"

#import "MainView.h"

#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <unistd.h>

namespace updraft::macosx
{

using legacy::Program;

std::map<int, MacPrograms::Process> MacPrograms::own()
{
    std::map<int, Process> out;
    NSTask* ps = [[[NSTask alloc] init] autorelease];
    NSPipe* pipe = [NSPipe pipe];

    [ps setLaunchPath:@"/bin/ps"];
    [ps setArguments:[NSArray arrayWithObjects:@"-axo", @"pid=,uid=,rss=,lstart=", nil]];
    [ps setStandardOutput:pipe];
    [ps setStandardError:[NSFileHandle fileHandleWithNullDevice]];

    @try
    {
        [ps launch];
    }
    @catch (NSException*)
    {
        return out;
    }

    NSData* data = [[pipe fileHandleForReading] readDataToEndOfFile];

    [ps waitUntilExit];

    std::istringstream lines(std::string(static_cast<const char*>([data bytes]), [data length]));
    for (std::string line; std::getline(lines, line);)
    {
        int process = 0;
        int at = 0;
        long user = -1;
        long long kilobytes = 0;
        if (std::sscanf(line.c_str(), "%d %ld %lld %n", &process, &user, &kilobytes, &at) == 3 &&
            user == long(getuid()) && at > 0)
        {
            out[process] = { line.substr(std::size_t(at)), kilobytes * 1024 };
        }
    }

    return out;
}

bool MacPrograms::ofSystem(NSDictionary* application)
{
    static NSArray* const kTheirs =
        [[NSArray alloc] initWithObjects:@"Finder.app", @"Dock.app", @"loginwindow.app", @"SystemUIServer.app", nil];

    return [[application objectForKey:@"NSApplicationProcessIdentifier"] intValue] == getpid() ||
           [kTheirs containsObject:[[application objectForKey:@"NSApplicationPath"] lastPathComponent]];
}

std::optional<std::vector<Program>> MacPrograms::list(const std::vector<std::string>&)
{
    const auto mine = own();

    if (mine.empty())
    {
        return std::nullopt;
    }

    std::vector<Program> out;

    for (NSDictionary* a in [[NSWorkspace sharedWorkspace] launchedApplications])
    {
        const auto process = mine.find([[a objectForKey:@"NSApplicationProcessIdentifier"] intValue]);

        if (process == mine.end() || ofSystem(a))
        {
            continue;
        }

        Program program;
        program.id = std::to_string(process->first) + ":" + process->second.started; // numbers are used again
        program.name = [MainView bytes:[a objectForKey:@"NSApplicationName"]];
        program.window = "Application";
        program.bytes = process->second.bytes;
        program.force = true;

        out.push_back(program);
    }

    return out;
}

// From 10.6 on the system has a call for it; before, it is an Apple event.
bool MacPrograms::ask(int process)
{
    if (Class running = NSClassFromString(@"NSRunningApplication"))
    {
        id application = [running performSelector:@selector(runningApplicationWithProcessIdentifier:)
                                       withObject:(id)(intptr_t)process];

        return [application performSelector:@selector(terminate)] != nil;
    }

    const pid_t to = process;
    NSAppleEventDescriptor* target = [NSAppleEventDescriptor descriptorWithDescriptorType:typeKernelProcessID
                                                                                    bytes:&to
                                                                                   length:sizeof to];
    NSAppleEventDescriptor* quit = [NSAppleEventDescriptor appleEventWithEventClass:kCoreEventClass
                                                                            eventID:kAEQuitApplication
                                                                   targetDescriptor:target
                                                                           returnID:kAutoGenerateReturnID
                                                                      transactionID:kAnyTransactionID];
    AppleEvent answer = {};

    return AESendMessage([quit aeDesc], &answer, kAENoReply | kAECanInteract | kAECanSwitchLayer, kAEDefaultTimeout) ==
           noErr;
}

std::string MacPrograms::end(const Program& program, bool force)
{
    const auto now = list({});

    if (!now)
    {
        return "What runs can't be read now.";
    }

    bool there = false;

    for (const Program& p : *now)
    {
        there = there || p.id == program.id;
    }

    if (!there)
    {
        return "It has quit already.";
    }

    const int process = std::atoi(program.id.c_str());

    if (force)
    {
        return kill(process, SIGKILL) == 0 || errno == ESRCH ? "" : "Mac OS X did not allow it.";
    }

    return ask(process) ? "" : "Mac OS X could not ask it.";
}

} // namespace updraft::macosx
