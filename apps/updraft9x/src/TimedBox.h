// +--------------------------------------------------------------------------------------------------+
// | File:        TimedBox.h                                                                          |
// | Description: A message box that goes away by itself.                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Host.h"

#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#include <string>

namespace updraft::win9x
{

// A message box that goes away by itself.
class TimedBox
{
public:
    // `yes`: what the button Yes does, "" = there is only OK.
    static legacy::Host::Heard show(const std::string& title, const std::string& text, const std::string& yes,
                                    int seconds);

private:
    static HWND clock(); // a window nobody sees: Windows 3.1 knows timers of windows only
    static LRESULT CALLBACK heard(HWND window, UINT message, WPARAM w, LPARAM l);
    static void late();

    static inline bool s_late = false;
    static inline std::string s_title;
};

} // namespace updraft::win9x
