#include "MacClient.h"

#include "MacOSXHost.h"
#include "updraft/legacy/Cli.h"
#include "updraft/legacy/Files.h"

#include <cstdio>

#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>

using namespace updraft;

int MacClient::run(const Words& words)
{
    if (int code = 0; legacy::Cli::answersVersion(words, &code))
    {
        return code;
    }

    umask(022); // everyone may read what the window shows

    const std::string folder = macosx::MacOSXHost::programFolder();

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

    if (const int code = lock(folder); code != 0)
    {
        return code;
    }

    return work(words, folder);
}

// 0, or the exit code when another one runs. The lock is let go when the program ends, however that happens.
int MacClient::lock(const std::string& folder)
{
    const int file = open((folder + "/lock").c_str(), O_CREAT | O_RDWR, 0644);

    if (file < 0)
    {
        std::puts("Cannot write in the client's folder");
        return legacy::Cli::Failed;
    }

    if (flock(file, LOCK_EX | LOCK_NB) != 0)
    {
        std::puts("Updraft is already running");
        return kBusy;
    }

    return 0;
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
