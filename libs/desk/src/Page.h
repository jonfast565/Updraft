// +--------------------------------------------------------------------------------------------------+
// | File:        Page.h                                                                              |
// | Description: A desk with a window of text on it.                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/TestDesktop.h"

#include <cstring>

namespace updraft::desk
{

// A desk with a window of text on it.
class Page
{
public:
    Page(int width, int height)
        : m_picture(TestDesktop::pattern(width, height, 0, 0)),
          m_text{ width / 12, height / 10, width * 5 / 6, height * 4 / 5 }
    {
        fill(0);
    }

    std::shared_ptr<Picture> picture() const { return std::make_shared<Picture>(*m_picture); }

    std::vector<Rect> typeLetter(int n)
    {
        const int across = m_text.width / 9 - 4;
        const int down = m_text.height / kLine - 2;
        const Rect at{ m_text.x + 12 + n % across * 9, m_text.y + (n / across % down) * kLine + 4, 9, 13 };

        letter(at.x, at.y, std::uint32_t(n) * 2654435761u);
        return { at };
    }

    std::vector<Rect> scroll(int lines) { return fill(m_first += lines); }

    std::vector<Rect> otherWindow(bool second) { return fill(second ? 5000 : 0); }

private:
    static constexpr int kLine = 18;

    std::vector<Rect> fill(int first);

    void write(int line, std::uint32_t seed); // words and gaps that depend on the seed alone

    void letter(int x, int y, std::uint32_t seed);

    std::shared_ptr<Picture> m_picture;
    Rect m_text;
    int m_first = 0;
};

} // namespace updraft::desk
