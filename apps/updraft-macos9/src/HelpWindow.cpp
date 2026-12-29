#include "HelpWindow.h"

#include "Controls.h"
#include "MacSystem.h"
#include "updraft/base/Text.h"

#include <AppleEvents.h>
#include <algorithm>

namespace updraft::macos9
{

using namespace platinum;

namespace
{

constexpr Rect kWindowAt = { 0, 0, 320, 580 };
constexpr Rect kListAt = { 14, 14, 272, 194 };
constexpr Rect kTextAt = { 14, 206, 272, 566 };
constexpr Rect kCloseAt = { 286, 492, 306, 566 };
constexpr char kReturn = 0x0d;
constexpr char kEnter = 0x03;
constexpr char kEscape = 0x1b;
constexpr char kUp = 0x1e;
constexpr char kDown = 0x1f;

WindowPtr newWindow(ControlHandle* root)
{
    const short kind = MacSystem::before7() ? short(noGrowDocProc) : short(movableDBoxProc);
    Rect at = kWindowAt;
    const Rect screen = qd.screenBits.bounds;

    OffsetRect(&at, short((screen.right - at.right) / 2), short(std::max(48, (screen.bottom - at.bottom) / 3)));

    const WindowPtr window = MacSystem::color()
                                 ? NewCWindow(nullptr, &at, "\pUpdraft Help", false, kind, WindowPtr(-1), false, 0)
                                 : NewWindow(nullptr, &at, "\pUpdraft Help", false, kind, WindowPtr(-1), false, 0);

    SetThemeWindowBackground(window, kDialogBackground, false);
    CreateRootControl(window, root);
    SetPort(window);
    return window;
}

} // namespace

HelpWindow::HelpWindow(int topic)
    : m_topics(legacy::HelpText::topics()),
      m_window(newWindow(&m_root)),
      m_list(m_window, nullptr),
      m_text(m_window, nullptr, kTextAt),
      m_close(Controls::add(m_window, { kPushButton }, kCloseAt, "Close", nullptr))
{
    std::vector<legacy::Contents::Row> rows;

    for (const legacy::HelpText::Topic& t : m_topics)
    {
        rows.push_back({ t.title });
    }

    Controls::ring(m_close, true);
    m_list.place(kListAt);
    m_list.fill({ { "Topic", 100 } }, std::move(rows), topic, true);
    choose(topic);
    ShowWindow(m_window);
}

HelpWindow::~HelpWindow()
{
    forget(m_window);
    DisposeWindow(m_window);
}

void HelpWindow::run(int topic, const Others& others)
{
    HelpWindow window(topic);

    window.loop(others);
}

void HelpWindow::loop(const Others& others)
{
    constexpr long kPatience = 30;
    while (!m_done)
    {
        EventRecord event;
        if (WaitNextEvent(everyEvent, &event, kPatience, nullptr))
        {
            SetPort(m_window);
            handle(event, others);
        }
    }
}

void HelpWindow::handle(EventRecord& e, const Others& others)
{
    constexpr unsigned long kSuspendOrResume = 1;
    constexpr unsigned long kResume = 1;
    switch (e.what)
    {
    case mouseDown:
        return mouse(e);
    case keyDown:
    case autoKey:
        return key(e);
    case updateEvt:
        return WindowPtr(e.message) == m_window ? draw() : others(e);
    case kHighLevelEvent:
        AEProcessAppleEvent(&e);
        return;
    case activateEvt:
        if (WindowPtr(e.message) != m_window)
        {
            return others(e);
        }

        m_active = e.modifiers & activeFlag;
        return redraw();
    case osEvt:
        if (e.message >> 24 == kSuspendOrResume)
        {
            m_active = e.message & kResume;
        }

        return redraw();
    default:
        return;
    }
}

void HelpWindow::mouse(EventRecord& e)
{
    WindowPtr at = nullptr;
    const short part = FindWindow(e.where, &at);

    if (part == inSysWindow)
    {
        return SystemClick(&e, at);
    }

    if (at != m_window)
    {
        return SysBeep(1);
    }

    if (part == inDrag)
    {
        return DragWindow(at, e.where, &qd.screenBits.bounds);
    }

    if (part != inContent)
    {
        return;
    }

    Point here = e.where;

    GlobalToLocal(&here);
    click(here, short(e.modifiers));
}

void HelpWindow::click(Point at, short modifiers)
{
    if (m_list.holds(at))
    {
        m_list.click(at);
        return choose(m_list.chosen());
    }

    short part = 0;
    const ControlHandle control = FindControlUnderMouse(at, m_window, &part);

    if (!control)
    {
        return;
    }

    if (m_list.owns(control))
    {
        return m_list.scroll(at, modifiers);
    }

    if (m_text.owns(control))
    {
        return m_text.click(at, modifiers);
    }

    m_done = HandleControlClick(control, at, modifiers, nullptr) && control == m_close;
}

void HelpWindow::key(const EventRecord& e)
{
    const char c = char(e.message & charCodeMask);

    if (c == kReturn || c == kEnter || c == kEscape || ((e.modifiers & cmdKey) && (c == '.' || c == 'w')))
    {
        m_done = true;
    }

    if (c == kUp || c == kDown)
    {
        m_list.move(c == kUp ? -1 : 1);
        choose(m_list.chosen());
    }
}

void HelpWindow::choose(int topic)
{
    if (topic < 0 || topic >= int(m_topics.size()))
    {
        return;
    }

    m_text.show(base::Text::replaceAll(m_topics[std::size_t(topic)].text, "\n", "\r"));
    redraw();
}

void HelpWindow::redraw()
{
    SetPort(m_window);
    InvalRect(&m_window->portRect);
    draw();
}

void HelpWindow::draw()
{
    SetPort(m_window);
    BeginUpdate(m_window);
    EraseRect(&m_window->portRect);
    UpdateControls(m_window, m_window->visRgn);
    drawOver();
    SetPort(m_window);
    m_list.draw(m_active);
    m_text.draw(m_active);
    EndUpdate(m_window);
}

} // namespace updraft::macos9
