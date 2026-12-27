// +--------------------------------------------------------------------------------------------------+
// | File:        WhitePaper.h                                                                        |
// | Description: TextEdit wipes with the window's background, which is Platinum's grey: white for as |
// |              long as this lives.                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <Dialogs.h>
#include <Events.h>
#include <Windows.h>
#include <Quickdraw.h>

namespace updraft::macos9
{

// TextEdit wipes with the window's background, which is Platinum's grey: white for as long as this lives.
class WhitePaper
{
    static constexpr RGBColor kWhite = { 0xffff, 0xffff, 0xffff };

public:
    explicit WhitePaper(WindowPtr window, bool active);

    ~WhitePaper();

    WhitePaper(const WhitePaper&) = delete;
    WhitePaper& operator=(const WhitePaper&) = delete;

private:
    WindowPtr m_window;
    bool m_active;
    RGBColor m_before;
};

} // namespace updraft::macos9
