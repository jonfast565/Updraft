#include "ControlTurn.h"

#include <utility>

namespace updraft::desk
{

using std::chrono::milliseconds;
using M = Messages;

void ControlTurn::refuse(const std::string& why)
{
    m_opt.allowed = false;
    m_opt.whyNot = why;
}

InputCount ControlTurn::count() const
{
    const std::lock_guard lock(m_lock);

    return m_count;
}

int ControlTurn::seconds() const
{
    const std::lock_guard lock(m_lock);
    auto all = m_before;

    if (m_since != Clock::time_point{})
    {
        all += std::chrono::duration_cast<milliseconds>(Clock::now() - m_since);
    }

    return int((all.count() + 500) / 1000);
}

// Whoever gives it back leaves nothing behind: no key down, no macro, and the person's own mouse works again.
void ControlTurn::take(bool on)
{
    const bool now = on && m_opt.allowed;

    if (m_taken.exchange(now) == now)
    {
        return m_host.answer(M::Controlled
        {
            now
        });
    }

    {
        const std::lock_guard lock(m_lock);

        const auto at = Clock::now();
        if (now)
        {
            m_since = at;
        }
        else
        {
            m_before += std::chrono::duration_cast<milliseconds>(at - std::exchange(m_since, {}));
        }
    }

    if (now)
    {
        m_holdWish = true;
    }
    else
    {
        m_host.stopMacro();
        m_desktop.releaseAll();
        m_down.clear();
    }

    m_changed = true;
    m_host.send(M::Controlled
    {
        now
    });
    m_host.controlled(now);
}

// Input of somebody who only watches is refused here, whatever the viewer sends.
void ControlTurn::input(const InputEvent& e)
{
    if (!m_taken)
    {
        if (!std::exchange(m_toldWatching, true))
        {
            m_host.send(M::Notice
            {
                "view-only"
            });
        }

        return;
    }

    if (m_host.macroRuns() || !m_host.usable() || attends(e))
    {
        return;
    }

    if (e.kind == InputEvent::Kind::Move)
    {
        m_host.steers(e.x, e.y); // first: the system may tell of it before inject() is back
    }

    std::string why;
    if (!m_desktop.inject(e, &why))
    {
        return m_host.answer(M::Notice
        {
            "input-refused"
        });
    }

    const std::lock_guard lock(m_lock);

    m_count.note(e);
}

void ControlTurn::hold(bool viewerThere)
{
    if (!m_opt.hold || (!m_taken && !m_holding))
    {
        return;
    }

    const bool want = viewerThere && m_taken && m_holdWish && !m_host.macroWaits();
    LocalInput now = LocalInput::Free;

    if (want || m_holding)
    {
        now = m_desktop.holdLocal(want);
    }

    m_holding = want;

    if (!want && m_holds == LocalInput::Cannot)
    {
        now = LocalInput::Cannot; // it still can't
    }

    if (std::exchange(m_holds, now) == now)
    {
        return;
    }

    m_host.send(M::Held
    {
        now
    });
    m_host.held(now);
}

bool ControlTurn::attends(const InputEvent& e)
{
    constexpr std::uint16_t kDelete = 0x4C;
    constexpr std::uint16_t kLeftCtrl = 0xE0;
    constexpr std::uint16_t kLeftAlt = 0xE2;
    constexpr std::uint16_t kRight = 4;

    if (!m_opt.attention || e.kind != InputEvent::Kind::Key)
    {
        return false;
    }

    if (e.down)
    {
        m_down.insert(e.usage);
    }
    else
    {
        m_down.erase(e.usage);
    }

    const auto held = [this](std::uint16_t left)
    {
        return m_down.contains(left) || m_down.contains(left + kRight);
    };

    if (e.usage != kDelete || !e.down || !held(kLeftCtrl) || !held(kLeftAlt))
    {
        return false;
    }

    m_desktop.releaseAll(); // the screen that comes gets no half of it
    m_opt.attention();
    return true;
}

} // namespace updraft::desk
