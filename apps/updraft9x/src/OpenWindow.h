// +--------------------------------------------------------------------------------------------------+
// | File:        OpenWindow.h                                                                        |
// | Description: The client's window, while the files of both are replaced: closes it, and opens it  |
// |              again as it was when this goes.                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>
#include <windows.h>

namespace updraft::win9x
{

// The client's window, while the files of both are replaced: closes it, and opens it again as it was when this goes.
class OpenWindow
{
public:
    explicit OpenWindow(std::string folder);
    ~OpenWindow();
    OpenWindow(const OpenWindow&) = delete;
    OpenWindow& operator=(const OpenWindow&) = delete;

    bool closed() const { return m_closed; } // or there was none

    void forget() { m_was = false; } // it stays closed

private:
    std::string m_folder;
    bool m_was = false;
    bool m_shown = false;
    bool m_closed = true;
};

} // namespace updraft::win9x
