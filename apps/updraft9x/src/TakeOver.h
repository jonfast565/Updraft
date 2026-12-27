// +--------------------------------------------------------------------------------------------------+
// | File:        TakeOver.h                                                                          |
// | Description: The new client's side of replacing the old one on Windows 95 to Me, where neither   |
// |              that client nor the window can be replaced while they run.                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>
#include <windows.h>

namespace updraft::win9x
{

// The new client's side of replacing the old one on Windows 95 to Me, where neither that client nor the window can be
// replaced while they run. The new one runs from the folder "next" in the old one's folder.
class TakeOver
{
public:
    static std::string folder(); // the old client's; "" when this program is not in such a place

    // Closes the window, and opens it again as it was when this goes.
    class Window
    {
    public:
        explicit Window(std::string folder);
        ~Window();
        Window(const Window&) = delete;
        Window& operator=(const Window&) = delete;

    private:
        std::string m_folder;
        bool m_was = false;
        bool m_shown = false;
    };
};

} // namespace updraft::win9x
