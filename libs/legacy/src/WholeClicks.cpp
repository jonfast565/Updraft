#include "updraft/legacy/WholeClicks.h"

#include <utility>

namespace updraft::legacy
{

using desk::InputEvent;
using Kind = InputEvent::Kind;

std::vector<InputEvent> WholeClicks::take(const InputEvent& e)
{
    if (m_held.empty() && !(e.kind == Kind::Button && e.down))
    {
        return { e };
    }

    const bool full = m_held.size() >= kMost;
    const bool move = e.kind == Kind::Move;
    if (full && move && m_held.back().kind == Kind::Move)
    {
        m_held.back() = e;
    }
    else if (!full || !move)
    {
        m_held.push_back(e);
    }

    const InputEvent& first = m_held.front();
    if (e.kind != Kind::Button || e.down || e.button != first.button)
    {
        return {};
    }

    return std::exchange(m_held, {});
}

} // namespace updraft::legacy
