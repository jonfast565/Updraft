#include "MacClient.h"

#include "FolderLock.h"
#include "MacOSXHost.h"
#include "updraft/legacy/Cli.h"
#include "updraft/legacy/Files.h"
#include "updraft/legacy/Watch.h"

#include <cstdio>

#include <sys/stat.h>
#include <unistd.h>

using namespace updraft;

int MacClient::run(const Words& words)
{
    if (int code = 0; legacy::Cli::answersVersion(words, &code))
    {
        return code;
    }

    umask(022); // everyone may read what the window shows

    const std::string folder = macosx::MacOSXHost::programFolder();

    return words.size() == 1 && words[0] == "watch" ? watch(folder) : once(words, folder);
}

int MacClient::once(const Words& words, const std::string& folder)
{
    if (const std::string why = macosx::MacOSXHost::distrust(folder); !why.empty())
    {
        std::puts(why.c_str());
        return legacy::Cli::Failed;
    }

    macosx::MacOSXHost host;
    if (int code = 0; legacy::Cli::stopsFiles(host, folder, words, &code))
    {
        return code;
    }

    constexpr int kPatience = 6; // for one that only asks the server
    const FolderLock lock(folder, kPatience);
    if (!lock)
    {
        std::puts(lock.canWrite() ? "Updraft is already running" : "Cannot write in the client's folder");
        return lock.canWrite() ? kBusy : int(legacy::Cli::Failed);
    }

    return work(words, folder);
}

// Ends only once the program was replaced: launchd starts the new one. The lock is held for each question alone, so
// that the window's clients get their turn.
int MacClient::watch(const std::string& folder)
{
    macosx::MacOSXHost host;
    legacy::Cli cli(host, folder);
    legacy::Watch watch(host, cli);
    const std::string program = folder + "/updraft-client";
    struct stat mine = {};
    struct stat now = {};

    stat(program.c_str(), &mine);

    do
    {
        if (isDue(watch, cli, folder))
        {
            once({ "check" }, folder);
            std::fflush(stdout);
            watch.checked();
        }

        sleep(unsigned(legacy::Watch::kOften));
    } while (stat(program.c_str(), &now) != 0 || (now.st_ino == mine.st_ino && now.st_mtime == mine.st_mtime));

    return legacy::Cli::Ok;
}

bool MacClient::isDue(legacy::Watch& watch, legacy::Cli& cli, const std::string& folder)
{
    const FolderLock lock(folder, 0);
    if (!lock || !macosx::MacOSXHost::distrust(folder).empty())
    {
        return false;
    }

    cli.refresh();
    return watch.wants();
}

int MacClient::work(const Words& words, const std::string& folder)
{
    macosx::MacOSXHost host;
    legacy::Cli cli(host, folder);
    const int code = cli.run(words);

    std::fputs(cli.output().c_str(), stdout);

    std::string why;

    if (code == legacy::Cli::Usage || legacy::Files::write(host, folder + "/status.ini", cli.view().ini(), &why))
    {
        return code;
    }

    std::puts(why.c_str());
    return legacy::Cli::Failed;
}
