#include "updraft/base/Url.h"

#include <cctype>

namespace updraft::base
{

namespace
{

class Chars
{
public:
    static bool alpha(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

    static bool digit(char c) { return c >= '0' && c <= '9'; }

    static bool hex(char c) { return digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }

    static bool unreserved(char c) { return alpha(c) || digit(c) || c == '-' || c == '.' || c == '_' || c == '~'; }

    static bool subDelim(char c) { return std::string_view("!$&'()*+,;=").find(c) != std::string_view::npos; }

    // Every character is allowed by `extra`, unreserved, a sub-delimiter, or part of a valid %XX escape.
    static bool valid(std::string_view s, std::string_view extra)
    {
        for (std::size_t i = 0; i < s.size(); ++i)
        {
            const char c = s[i];

            if (c == '%')
            {
                if (i + 2 >= s.size())
                {
                    return false;
                }

                if (!hex(s[i + 1]) || !hex(s[i + 2]))
                {
                    return false;
                }

                i += 2;
                continue;
            }

            if (!unreserved(c) && !subDelim(c) && extra.find(c) == std::string_view::npos)
            {
                return false;
            }
        }

        return true;
    }

    static std::string lower(std::string_view s)
    {
        std::string r(s);

        for (char& c : r)
        {
            c = char(std::tolower(static_cast<unsigned char>(c)));
        }

        return r;
    }
};

} // namespace

std::string Url::percentEncode(std::string_view text, bool keepSlash)
{
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string out;

    for (const char ch : text)
    {
        const auto c = static_cast<unsigned char>(ch);

        const bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' ||
                           c == '.' || c == '_' || c == '~' || (keepSlash && c == '/');
        if (plain)
        {
            out += ch;
            continue;
        }

        out += '%';
        out += kHex[c >> 4];
        out += kHex[c & 15];
    }

    return out;
}

std::string Url::percentDecode(std::string_view text)
{
    const auto nibble = [](char c)
    {
        return Chars::digit(c) ? c - '0' : (c | 0x20) - 'a' + 10;
    };

    std::string out;
    out.reserve(text.size());

    for (std::size_t i = 0; i < text.size(); ++i)
    {
        if (text[i] == '%' && i + 2 < text.size() && Chars::hex(text[i + 1]) && Chars::hex(text[i + 2]))
        {
            out += char(nibble(text[i + 1]) * 16 + nibble(text[i + 2]));
            i += 2;
            continue;
        }

        out += text[i];
    }

    return out;
}

std::optional<Url> Url::parse(std::string_view text)
{
    Url u;
    const auto colon = text.find(':');

    if (colon == std::string_view::npos || colon == 0 || !Chars::alpha(text[0]))
    {
        return std::nullopt;
    }

    for (char c : text.substr(0, colon))
    {
        if (!Chars::alpha(c) && !Chars::digit(c) && c != '+' && c != '-' && c != '.')
        {
            return std::nullopt;
        }
    }

    u.m_scheme = Chars::lower(text.substr(0, colon));
    std::string_view rest = text.substr(colon + 1);

    if (const auto hash = rest.find('#'); hash != std::string_view::npos)
    {
        if (!Chars::valid(rest.substr(hash + 1), ":@/?"))
        {
            return std::nullopt;
        }

        u.m_hasFragment = true;
        u.m_fragment = std::string(rest.substr(hash + 1));
        rest = rest.substr(0, hash);
    }

    if (const auto q = rest.find('?'); q != std::string_view::npos)
    {
        if (!Chars::valid(rest.substr(q + 1), ":@/?"))
        {
            return std::nullopt;
        }

        u.m_hasQuery = true;
        u.m_query = std::string(rest.substr(q + 1));
        rest = rest.substr(0, q);
    }

    if (rest.substr(0, 2) == "//")
    {
        u.m_hasAuthority = true;
        rest = rest.substr(2);
        const auto slash = rest.find('/');
        std::string_view authority = rest.substr(0, slash);
        rest = slash == std::string_view::npos ? std::string_view() : rest.substr(slash);

        if (const auto at = authority.rfind('@'); at != std::string_view::npos)
        {
            if (!Chars::valid(authority.substr(0, at), ":"))
            {
                return std::nullopt;
            }

            u.m_userInfo = std::string(authority.substr(0, at));

            if (u.m_userInfo.empty())
            {
                u.m_userInfo = "@"; // "https://@host" still names (empty) credentials
            }

            authority = authority.substr(at + 1);
        }

        std::string_view host = authority;

        if (!authority.empty() && authority.front() == '[')
        {
            const auto close = authority.find(']');

            if (close == std::string_view::npos)
            {
                return std::nullopt;
            }

            for (char c : authority.substr(1, close - 1))
            {
                if (!Chars::hex(c) && c != ':' && c != '.')
                {
                    return std::nullopt;
                }
            }

            host = authority.substr(0, close + 1);
            authority = authority.substr(close + 1);

            if (!authority.empty() && authority.front() != ':')
            {
                return std::nullopt;
            }
        }
        else
        {
            const auto pc = authority.find(':');
            host = authority.substr(0, pc);
            authority = pc == std::string_view::npos ? std::string_view() : authority.substr(pc);

            if (!Chars::valid(host, "") || host.find('%') != std::string_view::npos)
            {
                return std::nullopt;
            }
        }

        if (!authority.empty())
        { // ":port"
            const std::string_view p = authority.substr(1);

            if (p.empty() || p.size() > 5)
            {
                return std::nullopt;
            }

            int port = 0;

            for (char c : p)
            {
                if (!Chars::digit(c))
                {
                    return std::nullopt;
                }

                port = port * 10 + (c - '0');
            }

            if (port > 65535)
            {
                return std::nullopt;
            }

            u.m_port = port;
        }

        u.m_host = Chars::lower(host);
    }

    if (!Chars::valid(rest, ":@/"))
    {
        return std::nullopt;
    }

    u.m_path = std::string(rest);
    return u;
}

std::string Url::authority() const
{
    std::string a;

    if (!m_userInfo.empty())
    {
        a += m_userInfo == "@" ? "@" : m_userInfo + "@";
    }

    a += m_host;

    if (m_port >= 0)
    {
        a += ":" + std::to_string(m_port);
    }

    return a;
}

std::string Url::toString() const
{
    std::string s = m_scheme + ":";

    if (m_hasAuthority)
    {
        s += "//" + authority();
    }

    s += m_path;

    if (m_hasQuery)
    {
        s += "?" + m_query;
    }

    if (m_hasFragment)
    {
        s += "#" + m_fragment;
    }

    return s;
}

int Url::effectivePort() const
{
    if (m_port >= 0)
    {
        return m_port;
    }

    if (m_scheme == "https")
    {
        return 443;
    }

    return m_scheme == "http" ? 80 : -1;
}

std::string Url::forCommand(std::string_view text)
{
    const auto u = parse(text);
    if (!u || (u->scheme() != "https" && u->scheme() != "http") || u->host().empty() || !u->userInfo().empty())
    {
        return {};
    }

    const bool plain =
        text.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789.:/-_[]") ==
        std::string_view::npos;
    return plain ? std::string(text) : std::string();
}

bool Url::sameOrigin(const Url& a, const Url& b)
{
    return a.m_scheme == b.m_scheme && a.m_host == b.m_host && a.effectivePort() == b.effectivePort();
}

std::string Url::removeDotSegments(std::string_view in)
{
    std::string out;
    const auto popLast = [&out]
    {
        const std::size_t cut = out.rfind('/');
        out.erase(cut == std::string::npos ? 0 : cut);
    };

    while (!in.empty())
    {
        if (in.substr(0, 3) == "../")
        {
            in.remove_prefix(3);
        }
        else if (in.substr(0, 2) == "./")
        {
            in.remove_prefix(2);
        }
        else if (in.substr(0, 3) == "/./")
        {
            in.remove_prefix(2);
        }
        else if (in == "/.")
        {
            in = "/";
        }
        else if (in.substr(0, 4) == "/../")
        {
            in.remove_prefix(3);
            popLast();
        }
        else if (in == "/..")
        {
            in = "/";
            popLast();
        }
        else if (in == "." || in == "..")
        {
            in = {};
        }
        else
        {
            const std::size_t next = in.find('/', 1);
            out += in.substr(0, next);
            in.remove_prefix(next == std::string_view::npos ? in.size() : next);
        }
    }

    return out;
}

namespace
{

// The parts of a relative reference (RFC 3986 section 4.2), still encoded.
struct Reference
{
    std::string_view path, query, fragment;
    bool hasQuery = false, hasFragment = false;

