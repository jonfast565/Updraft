#include "updraft/base/Version.h"

#include "Grammar.h"

#include <algorithm>
#include <cctype>

namespace updraft::base
{

int Version::cmpUnsigned(unsigned long long a, unsigned long long b)
{
    return a < b ? -1 : (a > b ? 1 : 0);
}

std::optional<Version> Version::parse(std::string_view text)
{
    std::string_view trim = Grammar::trim(text);

    if (!trim.empty() && trim.front() == 'v')
    {
        trim.remove_prefix(1);
    }

    std::string_view build;
    bool hasBuild = false;

    if (const auto plus = trim.find('+'); plus != std::string_view::npos)
    {
        build = trim.substr(plus + 1);
        trim = trim.substr(0, plus);
        hasBuild = true;
    }

    std::string_view pre;
    bool hasPre = false;

    if (const auto dash = trim.find('-'); dash != std::string_view::npos)
    {
        pre = trim.substr(dash + 1);
        trim = trim.substr(0, dash);
        hasPre = true;
    }

    const auto core = Grammar::split(trim, '.');
    int numbers[3] = {};

    if (core.size() != 3)
    {
        return std::nullopt;
    }

    for (int i = 0; i < 3; ++i)
    {
        if (!Grammar::number(core[i], &numbers[i]))
        {
            return std::nullopt;
        }
    }

    Version version(numbers[0], numbers[1], numbers[2]);

    if (hasPre)
    {
        auto pieces = identifiers(pre, true);

        if (!pieces)
        {
            return std::nullopt;
        }

        version.m_pre = std::move(*pieces);
    }

    if (hasBuild)
    {
        if (!identifiers(build, false))
        {
            return std::nullopt;
        }

        version.m_build = std::string(build);
    }

    return version;
}

std::optional<std::vector<std::string>> Version::identifiers(std::string_view text, bool isPreRelease)
{
    std::vector<std::string> pieces;

    for (const auto piece : Grammar::split(text, '.'))
    {
        if (!Grammar::identifier(piece, isPreRelease))
        {
            return std::nullopt;
        }

        pieces.emplace_back(piece);
    }

    return pieces;
}

std::string Version::toString() const
{
    std::string text = std::to_string(m_major) + '.' + std::to_string(m_minor) + '.' + std::to_string(m_patch);

    for (std::size_t i = 0; i < m_pre.size(); ++i)
    {
        text += (i ? '.' : '-') + m_pre[i];
    }

    if (!m_build.empty())
    {
        text += '+' + m_build;
    }

    return text;
}

int Version::compareIdentifiers(const std::string& a, const std::string& b)
{
    const bool isNumberA = Grammar::isDigits(a);

    const bool isNumberB = Grammar::isDigits(b);
    if (isNumberA != isNumberB)
    {
        return isNumberA ? -1 : 1; // numeric identifiers have lower precedence
    }

    // Equal-length digit strings compare in order; a longer one is larger (no leading zeros here).
    if (isNumberA && a.size() != b.size())
    {
        return a.size() < b.size() ? -1 : 1;
    }

    const int order = a.compare(b); // ASCII order

    return order == 0 ? 0 : (order < 0 ? -1 : 1);
}

int Version::compare(const Version& a, const Version& b)
{
    if (int c = cmpUnsigned(static_cast<unsigned>(a.m_major), static_cast<unsigned>(b.m_major)))
    {
        return c;
    }

    if (int c = cmpUnsigned(static_cast<unsigned>(a.m_minor), static_cast<unsigned>(b.m_minor)))
    {
        return c;
    }

    if (int c = cmpUnsigned(static_cast<unsigned>(a.m_patch), static_cast<unsigned>(b.m_patch)))
    {
        return c;
    }

    // A version without pre-release has higher precedence.
    if (a.m_pre.empty() || b.m_pre.empty())
    {
        return a.m_pre.empty() == b.m_pre.empty() ? 0 : (a.m_pre.empty() ? 1 : -1);
    }

    const std::size_t n = std::min(a.m_pre.size(), b.m_pre.size());
    for (std::size_t i = 0; i < n; ++i)
    {
        if (int c = compareIdentifiers(a.m_pre[i], b.m_pre[i]))
        {
            return c;
        }
    }

    return cmpUnsigned(a.m_pre.size(), b.m_pre.size());
}

} // namespace updraft::base
