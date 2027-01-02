#include "WinRestarter.h"

#include "Launch.h"
#include "NtFeatures.h"
#include "NtSystem.h"
#include "Win.h"

#include <utility>

namespace updraft::win9x
{

WinRestarter::WinRestarter(std::string folder)
    : m_folder(std::move(folder))
{}

std::string WinRestarter::restart()
{
    if (NtSystem::win31())
    {
        return ExitWindowsEx(EWX_REBOOT, 0) ? std::string() : Win::error("Windows did not restart");
    }

    const HWND to = keeper();

    return to && PostMessageA(to, UPDRAFT_KEEPER_RESTART, 0, 0) ? std::string() : "Updraft Keeper doesn't run";
}

HWND WinRestarter::keeper() const
{
    constexpr int kTries = 50;
    constexpr DWORD kStep = 100;

    HWND found = FindWindowA(UPDRAFT_KEEPER_CLASS, nullptr);

    if (found || !Launch::open(m_folder, NtSystem::keeper()))
    {
        return found;
    }

    for (int i = 0; i < kTries && !found; ++i)
    {
        Sleep(kStep);
        found = FindWindowA(UPDRAFT_KEEPER_CLASS, nullptr);
    }

    return found;
}

} // namespace updraft::win9x
