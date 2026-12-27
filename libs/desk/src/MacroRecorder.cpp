#include "updraft/desk/MacroRecorder.h"

#include <algorithm>
#include <cmath>

namespace updraft::desk
{

using fleet::Keys;
using fleet::Macro;
using fleet::MacroStep;
using Kind = MacroStep::Kind;
using std::chrono::milliseconds;

namespace
{

int msBetween(Clock::time_point a, Clock::time_point b)
{
    return int(std::max<std::int64_t>(0, std::chrono::duration_cast<milliseconds>(b - a).count()));
}

double tidy(double v)
{
    return std::round(v * 10000) / 10000;
} // a tenth of a pixel on a small screen

constexpr int kTap = 500; // a key held longer is a press and a release

}

MacroStep& MacroRecorder::push(Kind kind)
{
    MacroStep s;
    s.kind = kind;
    m_steps.push_back(s);
    return m_steps.back();
}

void MacroRecorder::reach(Clock::time_point at)
{
    const int gap = m_last ? msBetween(*m_last, at) : 0;
    if (m_moved && (m_x != m_shownX || m_y != m_shownY))
    {
        const int glide = std::min(gap, 1000);

        if (gap - glide >= 50)
        {
            push(Kind::Wait).ms = std::min(gap - glide, 60000);
        }

        MacroStep& s = push(Kind::Move);
        s.x = m_shownX = m_x;
        s.y = m_shownY = m_y;
        s.ms = glide;
    }
    else if (gap >= 50)
    {
        push(Kind::Wait).ms = std::min(gap, 60000);
    }

    m_last = at;
}

void MacroRecorder::add(const InputEvent& e, Clock::time_point at)
{
    switch (e.kind)
    {
    case InputEvent::Kind::Move:
        m_x = tidy(e.x);
        m_y = tidy(e.y);
        m_display = e.display;
        m_moved = true;
        return;
    case InputEvent::Kind::Button:
        return button(e, at);
    case InputEvent::Kind::Key:
        if (Keys::name(e.usage).empty())
        {
            return; // a macro could not name it
        }

        return e.down ? keyDown(e.usage, at) : keyUp(e.usage, at);
    case InputEvent::Kind::Scroll:
    {
        const int dx = int(std::lround(e.dx)), dy = int(std::lround(e.dy));

        if (dx == 0 && dy == 0)
        {
            return;
        }

        const bool more = !m_steps.empty() && m_steps.back().kind == Kind::Scroll && m_last &&
                          msBetween(*m_last, at) < 250 && std::abs(m_steps.back().dy + dy) <= 100 &&
                          std::abs(m_steps.back().dx + dx) <= 100;

        if (!more)
        {
            reach(at);
        }

        MacroStep& s = more ? m_steps.back() : push(Kind::Scroll);
        s.dx += dx;
        s.dy += dy;
        m_last = at;
        return;
    }
    case InputEvent::Kind::Text:
    {
        reach(at);
        push(Kind::Text).text = e.text;
        return;
    }
    }
}

// Down and up in one place are a click; elsewhere, a drag (of the left button: others cannot be written down).
void MacroRecorder::button(const InputEvent& e, Clock::time_point at)
{
    if (e.down)
    {
        const bool again = !m_steps.empty() && m_steps.back().kind == Kind::Click &&
                           m_steps.back().button == e.button && m_steps.back().count < 3 && m_last &&
                           msBetween(*m_last, at) < 400 && m_x == m_shownX && m_y == m_shownY;

        if (!again)
        {
            reach(at);
        }

        m_downX = m_x;
        m_downY = m_y;
        m_downAt = at;

        if (!again)
        {
            push(Kind::Click).count = 0;
        }

        m_steps.back().button = e.button;
        return;
    }

    if (m_steps.empty() || m_steps.back().kind != Kind::Click || m_steps.back().button != e.button)
    {
        return;
    }

    MacroStep& s = m_steps.back();
    const bool moved = std::hypot(m_x - m_downX, m_y - m_downY) > 0.004;
    if (!moved || e.button != MouseButton::Left || s.count > 0)
    {
        s.count = std::min(s.count + 1, 3);
    }
    else
    {
        s = {};
        s.kind = Kind::Drag;
        s.x = m_downX;
        s.y = m_downY;
        s.toX = m_shownX = m_x;
        s.toY = m_shownY = m_y;
        s.ms = std::min(msBetween(m_downAt, at), 60000);
    }

    m_last = at;
}

void MacroRecorder::keyDown(std::uint16_t usage, Clock::time_point at)
{
    if (std::any_of(m_held.begin(), m_held.end(),
                    [&](const Held& h)
                    {
                        return h.usage == usage;
                    }))
    {
        return; // auto-repeat
    }

    reach(at);
    push(Kind::Press).keys.key = usage;
    m_held.push_back({ usage, m_steps.size() - 1, at });
}

// A key pressed and let go with nothing else in between is one key step, with the modifiers held at the time. A
// modifier that served only such steps is then taken out: the steps already name it.
void MacroRecorder::keyUp(std::uint16_t usage, Clock::time_point at)
{
    const auto it = std::find_if(m_held.begin(), m_held.end(),
                                 [&](const Held& h)
                                 {
                                     return h.usage == usage;
                                 });

    if (it == m_held.end())
    {
        return;
    }

    const Held h = *it;
    m_held.erase(it);
    const bool alone = h.step + 1 == m_steps.size();

    if (alone && msBetween(h.at, at) < kTap)
    {
        MacroStep& s = m_steps.back();
        s.kind = Kind::Key;
        s.keys.key = usage;

        for (const Held& m : m_held)
        {
            if (Keys::modifier(m.usage))
            {
                s.keys.modifiers.push_back(m.usage);
            }
        }

        m_last = at;
        return;
    }

    const auto from = m_steps.begin() + std::ptrdiff_t(h.step) + 1;
    const bool onlyKeys =
        Keys::modifier(usage) && !alone &&
        std::all_of(from, m_steps.end(),
                    [&](const MacroStep& s)
                    {
                        return s.kind == Kind::Wait ||
                               (s.kind == Kind::Key && std::find(s.keys.modifiers.begin(), s.keys.modifiers.end(),
                                                                 usage) != s.keys.modifiers.end());
                    });
    if (onlyKeys)
    {
        m_steps.erase(m_steps.begin() + std::ptrdiff_t(h.step));

        for (Held& o : m_held)
        {
            if (o.step > h.step)
            {
                --o.step;
            }
        }

        m_last = at;
        return;
    }

    reach(at);
    push(Kind::Release).keys.key = usage;
}

std::optional<Macro> MacroRecorder::finish(const std::string& name)
{
    while (!m_held.empty())
    {
        keyUp(m_held.back().usage, m_last.value_or(Clock::time_point{}));
    }

    std::erase_if(m_steps,
                  [](const MacroStep& s)
                  {
                      return s.kind == Kind::Click && s.count == 0;
                  }); // a button never let go
    Macro m;
    m.name = name;
    m.display = m_display;
    m.steps = std::move(m_steps);
    m_steps.clear();

    if (m.steps.empty())
    {
        return std::nullopt;
    }

    return m;
}

} // namespace updraft::desk
