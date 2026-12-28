#include "updraft/desk/MacroRecorder.h"

#include "updraft/fleet/Keys.h"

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

constexpr int kTap = 500; // a key held longer is a press and a release

}

double MacroRecorder::tidy(double v)
{
    return std::round(v * 10000) / 10000;
} // a tenth of a pixel on a small screen

MacroStep& MacroRecorder::push(Kind kind)
{
    MacroStep step;
    step.kind = kind;

    m_steps.push_back(step);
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

        MacroStep& step = push(Kind::Move);
        step.x = m_shownX = m_x;
        step.y = m_shownY = m_y;
        step.ms = glide;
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
        const int dx = int(std::lround(e.dx));
        const int dy = int(std::lround(e.dy));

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

        MacroStep& step = more ? m_steps.back() : push(Kind::Scroll);
        step.dx += dx;
        step.dy += dy;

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

    MacroStep& step = m_steps.back();
    const bool moved = std::hypot(m_x - m_downX, m_y - m_downY) > 0.004;
    if (!moved || e.button != MouseButton::Left || step.count > 0)
    {
        step.count = std::min(step.count + 1, 3);
    }
    else
    {
        step = {};
        step.kind = Kind::Drag;
        step.x = m_downX;
        step.y = m_downY;
        step.toX = m_shownX = m_x;
        step.toY = m_shownY = m_y;
        step.ms = std::min(msBetween(m_downAt, at), 60000);
    }

    m_last = at;
}

void MacroRecorder::keyDown(std::uint16_t usage, Clock::time_point at)
{
    const auto hasUsage = [&](const Held& h)
    {
        return h.usage == usage;
    };

    if (std::any_of(m_held.begin(), m_held.end(), hasUsage))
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
    const auto hasUsage = [&](const Held& h)
    {
        return h.usage == usage;
    };

    const auto it = std::find_if(m_held.begin(), m_held.end(), hasUsage);

    if (it == m_held.end())
    {
        return;
    }

    const Held held = *it;

    m_held.erase(it);

    const bool alone = held.step + 1 == m_steps.size();

    if (alone && msBetween(held.at, at) < kTap)
    {
        MacroStep& step = m_steps.back();
        step.kind = Kind::Key;
        step.keys.key = usage;

        addHeldModifiers(&step);
        m_last = at;
        return;
    }

    const auto from = m_steps.begin() + std::ptrdiff_t(held.step) + 1;

    const auto matches = [&](const MacroStep& s)
    {
        return s.kind == Kind::Wait ||
               (s.kind == Kind::Key &&
                std::find(s.keys.modifiers.begin(), s.keys.modifiers.end(), usage) != s.keys.modifiers.end());
    };

    const bool onlyKeys = Keys::modifier(usage) && !alone && std::all_of(from, m_steps.end(), matches);
    if (onlyKeys)
    {
        takeOut(held.step);
        m_last = at;
        return;
    }

    reach(at);
    push(Kind::Release).keys.key = usage;
}

void MacroRecorder::addHeldModifiers(MacroStep* step) const
{
    for (const Held& held : m_held)
    {
        if (Keys::modifier(held.usage))
        {
            step->keys.modifiers.push_back(held.usage);
        }
    }
}

void MacroRecorder::takeOut(std::size_t step)
{
    m_steps.erase(m_steps.begin() + std::ptrdiff_t(step));

    for (Held& held : m_held)
    {
        if (held.step > step)
        {
            --held.step;
        }
    }
}

std::optional<Macro> MacroRecorder::finish(const std::string& name)
{
    while (!m_held.empty())
    {
        keyUp(m_held.back().usage, m_last.value_or(Clock::time_point{}));
    }

    const auto matches = [](const MacroStep& s)
    {
        return s.kind == Kind::Click && s.count == 0;
    };

    std::erase_if(m_steps,
                  matches); // a button never let go

    Macro macro;
    macro.name = name;
    macro.display = m_display;
    macro.steps = std::move(m_steps);

    m_steps.clear();

    if (macro.steps.empty())
    {
        return std::nullopt;
    }

    return macro;
}

} // namespace updraft::desk
