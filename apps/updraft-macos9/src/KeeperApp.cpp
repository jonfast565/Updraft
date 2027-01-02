#include "KeeperApp.h"

#include "Mac9Computer.h"
#include "MacApplication.h"
#include "MacFile.h"
#include "MacFolder.h"
#include "MacPrograms.h"
#include "MacSystem.h"

namespace updraft::macos9
{

std::optional<ProcessSerialNumber> KeeperApp::running(OSType creator)
{
    ProcessSerialNumber process = { 0, kNoProcess };
    while (GetNextProcess(&process) == noErr)
    {
        ProcessInfoRec info = {};
        info.processInfoLength = sizeof info;

        if (GetProcessInformation(&process, &info) == noErr && info.processSignature == creator &&
            !MacPrograms::ours(process))
        {
            return process;
        }
    }

    return std::nullopt;
}

std::string KeeperApp::alias(const char* name)
{
    MacFolder at;

    return !MacSystem::before7() && MacSystem::folder('strt', &at.volume, &at.id) ? at.path() + ":" + name
                                                                                  : std::string();
}

void KeeperApp::join(const std::string& folder)
{
    FSSpec file;

    if (MacSystem::before7() || MacFile::spec(folder + ":" + kName, &file) != noErr)
    {
        return;
    }

    FSSpec own;
    FSSpec its;
    const std::string clients = alias("Updraft");
    const bool starts = !clients.empty() && MacFile::spec(clients, &own) == noErr;
    if (starts && MacFile::spec(alias(kName), &its) == fnfErr)
    {
        settle(folder); // a client that updated itself brought it along
    }

    if (!running(kCreator))
    {
        MacApplication::start(file);
    }
}

void KeeperApp::leave()
{
    constexpr int kTries = 20;

    if (MacSystem::before7())
    {
        return;
    }

    Mac9Computer computer;
    for (int i = 0; i < kTries; ++i)
    {
        const auto open = running(kCreator);

        if (!open)
        {
            return;
        }

        if (i == 0)
        {
            MacPrograms::askToQuit(*open);
        }

        computer.wait(250);
    }
}

std::string KeeperApp::settle(const std::string& folder)
{
    legacy::Shortcut shortcut;

    shortcut.path = alias(kName);
    shortcut.target = folder + ":" + kName;

    return shortcut.path.empty() ? std::string() : Mac9Computer().makeShortcut(shortcut);
}

} // namespace updraft::macos9