    static bool hasScheme(std::string_view r)
    {
        const std::size_t colon = r.find(':');

        if (colon == 0 || colon == std::string_view::npos || colon > r.find_first_of("/?#"))
        {
            return false;
        }

        if (!Chars::alpha(r[0]))
        {
            return false;
        }

        for (char c : r.substr(0, colon))
        {
            if (!Chars::alpha(c) && !Chars::digit(c) && c != '+' && c != '-' && c != '.')
            {
                return false;
            }
        }

        return true;
    }

    static Reference split(std::string_view r)
    {
        Reference ref;

        if (const auto hash = r.find('#'); hash != std::string_view::npos)
        {
            ref.hasFragment = true;
            ref.fragment = r.substr(hash + 1);
            r = r.substr(0, hash);
        }

        if (const auto q = r.find('?'); q != std::string_view::npos)
        {
            ref.hasQuery = true;
            ref.query = r.substr(q + 1);
            r = r.substr(0, q);
        }

        ref.path = r;
        return ref;
    }
};

} // namespace

std::optional<Url> Url::resolve(const Url& base, std::string_view reference)
{
    if (Reference::hasScheme(reference))
    {
        return parse(reference);
    }

    if (reference.substr(0, 2) == "//")
    {
        return parse(base.m_scheme + ":" + std::string(reference));
    }

    const Reference ref = Reference::split(reference);
    std::string path, query = ref.hasQuery ? std::string(ref.query) : base.m_query;
    bool hasQuery = ref.hasQuery || base.m_hasQuery;

    if (ref.path.empty())
    {
        path = base.m_path;
    }
    else if (ref.path.front() == '/')
    {
        path = removeDotSegments(ref.path);
        hasQuery = ref.hasQuery;
        query = std::string(ref.query);
    }
    else
    {
        const std::size_t slash = base.m_path.rfind('/');
        const std::string merged =
            base.m_hasAuthority && base.m_path.empty()
                ? "/" + std::string(ref.path)
                : (slash == std::string::npos ? std::string() : base.m_path.substr(0, slash + 1)) +
                      std::string(ref.path);
        path = removeDotSegments(merged);
        hasQuery = ref.hasQuery;
        query = std::string(ref.query);
    }

    std::string text = base.m_scheme + ":" + (base.m_hasAuthority ? "//" + base.authority() : "") + path;

    if (hasQuery)
    {
        text += "?" + query;
    }

    if (ref.hasFragment)
    {
        text += "#" + std::string(ref.fragment);
    }

    return parse(text);
}

} // namespace updraft::base
