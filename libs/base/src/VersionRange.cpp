#include "updraft/base/VersionRange.h"

#include "Grammar.h"
#include "updraft/base/Version.h"

#include <algorithm>
#include <cctype>

namespace updraft::base
{

std::optional<VersionRange> VersionRange::parse(std::string_view text)
{
    VersionRange range;
    range.m_text = std::string(Grammar::trim(text));

    std::string_view rest = range.m_text;
    while (!rest.empty())
    {
        const auto sep = rest.find_first_of(" \t\r\n,");
        std::string_view part = rest.substr(0, sep);

        rest = sep == std::string_view::npos ? std::string_view() : rest.substr(sep + 1);

        if (part.empty() || part == "*")
        {
            continue;
        }

        Op op = Op::Eq;

        if (part.substr(0, 2) == ">=")
        {
            op = Op::Ge;
            part.remove_prefix(2);
        }
        else if (part.substr(0, 2) == "<=")
        {
            op = Op::Le;
            part.remove_prefix(2);
        }
        else if (part.front() == '>')
        {
            op = Op::Gt;
            part.remove_prefix(1);
        }
        else if (part.front() == '<')
        {
            op = Op::Lt;
            part.remove_prefix(1);
        }
        else if (part.front() == '=')
        {
            part.remove_prefix(1);
        }

        const auto version = Version::parse(part);

        if (!version)
        {
            return std::nullopt;
        }

        range.m_comparators.push_back({ op, *version });
    }

    return range;
}

bool VersionRange::contains(const Version& v) const
{
    const auto matches = [&](const Comparator& c)
    {
        const int cmp = Version::compare(v, c.v);
        switch (c.op)
        {
        case Op::Eq:
            return cmp == 0;
        case Op::Lt:
            return cmp < 0;
        case Op::Le:
            return cmp <= 0;
        case Op::Gt:
            return cmp > 0;
        case Op::Ge:
            return cmp >= 0;
        }

        return false;
    };

    return std::all_of(m_comparators.begin(), m_comparators.end(), matches);
}

} // namespace updraft::base
