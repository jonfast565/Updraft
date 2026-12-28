#include "AssocNames.h"

#include "updraft/base/Text.h"
#include "updraft/uds/OpEnv.h"

#include <algorithm>
#include <cstring>

namespace updraft::uds
{

std::string AssocNames::asciiLower(std::string s)
{
    for (char& c : s)
    {
        if (c >= 'A' && c <= 'Z')
        {
            c = char(c - 'A' + 'a');
        }
    }

    return s;
}

std::string AssocNames::alnum(const std::string& s)
{
    std::string out;

    for (const char c : s)
    {
        if (asciiAlnum(c))
        {
            out += c;
        }
    }

    return out;
}

std::string AssocNames::appBase(const OpEnv& env)
{
    std::string text = alnum(env.prog.product.empty() ? env.prog.name : env.prog.product);

    if (text.empty() || !asciiAlpha(text[0]))
    {
        text = "App" + text;
    }

    return text;
}

bool AssocNames::validMime(const std::string& m)
{
    const std::size_t slash = m.find('/');

    if (slash == std::string::npos || slash == 0 || slash + 1 == m.size())
    {
        return false;
    }

    const std::string type = m.substr(0, slash);
    const std::string sub = m.substr(slash + 1);

    const auto matches = [](char c)
    {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '+' || c == '-';
    };

    const bool lowerType = std::all_of(type.begin(), type.end(), matches);

    return lowerType && allOf(sub, ".+_-");
}

bool AssocNames::validBundleId(const std::string& id)
{
    const std::vector<std::string> parts = base::Text::split(id, '.');

    const auto matches = [](const std::string& p)
    {
        return !p.empty() && allOf(p, "-");
    };

    return parts.size() >= 2 && std::all_of(parts.begin(), parts.end(), matches);
}

} // namespace updraft::uds
