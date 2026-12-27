// +--------------------------------------------------------------------------------------------------+
// | File:        ShownBanner.h                                                                       |
// | Description: Takes a banner off the screen again when its scope ends.                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Screen.h"

namespace updraft::legacy
{

class ShownBanner
{
public:
    explicit ShownBanner(Screen& s)
        : m_screen(s)
    {}

    ~ShownBanner() { m_screen.hide(); }

    ShownBanner(const ShownBanner&) = delete;
    ShownBanner& operator=(const ShownBanner&) = delete;

private:
    Screen& m_screen;
};

} // namespace updraft::legacy
