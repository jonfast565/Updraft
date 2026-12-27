// updraft-client: check | install PRODUCT | install-all | status. launchd starts it as root now and then, and the
// window (Updraft.app) with an administrator's password. Settings, records and private copies are in the program's
// folder,
// /Library/Application Support/Updraft, which only root can change; status.ini there is what the window shows.
#include "MacOSXHost.h"
#include "NoRandom.h"
#include "updraft/legacy/Cli.h"
#include "updraft/legacy/Files.h"

#include <cstdio>
#include <string>
#include <vector>

#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>

using namespace updraft;

int main(int argc, char** argv)
{
    constexpr int kBusy = 3;
    legacy::NoRandom::install();
    const std::vector<std::string> words(argv + 1, argv + argc);

    if (int code = 0; legacy::Cli::answersVersion(words, &code))
    {
        return code;
    }

    umask(022); // everyone may read what the window shows
    macosx::MacOSXHost host;
    const std::string folder = macosx::MacOSXHost::programFolder();

    if (const std::string why = macosx::MacOSXHost::distrust(folder); !why.empty())
    {
        std::puts(why.c_str());
        return legacy::Cli::Failed;
    }

    const int lock =
        open((folder + "/lock").c_str(), O_CREAT | O_RDWR, 0644); // let go when the program ends, however that happens
    if (lock < 0 || flock(lock, LOCK_EX | LOCK_NB) != 0)
    {
        std::puts(lock < 0 ? "Cannot write in the client's folder" : "Updraft is already running");
        return lock < 0 ? int(legacy::Cli::Failed) : kBusy;
    }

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
