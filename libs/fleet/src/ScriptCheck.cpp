#include "updraft/fleet/ScriptCheck.h"

#include "updraft/base/Text.h"

#include <cctype>

namespace updraft::fleet
{

std::optional<bool> ScriptCheck::holds(bool ended, std::int64_t exitCode, std::string_view output,
                                       const std::function<bool(const std::string&)>& exists) const
{
    std::int64_t want = 0;
    switch (kind)
    {
    case Kind::ExitCode:
        return ended && base::Text::toInt64(value, &want) && want == exitCode;
    case Kind::OutputContains:
        return base::Text::contains(output, value);
    case Kind::FileExists:
        return exists(value);
    case Kind::Program:
        break;
    }

    return std::nullopt;
}

} // namespace updraft::fleet
