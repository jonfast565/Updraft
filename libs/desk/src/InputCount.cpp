#include "InputCount.h"

#include <algorithm>

namespace updraft::desk
{

void InputCount::note(const InputEvent& e)
{
    keys += e.kind == InputEvent::Kind::Key && e.down ? 1 : 0;
    clicks += e.kind == InputEvent::Kind::Button && e.down ? 1 : 0;

    if (e.kind != InputEvent::Kind::Text)
    {
        return;
    }

    const auto begins = [](char c)
    {
        return (c & 0xC0) != 0x80;
    };

    characters += int(std::ranges::count_if(e.text, begins));
}

} // namespace updraft::desk
