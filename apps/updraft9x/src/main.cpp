// updraft9x.exe: check | install PRODUCT | status. The window (Updraft.exe) starts it and reads status.ini; a person can
// use it from a DOS prompt too. Settings, records and private copies are in the program's folder.
#include "NoRandom.h"
#include "NtSystem.h"
#include "Win9xHost.h"
#include "updraft/lite/Cli.h"
#include "updraft/lite/Files.h"

#include <cstdio>
#include <string>
#include <vector>
#include <windows.h>

using namespace updraft;

int main(int argc, char **argv)
{
    lite::NoRandom::install();
    SetErrorMode(SEM_FAILCRITICALERRORS);   // no CD in the drive is an answer, not a message box
    const std::string folder = win9x::Win9xHost::programFolder();
    const auto end = [](const std::string &why, lite::Cli::Exit code) { std::puts(why.c_str()); return int(code); };
    if (const std::string why = win9x::Win9xHost::distrust(folder); !why.empty()) return end(why, lite::Cli::Exposed);
    // Windows closes it when the program ends, however that happens. No handle: someone else's program holds it.
    if (!CreateMutexA(nullptr, FALSE, win9x::NtSystem::lockName()) || GetLastError() == ERROR_ALREADY_EXISTS) return end("Updraft is already running", lite::Cli::Busy);
    win9x::Win9xHost host;
    lite::Cli cli(host, folder);
    const int code = cli.run(std::vector<std::string>(argv + 1, argv + argc));
    std::fputs(cli.output().c_str(), stdout);
    std::string why;
    if (code == lite::Cli::Usage || lite::Files::write(host, folder + "\\status.ini", cli.view().ini(), &why)) return code;
    return end(why, lite::Cli::NoAccess);
}
