#include "updraft/base/Url.h"

#include <cctype>

namespace updraft::base {

namespace {

class Chars {
public:
    static bool alpha(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
    static bool digit(char c) { return c >= '0' && c <= '9'; }
    static bool hex(char c) { return digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
    static bool unreserved(char c) { return alpha(c) || digit(c) || c == '-' || c == '.' || c == '_' || c == '~'; }
    static bool subDelim(char c) { return std::string_view("!$&'()*+,;=").find(c) != std::string_view::npos; }
    // Every character is allowed by `extra`, unreserved, a sub-delimiter, or part of a valid %XX escape.
    static bool valid(std::string_view s, std::string_view extra)
    {
        for (std::size_t i = 0; i < s.size(); ++i) {
            const char c = s[i];
            if (c == '%') {
                if (i + 2 >= s.size()) return false;
                if (!hex(s[i + 1]) || !hex(s[i + 2])) return false;
                i += 2;
                continue;
            }
            if (!unreserved(c) && !subDelim(c) && extra.find(c) == std::string_view::npos) return false;
        }
        return true;
    }
    static std::string lower(std::string_view s)
    {
        std::string r(s);
        for (char &c : r) c = char(std::tolower(static_cast<unsigned char>(c)));
        return r;
    }
};

} // namespace

std::string Url::percentDecode(std::string_view text)
{
    const auto nibble = [](char c) { return Chars::digit(c) ? c - '0' : (c | 0x20) - 'a' + 10; };
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '%' && i + 2 < text.size() && Chars::hex(text[i + 1]) && Chars::hex(text[i + 2])) {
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
    if (colon == std::string_view::npos || colon == 0 || !Chars::alpha(text[0])) return std::nullopt;
    for (char c : text.substr(0, colon))
        if (!Chars::alpha(c) && !Chars::digit(c) && c != '+' && c != '-' && c != '.') return std::nullopt;
    u.m_scheme = Chars::lower(text.substr(0, colon));
    std::string_view rest = text.substr(colon + 1);

    if (const auto hash = rest.find('#'); hash != std::string_view::npos) {
        if (!Chars::valid(rest.substr(hash + 1), ":@/?")) return std::nullopt;
        u.m_hasFragment = true;
        rest = rest.substr(0, hash);
    }
    if (const auto q = rest.find('?'); q != std::string_view::npos) {
        if (!Chars::valid(rest.substr(q + 1), ":@/?")) return std::nullopt;
        u.m_hasQuery = true;
        rest = rest.substr(0, q);
    }
    if (rest.substr(0, 2) == "//") {
        rest = rest.substr(2);
        const auto slash = rest.find('/');
        std::string_view authority = rest.substr(0, slash);
        rest = slash == std::string_view::npos ? std::string_view() : rest.substr(slash);
        if (const auto at = authority.rfind('@'); at != std::string_view::npos) {
            if (!Chars::valid(authority.substr(0, at), ":")) return std::nullopt;
            u.m_userInfo = std::string(authority.substr(0, at));
            if (u.m_userInfo.empty()) u.m_userInfo = "@";   // "https://@host" still names (empty) credentials
            authority = authority.substr(at + 1);
        }
        std::string_view host = authority;
        if (!authority.empty() && authority.front() == '[') {
            const auto close = authority.find(']');
            if (close == std::string_view::npos) return std::nullopt;
            for (char c : authority.substr(1, close - 1))
                if (!Chars::hex(c) && c != ':' && c != '.') return std::nullopt;
            host = authority.substr(0, close + 1);
            authority = authority.substr(close + 1);
            if (!authority.empty() && authority.front() != ':') return std::nullopt;
        } else {
            const auto pc = authority.find(':');
            host = authority.substr(0, pc);
            authority = pc == std::string_view::npos ? std::string_view() : authority.substr(pc);
            if (!Chars::valid(host, "") || host.find('%') != std::string_view::npos) return std::nullopt;
        }
        if (!authority.empty()) {   // ":port"
            const std::string_view p = authority.substr(1);
            if (p.empty() || p.size() > 5) return std::nullopt;
            int port = 0;
            for (char c : p) {
                if (!Chars::digit(c)) return std::nullopt;
                port = port * 10 + (c - '0');
            }
            if (port > 65535) return std::nullopt;
            u.m_port = port;
        }
        u.m_host = Chars::lower(host);
    }
    if (!Chars::valid(rest, ":@/")) return std::nullopt;
    u.m_path = std::string(rest);
    return u;
}

} // namespace updraft::base
