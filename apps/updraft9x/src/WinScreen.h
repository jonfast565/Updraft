// +--------------------------------------------------------------------------------------------------+
// | File:        WinScreen.h                                                                         |
// | Description: The main screen of an old Windows for a desktop session: read with GDI, a strip at  |
// |              a time.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ShareBanner.h"
#include "WinInput.h"
#include "updraft/legacy/Screen.h"

#include <vector>
#include <windows.h>

namespace updraft::win9x
{

// The main screen of an old Windows for a desktop session: read with GDI, a strip at a time.
class WinScreen : public legacy::Screen
{
public:
    WinScreen() = default;

    ~WinScreen() override { forget(); }

    WinScreen(const WinScreen&) = delete;
    WinScreen& operator=(const WinScreen&) = delete;

    std::string backend() const override { return "windows"; }

    std::string problem(bool control) override;
    Answer ask(const Question& question) override;

    void show(const Banner& banner) override { m_banner.show(banner); }

    void hide() override;

    bool ended() override { return m_banner.ended(); }

    void idle(int milliseconds) override;
    std::uint64_t milliseconds() const override;
    Shape shape() override;
    const std::uint8_t* rows(int from, int count, int* stride) override;

    bool inject(const desk::InputEvent& event) override { return m_input.inject(event, m_shape.width, m_shape.height); }

private:
    struct Header
    {
        BITMAPINFOHEADER head;
        RGBQUAD colors[256];
    };

    static bool seenByNobody(); // a service has a desktop of its own
    static bool locked();
    static bool readable();
    static bool hiddenByDos();
    static void wholePixels();
    void pump();
    void forget();
    Header header(int rows) const;
    std::vector<std::uint32_t> palette(HDC screen) const;
    int stride() const;
    int stripRows() const; // of one BitBlt
    bool copy(HDC screen, int from, int count, std::uint8_t* to);
    bool read(int count, std::uint8_t* to);
    void drawPointer(int from) const;

    ShareBanner m_banner;
    WinInput m_input;
    Shape m_shape;
    HDC m_dc = nullptr;        // in memory, for m_strip
    HBITMAP m_strip = nullptr; // as wide as the screen, stripRows() high
    std::vector<std::uint8_t> m_rows;
};

} // namespace updraft::win9x
