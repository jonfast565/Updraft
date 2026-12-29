// +--------------------------------------------------------------------------------------------------+
// | File:        HelpViewer.h                                                                        |
// | Description: Windows' own viewer with our help: WinHelp up to XP, HTML Help from Vista on, which |
// |              has no WinHelp any more.                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/HelpText.h"

#include <string>
#include <windows.h>

namespace updraft::win9x
{

// Windows' own viewer with our help: WinHelp up to XP, HTML Help from Vista on, which has no WinHelp any more. The
// books lie beside the program.
class HelpViewer
{
public:
    explicit HelpViewer(const std::string& folder) // with a backslash at the end or without
        : m_folder(folder)
    {}

    bool open(HWND window, const legacy::HelpText::Topic& topic); // false: the book isn't there
    void close(HWND window);                                      // WinHelp stays open otherwise

private:
    static bool there(const std::string& file) { return GetFileAttributesA(file.c_str()) != INVALID_FILE_ATTRIBUTES; }

    std::string file(const char* name) const;
    bool openPage(const std::string& page) const;

    std::string m_folder;
    bool m_open = false;
};

} // namespace updraft::win9x
