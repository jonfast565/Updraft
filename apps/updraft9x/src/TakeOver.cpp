#include "TakeOver.h"

#include "NtFeatures.h"
#include "Win9xHost.h"

namespace updraft::win9x
{

std::string TakeOver::folder()
{
    const std::string here = Win9xHost::programFolder();
    const std::size_t cut = here.rfind('\\');
    return cut != std::string::npos && lstrcmpiA(here.c_str() + cut + 1, "next") == 0 ? here.substr(0, cut)
                                                                                      : std::string();
}

TakeOver::Window::Window(std::string folder)
    : m_folder(std::move(folder))
{
    constexpr DWORD kPatience = 15000;
    const HWND window = FindWindowA(UPDRAFT_WINDOW_CLASS, nullptr);

    if (!window)
    {
        return;
    }

    m_was = true;
    m_shown = IsWindowVisible(window);
    DWORD id = 0;
    GetWindowThreadProcessId(window, &id);
    const HANDLE program = OpenProcess(SYNCHRONIZE, FALSE, id);
    PostMessageA(window, WM_COMMAND, UPDRAFT_WINDOW_EXIT, 0);

    if (!program)
    {
        return;
    }

    NtSystem::ended(program, kPatience); // if it stays, the file stays in use, and all is put back
    CloseHandle(program);
}

TakeOver::Window::~Window()
{
    if (!m_was)
    {
        return;
    }

    const std::string program = m_folder + "\\Updraft.exe";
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
