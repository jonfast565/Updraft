#include "Page.h"

#include "TestPaint.h"

#include <cstring>

namespace updraft::desk
{

std::vector<Rect> Page::fill(int first)
{
    TestPaint::fill(*m_picture, m_text, 0xFFFBFBFAu);

    for (int line = 0; (line + 1) * kLine < m_text.height; ++line)
    {
        write(line, std::uint32_t(first + line) * 2654435761u + 17);
    }

    return { m_text };
}

void Page::write(int line, std::uint32_t seed)
{
    const int length = int(seed >> 24) % (m_text.width / 9 - 4);
    for (int i = 0; i < length; ++i)
    {
        seed = seed * 1664525u + 1013904223u;

        if ((seed >> 28) >= 3)
        {
            letter(m_text.x + 12 + i * 9, m_text.y + line * kLine + 4, seed);
        }
    }
}

void Page::letter(int x, int y, std::uint32_t seed)
{
    for (int dy = 0; dy < 11; dy += 2)
    {
        if ((seed >> dy) & 1)
        {
            TestPaint::fill(*m_picture, { x + int(seed >> (12 + dy) & 1), y + dy, int(2 + ((seed >> 20) & 5)), 2 },
                            0xFF202428u);
        }
    }
}

} // namespace updraft::desk
