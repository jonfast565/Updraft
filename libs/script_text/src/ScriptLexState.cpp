#include "updraft/script_text/ScriptLexState.h"

namespace updraft::fleet
{

std::uint32_t ScriptLexState::hash() const
{
    std::uint32_t h = 2166136261u;

    const auto mix = [&h](std::uint32_t v)
    {
        h = (h ^ v) * 16777619u;
    };

    const auto text = [&](const std::u16string& s)
    {
        mix(std::uint32_t(s.size()));

        for (const char16_t c : s)
        {
            mix(c);
        }
    };

    mix(std::uint32_t(in));
    text(open);
    text(close);

    for (const std::uint32_t v :
         {
             std::uint32_t(escape), std::uint32_t(doubled), std::uint32_t(manyLines), std::uint32_t(lineStart),
             std::uint32_t(depth), std::uint32_t(parts), std::uint32_t(kind)
         })
    {
        mix(v);
    }

    for (const HereDoc& d : pending)
    {
        text(d.end);
        mix(d.indented);
    }

    return h;
}

} // namespace updraft::fleet
