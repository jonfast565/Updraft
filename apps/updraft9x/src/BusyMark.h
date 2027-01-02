// +--------------------------------------------------------------------------------------------------+
// | File:        BusyMark.h                                                                          |
// | Description: What the window puts up while it starts a client, for the one that watches to make  |
// |              room: a window nobody sees, as all Windows from 3.1 on have those, and it goes with |
// |              its program.                                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <windows.h>

namespace updraft::win9x
{

// What the window puts up while it starts a client, for the one that watches to make room: a window nobody sees, as all
// Windows from 3.1 on have those, and it goes with its program.
class BusyMark
{
public:
    ~BusyMark() { down(); }

    void up()
    {
        if (!m_window)
        {
            m_window = CreateWindowA("STATIC", kName, WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, GetModuleHandleA(nullptr),
                                     nullptr);
        }
    }

    void down()
    {
        if (m_window)
        {
            DestroyWindow(m_window);
        }

        m_window = nullptr;
    }

    static bool isUp() { return FindWindowA("STATIC", kName) != nullptr; }

private:
    static constexpr const char* kName = "Updraft starts a client";

    HWND m_window = nullptr;
};

} // namespace updraft::win9x
