#include "LinePane.h"

#include "Ink.h"
#include "MacSystem.h"

#include <Memory.h>
#include <Quickdraw.h>

namespace updraft::macos9
{

using namespace platinum;

class LinePane::Paper
{
public:
    explicit Paper(WindowPtr window)
        : m_window(window)
    {
        GetPort(&m_before);
        SetPort(window);
        Ink::use(Ink::kBlack);

        if (!MacSystem::color())
        {
            return;
        }

        RGBColor white = Ink::kWhite;

        GetBackColor(&m_color);
        BackPat(&qd.white);
        RGBBackColor(&white);
    }

    ~Paper()
    {
        if (MacSystem::color())
        {
            RGBBackColor(&m_color);
            SetThemeWindowBackground(m_window, kDialogBackground, false);
        }

        SetPort(m_before);
    }

    Paper(const Paper&) = delete;
    Paper& operator=(const Paper&) = delete;

private:
    WindowPtr m_window;
    GrafPtr m_before = nullptr;
    RGBColor m_color = {};
};

LinePane::LinePane(WindowPtr window, const Rect& frame)
    : m_window(window),
      m_frame(frame)
{
    constexpr short kEndless = 8000; // the line goes on to the right, and TextEdit scrolls it
    Rect view = frame;
    Rect text;

    InsetRect(&view, 4, 3);
    text = view;
    text.right = short(text.left + kEndless);
    SetPort(window);
    UseThemeFont(kViewsFont, kSystemScript);
    m_text = TENew(&text, &view);
    (**m_text).crOnly = -1; // only a Return would begin another line, and none gets in
    TEAutoView(true, m_text);
}

std::string LinePane::shown() const
{
    const Handle all = (**m_text).hText;

    return std::string(*all, std::size_t((**m_text).teLength));
}

void LinePane::put(const std::string& s) const
{
    const Paper paper(m_window);

    TESetText(const_cast<char*>(s.data()), long(s.size()), m_text);
    TESetSelect(long(s.size()), long(s.size()), m_text);

    if (m_visible)
    {
        TEUpdate(&m_frame, m_text);
    }
}

void LinePane::show(bool visible, bool secret)
{
    if (!visible)
    {
        focus(false);
    }

    if (secret != m_secret)
    {
        m_typed.clear();
        put({});
    }

    m_visible = visible;
    m_secret = secret;
}

void LinePane::set(const std::string& text)
{
    if (this->text() == text)
    {
        return;
    }

    m_typed = m_secret ? text : std::string();
    put(m_secret ? std::string(text.size(), '\xA5') : text);
}

void LinePane::focus(bool on)
{
    if (on == m_focus || (on && !m_visible))
    {
        return;
    }

    m_focus = on;

    const Paper paper(m_window);

    on ? TEActivate(m_text) : TEDeactivate(m_text);
}

void LinePane::click(Point at, bool extend)
{
    focus(true);

    const Paper paper(m_window);

    if (!m_secret)
    {
        TEClick(at, extend, m_text);
    }
}

void LinePane::key(char c)
{
    constexpr char kBack = 0x08;
    const Paper paper(m_window);
    const bool arrow = c >= 0x1c && c <= 0x1f, letter = static_cast<unsigned char>(c) >= 0x20 && c != 0x7f;

    if ((!arrow && !letter && c != kBack) || (letter && text().size() >= kMost))
    {
        return;
    }

    if (!m_secret)
    {
        return TEKey(c, m_text);
    }

    if (arrow || (c == kBack && m_typed.empty()))
    {
        return;
    }

    c == kBack ? m_typed.pop_back() : m_typed.push_back(c);
    TESetSelect(kMost, kMost, m_text);
    TEKey(c == kBack ? kBack : '\xA5', m_text);
}

void LinePane::command(char c)
{
    if (c == 'a' && !m_secret)
    {
        const Paper paper(m_window);

        return TESetSelect(0, kMost, m_text);
    }

    if ((c == 'c' || c == 'x') && !m_secret)
    {
        const Paper paper(m_window);
        const std::string marked =
            shown().substr(std::size_t((**m_text).selStart), std::size_t((**m_text).selEnd - (**m_text).selStart));

        if (marked.empty())
        {
            return;
        }

        ZeroScrap();
        PutScrap(long(marked.size()), 'TEXT', const_cast<char*>(marked.data()));

        if (c == 'x')
        {
            TEDelete(m_text);
        }
    }

    if (c != 'v')
    {
        return;
    }

    const Handle scrap = NewHandle(0);
    long at = 0;
    const long size = scrap ? GetScrap(scrap, 'TEXT', &at) : 0;
    const std::string all = size > 0 ? std::string(*scrap, std::size_t(size)) : std::string();

    if (scrap)
    {
        DisposeHandle(scrap);
    }

    for (const char one : all.substr(0, kMost))
    {
        if (static_cast<unsigned char>(one) >= 0x20)
        {
            key(one); // a line's end stays outside
        }
    }
}

void LinePane::idle() const
{
    if (!m_focus)
    {
        return;
    }

    const Paper paper(m_window);

    TEIdle(m_text);
}

void LinePane::draw(bool active) const
{
    if (!m_visible)
    {
        return;
    }

    Rect inside = m_frame;
    const Paper paper(m_window);

    DrawThemeListBoxFrame(&inside, active ? kActive : kInactive);
    EraseRect(&inside);
    TEUpdate(&inside, m_text);
}

} // namespace updraft::macos9
