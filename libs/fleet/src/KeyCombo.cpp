#include "updraft/fleet/KeyCombo.h"

#include "updraft/base/Text.h"
#include "updraft/fleet/Keys.h"

#include <algorithm>

namespace updraft::fleet
{

// Every part but the last must be a modifier, none twice; the last is any key.
std::optional<KeyCombo> KeyCombo::parse(std::string_view text)
{
    const std::vector<std::string> parts = base::Text::split(text, '+');
    KeyCombo combo;
    for (std::size_t i = 0; i < parts.size(); ++i)
    {
        const auto usage = Keys::usage(parts[i]);

        if (!usage)
        {
            return std::nullopt;
        }

        if (std::find(combo.modifiers.begin(), combo.modifiers.end(), *usage) != combo.modifiers.end())
        {
            return std::nullopt;
        }

        if (i + 1 == parts.size())
        {
            combo.key = *usage;
            return combo;
        }

        if (!Keys::modifier(*usage))
        {
            return std::nullopt;
        }

        combo.modifiers.push_back(*usage);
    }

    return std::nullopt;
}

std::string KeyCombo::text() const
{
    std::string out;

    for (const std::uint16_t m : modifiers)
    {
        out += Keys::name(m) + "+";
    }

    return out + Keys::name(key);
}

} // namespace updraft::fleet
