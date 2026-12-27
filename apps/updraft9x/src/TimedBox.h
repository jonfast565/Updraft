// +--------------------------------------------------------------------------------------------------+
// | File:        TimedBox.h                                                                          |
// | Description: A message box that goes away by itself.                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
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
    static bool closed(const std::string& title, const std::string& text, int seconds);

private:
    static void CALLBACK late(HWND, UINT, UINT_PTR, DWORD);

    static inline bool s_late = false;
    static inline std::string s_title;
};

} // namespace updraft::win9x
