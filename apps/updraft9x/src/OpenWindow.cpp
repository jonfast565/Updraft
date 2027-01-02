#include "OpenWindow.h"

#include "Launch.h"
#include "NtFeatures.h"
#include "NtSystem.h"

namespace updraft::win9x
{

OpenWindow::OpenWindow(std::string folder)
    : m_folder(std::move(folder))
{
    constexpr DWORD kPatience = 15000;

    closeKeeper();

    const HWND window = FindWindowA(UPDRAFT_WINDOW_CLASS, nullptr);

    if (!window)
    {
        return;
    }

    m_was = true;
    m_closed = false;
    m_shown = IsWindowVisible(window);

    DWORD id = 0;

    GetWindowThreadProcessId(window, &id);

    const HANDLE program = OpenProcess(SYNCHRONIZE, FALSE, id);

    PostMessageA(window, WM_COMMAND, UPDRAFT_WINDOW_EXIT, 0);

    if (!program)
    {
        return;
    }

    m_closed = NtSystem::ended(program, kPatience); // if it stays, the file stays in use, and all is put back
    CloseHandle(program);
}

void OpenWindow::closeKeeper()
{
    constexpr DWORD kPatience = 5000;
    const HWND keeper = FindWindowA(UPDRAFT_KEEPER_CLASS, nullptr);
    DWORD id = 0;

    if (!keeper)
    {
        return;
    }

    GetWindowThreadProcessId(keeper, &id);

    const HANDLE program = OpenProcess(SYNCHRONIZE, FALSE, id);

    PostMessageA(keeper, WM_CLOSE, 0, 0);

    if (program)
    {
        NtSystem::ended(program, kPatience);
        CloseHandle(program);
    }
}

OpenWindow::~OpenWindow()
{
    if (!m_was)
    {
        return;
    }

    Launch::open(m_folder, NtSystem::window(), m_shown ? "" : "/tray");
}

} // namespace updraft::win9x
