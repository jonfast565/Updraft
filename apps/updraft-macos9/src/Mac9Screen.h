// +--------------------------------------------------------------------------------------------------+
// | File:        Mac9Screen.h                                                                        |
// | Description: The main screen of this Mac for a desktop session: read with CopyBits, a strip at a |
// |              time, as deep as it is.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "MacInput.h"
#include "ShareBanner.h"
#include "updraft/desk/Rect.h"
#include "updraft/legacy/Host.h"
#include "updraft/legacy/Screen.h"

#include <functional>
#include <memory>
#include <vector>

namespace updraft::macos9
{

// The main screen of this Mac for a desktop session: read with CopyBits, a strip at a time, as deep as it is.
class Mac9Screen : public legacy::Screen
{
public:
    std::string backend() const override { return "macos"; }

    // These systems have no lock of their own that a program can see (docs/old-systems.md).
    std::string problem(bool) override; // none at all, on a Mac without a monitor

    Answer ask(const Question& question) override;
    legacy::Host::Heard tell(const legacy::Host::Notice& notice);
    void show(const Banner& banner) override;
    void hide() override;

    bool shows() const { return m_banner.there(); } // a session goes on

    bool ended() override { return m_banner.ended() || MacInput::pressed() || (quits && quits()); }

    void idle(int milliseconds) override;
    std::uint64_t milliseconds() const override;
    Shape shape() override;
    const std::uint8_t* rows(int from, int count, int* stride) override;
    bool inject(const desk::InputEvent& event) override;

    std::function<void(EventRecord&)> onEvent; // what is not for the banner
    std::function<bool()> quits;               // the person quits Updraft

private:
    class Port;
    void readPalette(PixMapHandle map);
    void findBlackAndWhite(); // in the palette
    void copy(const Rect& strip, int stride);
    void drawPointer(const Rect& strip, int stride);
    void drawPointerRow(const Cursor& pointer, int y, int left, std::uint8_t* to) const;
    void dot(std::uint8_t* row, int x, bool black) const;

    ShareBanner m_banner;
    MacInput m_input;
    Shape m_shape;
    // in the palette
    unsigned m_black = 1;
    unsigned m_white = 0;
    std::vector<std::uint8_t> m_rows;
};

} // namespace updraft::macos9
