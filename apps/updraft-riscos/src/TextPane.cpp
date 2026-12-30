#include "TextPane.h"

#include "Desktop.h"

#include <algorithm>

namespace updraft::riscos
{

TextPane::TextPane(Window& in, int wide, bool scrolls, int paper)
    : Window({ "", scrolls ? wide - 40 : wide, 100, &in, scrolls, paper }),
      m_in(in),
      m_wide(scrolls ? wide - 40 : wide)
{}

std::vector<std::string> TextPane::broken(const std::string& text, int wide)
{
    std::vector<std::string> out;
    std::string line;

    std::size_t at = 0;
    while (at < text.size())
    {
        const std::size_t end = std::min(text.find_first_of(" \n", at), text.size());

        const std::string word = text.substr(at, end - at);
        const std::string longer = line.empty() ? word : line + " " + word;
        if (!line.empty() && Desktop::width(longer) > wide)
        {
            out.push_back(line);
            line = word;
        }
        else
        {
            line = longer;
        }

        while (Desktop::width(line) > wide) // a key, or a long path
        {
            std::size_t fits = 1;

            while (fits + 1 < line.size() && Desktop::width(line.substr(0, fits + 1)) <= wide)
            {
                ++fits;
            }

            out.push_back(line.substr(0, fits));
            line.erase(0, fits);
        }

        if (end < text.size() && text[end] == '\n')
        {
            out.push_back(line);
            line.clear();
        }

        at = end + 1;
    }

    if (!line.empty())
    {
        out.push_back(line);
    }

    return out;
}

void TextPane::show(const std::string& text, int from)
{
    if (text == m_text)
    {
        return;
    }

    m_text = text;
    m_lines = broken(text, m_wide - 16);
    size(needs());
    scrollTo(0, kLine);
    scrollTo(from * kLine, page());
    force();
}

void TextPane::place(const Box& at)
{
    openIn(at);
}

bool TextPane::move(int code)
{
    constexpr int kDown = 0x18e;
    constexpr int kUp = 0x18f;
    constexpr int kPageDown = 0x19e;
    constexpr int kPageUp = 0x19f;
    const int step = code == kDown       ? kLine
                     : code == kUp       ? -kLine
                     : code == kPageDown ? page()
                     : code == kPageUp   ? -page()
                                         : 0;

    if (step == 0)
    {
        return false;
    }

    m_top = std::clamp(m_top + step, 0, std::max(0, needs() - page()));
    scrollTo(step > 0 ? m_top + page() - kLine : m_top, kLine);
    return true;
}

void TextPane::draw(const Box& part)
{
    const int first = std::max(0, part.y / kLine);
    const int last = std::min(int(m_lines.size()) - 1, (part.y + part.high) / kLine);
    for (int i = first; i <= last; ++i)
    {
        write({ 0, i * kLine, m_wide, kLine }, m_lines[std::size_t(i)]);
    }
}

void TextPane::clicked(int, int button, int, int)
{
    if (button == kMenu)
    {
        m_in.clickedAt(0, 0, kMenu, -1);
    }
}

} // namespace updraft::riscos
