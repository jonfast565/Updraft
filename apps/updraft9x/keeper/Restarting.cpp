#include "Restarting.h"

#include "Launch.h"
#include "NtFeatures.h"
#include "NtSystem.h"

#include <utility>

namespace updraft::win9x
{

Restarting::Restarting(std::string folder)
    : m_folder(std::move(folder))
{}

void Restarting::begin()
{
    if (isOn())
    {
        return;
    }

    m_looks = 1;
    m_quiet = 0;
    m_asked = 0;

    if (const HWND window = FindWindowA(UPDRAFT_WINDOW_CLASS, nullptr))
    {
        PostMessageA(window, WM_COMMAND, UPDRAFT_WINDOW_EXIT, 0);
    }
}

bool Restarting::isQuiet()
{
    if (FindWindowA(UPDRAFT_WINDOW_CLASS, nullptr))
    {
        return false;
    }

    const HANDLE lock = CreateMutexA(nullptr, FALSE, NtSystem::lockName()); // as ClientLock has it
    const bool isFree = lock && GetLastError() != ERROR_ALREADY_EXISTS;

    if (lock)
    {
        CloseHandle(lock);
    }

    return isFree;
}

void Restarting::look()
{
    ++m_looks;

    if (m_asked)
    {
        return goOn();
    }

    m_quiet = isQuiet() ? m_quiet + 1 : 0;

    if (m_quiet >= kQuiet || m_looks > kPatience)
    {
        m_asked = m_looks;
        ExitWindowsEx(EWX_REBOOT, 0);
    }
}

void Restarting::goOn()
{
    if (m_looks - m_asked < kStaysUp)
    {
        return;
    }

    m_looks = 0;
    Launch::open(m_folder, NtSystem::window(), "/tray");
}

} // namespace updraft::win9x
