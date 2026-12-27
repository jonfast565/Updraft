#include "ShareBanner.h"

#include "Controls.h"
#include "InFront.h"
#include "Ink.h"
#include "MacFile.h"
#include "MacInput.h"
#include "MacSystem.h"

#include <LowMem.h>

#include <algorithm>
#include <optional>

namespace updraft::macos9
{

namespace
{

constexpr short kWide = 372, kHigh = 42, kFixedWindow = 4; // Apple's noGrowDocProc
constexpr Rect kEnd = { 11, 300, 31, 362 };

class PortKept
{
public:
    PortKept() { GetPort(&m_before); }

    ~PortKept() { SetPort(m_before); }

    PortKept(const PortKept&) = delete;
    PortKept& operator=(const PortKept&) = delete;

private:
    GrafPtr m_before = nullptr;
};

} // namespace

void ShareBanner::open()
{
    const Rect screen = qd.screenBits.bounds;
    const short top = short(LMGetMBarHeight() + 22), left = short(screen.right - kWide - 8);
    const Rect at = { top, left, short(top + kHigh), short(left + kWide) };
    m_window = MacSystem::color()
                   ? NewCWindow(nullptr, &at, "\pScreen Sharing", true, kFixedWindow, WindowPtr(-1), false, 0)
                   : NewWindow(nullptr, &at, "\pScreen Sharing", true, kFixedWindow, WindowPtr(-1), false, 0);

    if (!m_window)
    {
        return;
    }

    const PortKept kept;
    SetPort(m_window);
    m_end = Controls::add(m_window, { platinum::kPushButton }, kEnd, "End", nullptr);
    MacSystem::color() ? OpenCPort(&m_over) : OpenPort(reinterpret_cast<GrafPtr>(&m_over));
    m_overOpen = true;
    m_ended = false;
}

void ShareBanner::show(const legacy::Screen::Banner& banner)
{
    const bool other = !m_window || !(banner == m_banner);
    m_banner = banner;

    if (!m_window)
    {
        open();
    }

    if (other && m_window)
    {
        paint(true);
    }
}

// What was drawn over another program's window goes with a window that really was in front of it.
void ShareBanner::hide()
{
    if (m_window)
    {
        const std::optional<InFront> front =
            m_drawnOver ? std::optional<InFront>(std::in_place, std::function<void(EventRecord&)>()) : std::nullopt;
        if (front)
        {
            SelectWindow(m_window);
        }

        platinum::forget(m_window);
        DisposeWindow(m_window);
    }

    if (m_overOpen)
    {
        MacSystem::color() ? CloseCPort(&m_over) : ClosePort(reinterpret_cast<GrafPtr>(&m_over));
    }

    m_window = nullptr;
    m_overOpen = m_drawnOver = m_isOver = false;
}

bool ShareBanner::takes(const EventRecord& e)
{
    if (!m_window)
    {
        return false;
    }

    if (e.what == updateEvt && WindowPtr(e.message) == m_window)
    {
        BeginUpdate(m_window);
        paint(true);
        EndUpdate(m_window);
        return true;
    }

    if (e.what == activateEvt && WindowPtr(e.message) == m_window)
    {
        return true;
    }

    if (e.what != mouseDown)
    {
        return false;
    }

    WindowPtr at = nullptr;
    const short part = FindWindow(e.where, &at);

    if (at != m_window)
    {
        return false;
    }

    if (part == inDrag)
    {
        DragWindow(at, e.where, &qd.screenBits.bounds);
    }

    if (part == inContent)
    {
        click(e);
    }

    return true;
}

void ShareBanner::click(const EventRecord& e)
{
    const PortKept kept;

    if (m_window != FrontWindow())
    {
        SelectWindow(m_window);
    }

    SetPort(m_window);
    Point at = e.where;
    GlobalToLocal(&at);

    if (PtInRect(at, &kEnd) && platinum::HandleControlClick(m_end, at, e.modifiers, nullptr) != 0)
    {
        m_ended = true;
    }
}

Rect ShareBanner::button(bool onScreen) const
{
    Rect r = kEnd;

    if (!onScreen)
    {
        return r;
    }

    const PortKept kept;
    SetPort(m_window);

    Point corner =
    {
        0,
        0
    };

    LocalToGlobal(&corner);
    OffsetRect(&r, corner.h, corner.v);
    return r;
}

bool ShareBanner::covered() const
{
    const RgnHandle all = NewRgn();
    RectRgn(all, &m_window->portRect);
    const bool whole = EqualRgn(all, m_window->visRgn);
    DisposeRgn(all);
    return !whole;
}

void ShareBanner::refresh()
{
    if (!m_window)
    {
        return;
    }

    // Where the button is now, for a click that comes while another program has the processor. In the window it is the system's own button.
    const bool under = covered();
    MacInput::watch(under ? button(true) : Rect{});
    constexpr unsigned long kEvery = 12; // ticks

    if (!under && m_isOver)
    { // in front again: as a window looks
        m_isOver = false;
        paint(true);
    }

    if (!under || TickCount() - m_drawn < kEvery)
    {
        return;
    }

    m_drawn = TickCount();
    drawOver();
}

void ShareBanner::drawOver()
{
    m_drawnOver = m_isOver = true;
    const PortKept kept;
    const Rect end = button(true);
    SetPort(reinterpret_cast<GrafPtr>(&m_over));
    SetOrigin(short(kEnd.left - end.left), short(kEnd.top - end.top)); // as in the window
    paint(false);
    SetOrigin(0, 0);
}

void ShareBanner::paint(bool window) const
{
    const PortKept kept;

    if (window)
    {
        SetPort(m_window);
    }

    const Rect all = { 0, 0, kHigh, kWide };
    PenNormal();
    Ink::use(Ink::kWhite);
    PaintRect(&all);
    Ink::use(Ink::kBlack);
    lines();

    if (window)
    {
        Draw1Control(m_end);
        return;
    }

    FrameRect(&all);
    FrameRoundRect(&kEnd, 10, 10);
    TextFont(0);
    TextSize(12);
    MoveTo(short((kEnd.left + kEnd.right - StringWidth("\pEnd")) / 2), short(kEnd.bottom - 6));
    DrawString("\pEnd");
}

void ShareBanner::lines() const
{
    const std::string& c = m_banner.code;
    const std::string code = c.size() == 6 ? c.substr(0, 3) + " " + c.substr(3) : c;
    Ink::text(m_banner.who + " can " + m_banner.what, 10, 17, kEnd.left - 20, false);
    Ink::text("Code " + code + "     " + std::to_string(m_banner.minutes) + " min left", 10, 33, kEnd.left - 20, false);
}

} // namespace updraft::macos9
