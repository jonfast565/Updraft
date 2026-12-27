#include "updraft/uds/EnvBackend.h"

#include "Snippets.h"

#include <algorithm>

namespace updraft::uds
{

bool EnvBackend::validVarName(const std::string& n)
{
    if (n.empty() || !(Snippets::asciiAlpha(n[0]) || n[0] == '_'))
    {
        return false;
    }

    const auto matches = [](char c)
    {
        return Snippets::asciiAlnum(c) || c == '_';
    };

    return std::all_of(n.begin(), n.end(), matches);
}

} // namespace updraft::uds
