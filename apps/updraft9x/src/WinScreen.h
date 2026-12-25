#pragma once
#include "ShareWindows.h"
#include "WinInput.h"
#include "updraft/lite/Screen.h"

#include <vector>
#include <windows.h>

namespace updraft::win9x {

// The main screen of an old Windows for a desktop session: read with GDI, a strip at a time.
class WinScreen : public lite::Screen {
public:
    WinScreen() = default;
    ~WinScreen() override { forget(); }
    WinScreen(const WinScreen &) = delete;
    WinScreen &operator=(const WinScreen &) = delete;

    std::string backend() const override { return "windows"; }
    std::string problem(bool control) override;
    Answer ask(const Question &question) override { return ShareQuestion::ask(question); }
    void show(const Banner &banner) override { m_banner.show(banner); }
    void hide() override { m_banner.hide(); }
    bool ended() override { return m_banner.ended(); }
    void idle(int milliseconds) override;
    std::uint64_t milliseconds() const override;
    Shape shape() override;
    const std::uint8_t *rows(int from, int count, int *stride) override;
    bool inject(const desk::InputEvent &event) override { return m_input.inject(event, m_shape.width, m_shape.height); }

private:
    struct Header { BITMAPINFOHEADER head; RGBQUAD colors[256]; };
    static bool seenByNobody();            // a service has a desktop of its own
    static bool locked();
    static bool readable();
    static void wholePixels();
    void pump();
    void forget();
    Header header() const;
    std::vector<std::uint32_t> palette(HDC screen) const;
    bool read(int count, int stride);
    void drawPointer(int from) const;

    ShareBanner m_banner;
    WinInput m_input;
    Shape m_shape;
    HDC m_dc = nullptr;                    // in memory, for m_strip
    HBITMAP m_strip = nullptr;             // as wide as the screen, kMostRows high
    std::vector<std::uint8_t> m_rows;
};

} // namespace updraft::win9x
