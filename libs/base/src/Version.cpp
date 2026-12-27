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
    int n[3] = {};

    if (core.size() != 3)
    {
        return std::nullopt;
    }

    for (int i = 0; i < 3; ++i)
    {
        if (!Grammar::number(core[i], &n[i]))
        {
            return std::nullopt;
        }
    }

    Version version(n[0], n[1], n[2]);

    if (hasPre)
    {
        for (const auto id : Grammar::split(pre, '.'))
        {
            if (!Grammar::identifier(id, true))
            {
                return std::nullopt;
            }

            version.m_pre.emplace_back(id);
        }
    }

    if (hasBuild)
    {
        for (const auto id : Grammar::split(build, '.'))
        {
            if (!Grammar::identifier(id, false))
            {
                return std::nullopt;
            }
        }

        version.m_build = std::string(build);
    }

    return version;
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
        const std::string& one = a.m_pre[i];
        const std::string& text = b.m_pre[i];
        const bool xn = Grammar::isDigits(one);
        const bool yn = Grammar::isDigits(text);
        if (xn && yn)
        {
            // Equal-length digit strings compare in order; a longer one is larger (no leading zeros here).
            if (one.size() != text.size())
            {
                return one.size() < text.size() ? -1 : 1;
            }

            if (int c = one.compare(text))
            {
                return c < 0 ? -1 : 1;
            }
        }
        else if (xn != yn)
        {
            return xn ? -1 : 1; // numeric identifiers have lower precedence
        }
        else if (int c = one.compare(text))
        {
            return c < 0 ? -1 : 1; // ASCII order
        }
    }

    return cmpUnsigned(a.m_pre.size(), b.m_pre.size());
}

} // namespace updraft::base
