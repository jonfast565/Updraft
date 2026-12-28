// +--------------------------------------------------------------------------------------------------+
// | File:        WheelNotches.h                                                                      |
// | Description: A scroll is told in lines, and a wheel turns in notches of three.                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Export.h"

namespace updraft::desk
{

// A scroll is told in lines, and a wheel turns in notches of three. Where a system takes whole notches only, the rest
// waits for the next.
class WheelNotches
{
public:
    static constexpr double kLines = 3;

    static double of(double lines) { return lines / kLines; }

    int add(double lines)
    {
        m_kept += lines;

        const int whole = int(m_kept / kLines);

        m_kept -= whole * kLines;
        return whole;
    }

private:
    double m_kept = 0;
};

} // namespace updraft::desk
