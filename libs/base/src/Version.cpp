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
    std::string_view s = Grammar::trim(text);

    if (!s.empty() && s.front() == 'v')
    {
        s.remove_prefix(1);
    }

    std::string_view build;
    bool hasBuild = false;

    if (const auto plus = s.find('+'); plus != std::string_view::npos)
    {
        build = s.substr(plus + 1);
        s = s.substr(0, plus);
        hasBuild = true;
    }

    std::string_view pre;
    bool hasPre = false;

    if (const auto dash = s.find('-'); dash != std::string_view::npos)
    {
        pre = s.substr(dash + 1);
        s = s.substr(0, dash);
        hasPre = true;
    }

    const auto core = Grammar::split(s, '.');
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

    Version v(n[0], n[1], n[2]);

    if (hasPre)
    {
        for (const auto id : Grammar::split(pre, '.'))
        {
            if (!Grammar::identifier(id, true))
            {
                return std::nullopt;
            }

            v.m_pre.emplace_back(id);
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

        v.m_build = std::string(build);
    }

    return v;
}

std::string Version::toString() const
{
    std::string s = std::to_string(m_major) + '.' + std::to_string(m_minor) + '.' + std::to_string(m_patch);

    for (std::size_t i = 0; i < m_pre.size(); ++i)
    {
        s += (i ? '.' : '-') + m_pre[i];
    }

    if (!m_build.empty())
    {
        s += '+' + m_build;
    }

    return s;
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
        const std::string& x = a.m_pre[i];
        const std::string& y = b.m_pre[i];
        const bool xn = Grammar::isDigits(x);
        const bool yn = Grammar::isDigits(y);
        if (xn && yn)
        {
            // Equal-length digit strings compare in order; a longer one is larger (no leading zeros here).
            if (x.size() != y.size())
            {
                return x.size() < y.size() ? -1 : 1;
            }

            if (int c = x.compare(y))
            {
                return c < 0 ? -1 : 1;
            }
        }
        else if (xn != yn)
        {
            return xn ? -1 : 1; // numeric identifiers have lower precedence
        }
        else if (int c = x.compare(y))
        {
            return c < 0 ? -1 : 1; // ASCII order
        }
    }

    return cmpUnsigned(a.m_pre.size(), b.m_pre.size());
}

} // namespace updraft::base
