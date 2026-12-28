// SETUP.EXE: installs the client for Windows 3.1 to NT 4 from the packages at its end (legacy::InstallerBox). The same
// program without them is UNINST.EXE in the client's folder.
#include "Backdrop.h"
#include "InstallWizard.h"
#include "NoRandom.h"
#include "RemoveWizard.h"
#include "Uninstaller.h"

#include <windows.h>

using namespace updraft::win9x;

int WINAPI WinMain(HINSTANCE program, HINSTANCE, char* line, int)
{
    updraft::legacy::NoRandom::install(); // before the first check sum
    SetErrorMode(SEM_FAILCRITICALERRORS);

    if (Uninstaller::isIt() && Uninstaller::goOnAsCopy())
    {
        return 0;
    }

    const std::string from = Uninstaller::isIt() ? SetupSystem::programFolder() : Uninstaller::folderFrom(line);
    if (!from.empty())
    {
        Uninstaller::waitFor(from);

        RemoveWizard wizard(program, from);
        const bool ran = wizard.run(nullptr);

        Uninstaller::removeCopy();
        return ran ? 0 : 1;
    }

    char self[MAX_PATH] = "";

    GetModuleFileNameA(nullptr, self, sizeof self - 1);

    const HWND behind = Backdrop::open(program);
    InstallWizard wizard(program, self);
    const bool ran = wizard.run(behind);

    if (behind)
    {
        DestroyWindow(behind);
    }

    return ran ? 0 : 1;
}
