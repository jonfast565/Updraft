#include "updraft/github/RepoRef.h"

#include "updraft/base/Text.h"

namespace updraft
{

RepoRef RepoRef::parse(std::string_view s)
{
    const auto parts = base::Text::split(s, '/');

    if (parts.size() != 2)
    {
        return {};
    }

    return { base::Text::trimmed(parts[0]), base::Text::trimmed(parts[1]) };
}

} // namespace updraft
