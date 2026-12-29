#include "OpenWindow.h"

#include "NtFeatures.h"
#include "NtSystem.h"

namespace updraft::win9x
{

OpenWindow::OpenWindow(std::string folder)
    : m_folder(std::move(folder))
{
    constexpr DWORD kPatience = 15000;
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

OpenWindow::~OpenWindow()
{
    if (!m_was)
    {
        return;
    }

    const std::string program = m_folder + "\\" + NtSystem::window();
    std::string line = "\"" + program + "\"" + (m_shown ? "" : " /tray");
    STARTUPINFOA how = {};
    how.cb = sizeof how;
    PROCESS_INFORMATION made = {};

    if (!CreateProcessA(program.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, m_folder.c_str(), &how,
                        &made))
    {
        return;
    }

    CloseHandle(made.hThread);
    CloseHandle(made.hProcess);
}

} // namespace updraft::win9x
