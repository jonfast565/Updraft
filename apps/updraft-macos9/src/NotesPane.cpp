#include "NotesPane.h"

#include "MacSystem.h"

#include <Quickdraw.h>

namespace updraft::macos9
{

using namespace platinum;

namespace
{

constexpr RGBColor kWhite = { 0xffff, 0xffff, 0xffff };

// TextEdit wipes with the window's background, which is Platinum's grey: white for as long as this lives.
class WhitePaper
{
public:
    explicit WhitePaper(WindowPtr window, bool active)
        : m_window(window),
          m_active(active)
    {
        if (!MacSystem::color())
        {
            return;
        }

        RGBColor white = kWhite;
        GetBackColor(&m_before);
        BackPat(&qd.white);
        RGBBackColor(&white);
    }

    ~WhitePaper()
    {
        if (!MacSystem::color())
        {
            return;
        }

        RGBBackColor(&m_before);
        SetThemeWindowBackground(m_window, m_active ? kDialogBackground : kInactiveDialogBackground, false);
    }

    WhitePaper(const WhitePaper&) = delete;
    WhitePaper& operator=(const WhitePaper&) = delete;

private:
    WindowPtr m_window;
    bool m_active;
    RGBColor m_before;
};

} // namespace

NotesPane::NotesPane(WindowPtr window, ControlHandle inside, const Rect& frame)
    : m_window(window),
      m_frame(frame),
      m_inside
      {
          short(frame.top + 3), short(frame.left + 5), short(frame.bottom - 3),
          short(frame.right - ScrollBar::kWidth - 5)
      },
      m_bar(window, inside,
            [this]
            {
                scrolled();
            })
{
    m_bar.place(frame);
    SetPort(window);
    UseThemeFont(kSmallFont, kSystemScript);
    m_text = TENew(&m_inside, &m_inside);
    const int line = (**m_text).lineHeight; // whole lines only
    m_inside.bottom = short(m_inside.top + (m_inside.bottom - m_inside.top) / line * line);
    (**m_text).viewRect = m_inside;
}

void NotesPane::show(const std::string& text)
{
    (**m_text).destRect = m_inside;
    TESetText(const_cast<char*>(text.data()), long(text.size()), m_text);
    TECalText(m_text);
    m_bar.range((**m_text).nLines, (m_inside.bottom - m_inside.top) / (**m_text).lineHeight);
    m_bar.show(!text.empty());
}

void NotesPane::draw(bool active) const
{
    if ((**m_text).teLength == 0)
    {
        return;
    }

    const Rect paper =
    {
        short(m_frame.top + 1), short(m_frame.left + 1), short(m_frame.bottom - 1),
        short(m_frame.right - ScrollBar::kWidth)
    };

    DrawThemeListBoxFrame(&paper, active ? kActive : kInactive);
    const WhitePaper white(m_window, active);

    RGBColor black = { 0, 0, 0 };
    if (MacSystem::color())
    {
        RGBForeColor(&black);
    }

    EraseRect(&paper);
    TEUpdate(&m_inside, m_text);
}

void NotesPane::scrolled()
{
    const int line = (**m_text).lineHeight, now = (m_inside.top - (**m_text).destRect.top) / line;
    const WhitePaper white(m_window, true);
    TEScroll(0, short((now - m_bar.value()) * line), m_text);
}

} // namespace updraft::macos9
