#include "updraft/base/Version.h"

#include <algorithm>
#include <cctype>
#include <charconv>

namespace updraft::base
{

namespace
{

// Hand-rolled semver grammar (semver.org section 2, 9, 10); each helper consumes from the front of `s`.
class Grammar
{
public:
    static bool isDigits(std::string_view s)
    {
        return !s.empty() && std::all_of(s.begin(), s.end(),
                                         [](unsigned char c)
                                         {
                                             return std::isdigit(c);
                                         });
    }

    static bool isIdentChar(unsigned char c) { return std::isalnum(c) || c == '-'; }

    // "0" or digits without a leading zero; false on overflow of int.
    static bool number(std::string_view s, int* out)
    {
        if (!isDigits(s) || (s.size() > 1 && s[0] == '0'))
        {
            return false;
        }

        const auto r = std::from_chars(s.data(), s.data() + s.size(), *out);
        return r.ec == std::errc() && r.ptr == s.data() + s.size();
    }

    static std::vector<std::string_view> split(std::string_view s, char sep)
    {
        std::vector<std::string_view> out;
        for (std::size_t at = 0;;)
        {
            const std::size_t next = s.find(sep, at);
            out.push_back(s.substr(at, next == std::string_view::npos ? next : next - at));

            if (next == std::string_view::npos)
            {
                return out;
            }

            at = next + 1;
        }
    }

    // An identifier of [0-9A-Za-z-]; numeric ones in a pre-release have no leading zero.
    static bool identifier(std::string_view s, bool preRelease)
    {
        if (s.empty() || !std::all_of(s.begin(), s.end(),
                                      [](unsigned char c)
                                      {
                                          return isIdentChar(c);
                                      }))
        {
            return false;
        }

        return !(preRelease && isDigits(s) && s.size() > 1 && s[0] == '0');
    }

    static std::string_view trim(std::string_view s)
    {
        while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front())))
        {
            s.remove_prefix(1);
        }

        while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back())))
        {
            s.remove_suffix(1);
        }

        return s;
    }
};

int cmpUnsigned(unsigned long long a, unsigned long long b)
{
    return a < b ? -1 : (a > b ? 1 : 0);
}

} // namespace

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
        const bool xn = Grammar::isDigits(x), yn = Grammar::isDigits(y);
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

std::optional<VersionRange> VersionRange::parse(std::string_view text)
{
    VersionRange r;
    r.m_text = std::string(Grammar::trim(text));

    std::string_view rest = r.m_text;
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

        const auto v = Version::parse(part);

        if (!v)
        {
            return std::nullopt;
        }

        r.m_comparators.push_back({ op, *v });
    }

    return r;
}

bool VersionRange::contains(const Version& v) const
{
    return std::all_of(m_comparators.begin(), m_comparators.end(),
                       [&](const Comparator& c)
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
                       });
}

} // namespace updraft::base
