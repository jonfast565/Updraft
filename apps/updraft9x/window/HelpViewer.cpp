#include "HelpViewer.h"

#include "NtSystem.h"

namespace updraft::win9x
{

namespace
{

constexpr int kVista = 6;
constexpr UINT kStarted = 32; // WinExec gives more than this when the program runs

}

std::string HelpViewer::file(const char* name) const
{
    return m_folder + (m_folder.empty() || m_folder.back() == '\\' ? "" : "\\") + name;
}

// hh.exe is Windows' own, so it is taken from its folder and from nowhere else.
bool HelpViewer::openPage(const std::string& page) const
{
    char windows[MAX_PATH] = {};
    const std::string book = file("Updraft.chm");

    if (!there(book) || !GetWindowsDirectoryA(windows, sizeof windows))
    {
        return false;
    }

    const std::string line = '"' + std::string(windows) + "\\hh.exe\" \"" + book + "::/" + page + ".html\"";

    return WinExec(line.c_str(), SW_SHOWNORMAL) >= kStarted;
}

bool HelpViewer::open(HWND window, const legacy::HelpText::Topic& topic)
{
    if (NtSystem::version() >= kVista)
    {
        return openPage(topic.name);
    }

    const std::string book = file("Updraft.hlp");

    m_open = there(book) &&
             WinHelpA(window, book.c_str(), HELP_KEY, reinterpret_cast<ULONG_PTR>(topic.title.c_str())) != FALSE;
    return m_open;
}

void HelpViewer::close(HWND window)
{
    if (m_open)
    {
        WinHelpA(window, file("Updraft.hlp").c_str(), HELP_QUIT, 0);
        m_open = false;
    }
}

} // namespace updraft::win9x
