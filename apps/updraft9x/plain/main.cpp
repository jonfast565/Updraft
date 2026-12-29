// The setup program of plain installers: a small 32-bit program for Windows 95 to 11 that carries somebody's files, and
// their uninstaller (docs/packager.md). libs/installers puts the files behind it.
#include "Calls.h"
#include "NoRandom.h"
#include "PlainWindow.h"
#include "SystemDll.h"

#include <windows.h>

using namespace updraft::plain_setup;
using updraft::win9x::SystemDll;

namespace
{

// It runs as administrator from the folder with downloads: no DLL that lies there is ever loaded. Start.cpp
// has seen to what is loaded before this.
void trustSystemOnly()
{
    using Limit = BOOL WINAPI(DWORD);

    constexpr DWORD kSystem32 = 0x800;
    if (const auto limit = SystemDll::find<Limit>("kernel32.dll", "SetDefaultDllDirectories"))
    {
        limit(kSystem32);
    }

    if (const auto drop = SystemDll::find<decltype(::SetDllDirectoryA)>("kernel32.dll", "SetDllDirectoryA"))
    {
        drop("");
    }
}

void tell(const std::string& text) // to whoever reads its output, as a script does
{
    const HANDLE to = GetStdHandle(STD_OUTPUT_HANDLE);
    const std::string line = text + "\r\n";
    DWORD written = 0;
    if (to && to != INVALID_HANDLE_VALUE)
    {
        WriteFile(to, line.data(), DWORD(line.size()), &written, nullptr);
    }
}

int silently(Job& job)
{
    const auto goOn = [](int)
    {
        return true;
    };

    const SetupRun::End end = job.run(job.folder(), goOn);

    if (end == SetupRun::End::Failed)
    {
        tell(job.why());
    }

    return int(end);
}

}

int WINAPI WinMain(HINSTANCE program, HINSTANCE, char*, int)
{
    trustSystemOnly();
    updraft::legacy::NoRandom::install(); // before the first check sum
    SetErrorMode(SEM_FAILCRITICALERRORS);

    const Arguments arguments = Arguments::ofProgram();
    Job job(arguments);

    if (!job.problem().empty())
    {
        arguments.silent ? tell(job.problem()) : PlainWindow::say("Setup", job.problem());
        return int(SetupRun::End::Failed);
    }

    if (!job.installs() && !Calls::isNt() && arguments.from.empty())
    {
        WinDisk disk;

        return Remover(disk).goOnAsCopy(arguments.silent) ? 0 : 1;
    }

    return arguments.silent ? silently(job) : int(PlainWindow(program, job).run());
}
