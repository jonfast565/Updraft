// +--------------------------------------------------------------------------------------------------+
// | File:        ScreenDc.h                                                                          |
// | Description: Windows: the device context of the whole screen, released when it goes out of       |
// |              scope.                                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <windows.h>
#include <cstring>

namespace updraft::win9x
{

class ScreenDc
{
public:
    ~ScreenDc() { ReleaseDC(nullptr, m_dc); }

    ScreenDc() = default;
    ScreenDc(const ScreenDc&) = delete;
    ScreenDc& operator=(const ScreenDc&) = delete;

    operator HDC() const { return m_dc; }

private:
    HDC m_dc = GetDC(nullptr);
};

} // namespace updraft::win9x
