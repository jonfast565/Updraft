#include "updraft/desk/HeldInput.h"

namespace updraft::desk
{

void HeldInput::note(const InputEvent& e)
{
    if (e.kind != InputEvent::Kind::Key && e.kind != InputEvent::Kind::Button)
    {
        return;
    }

    const auto matches = [&](const InputEvent& h)
    {
        return h.kind == e.kind && h.usage == e.usage && h.button == e.button;
    };

    std::erase_if(m_held, matches);

    if (e.down)
    {
        m_held.push_back(e);
    }
}

void HeldInput::release(const std::function<bool(const InputEvent&)>& send)
{
    std::vector<InputEvent> kept;

    for (InputEvent& up : takeReleases())
    {
        if (send(up))
        {
            continue;
        }

        up.down = true;
        kept.insert(kept.begin(), up);
    }

    m_held = std::move(kept);
}

std::vector<InputEvent> HeldInput::takeReleases()
{
    std::vector<InputEvent> out(m_held.rbegin(), m_held.rend());

    for (InputEvent& e : out)
    {
        e.down = false;
    }

    m_held.clear();
    return out;
}

} // namespace updraft::desk
