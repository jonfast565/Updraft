#pragma once
// String operations the suites use whose standard spelling would change behaviour: out-of-range positions give an
// empty string instead of throwing, a failed number parse gives 0, and doubles print as QString::number does.
#include "updraft/base/Text.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>

namespace updraft::test {

class TextOps {
public:
    // The n bytes from pos (to the end when n < 0); empty when pos is past the end.
    static std::string mid(std::string_view s, std::int64_t pos, std::int64_t n = -1)
    {
        if (pos < 0 || std::size_t(pos) >= s.size()) return {};
        return std::string(s.substr(std::size_t(pos), n < 0 ? std::string_view::npos : std::size_t(n)));
    }

    // The integer s spells (surrounding ASCII spaces allowed), or 0; *ok says which.
    static std::int64_t toInt(std::string_view s, bool *ok = nullptr, int base = 10)
    {
        std::int64_t v = 0;
        const bool good = base::Text::toInt64(base::Text::trimmed(s), &v, base);
        if (ok) *ok = good;
        return good ? v : 0;
    }

    // An unsigned integer, or 0.
    static std::uint64_t toUInt(std::string_view s, bool *ok = nullptr, int base = 10)
    {
        std::uint64_t v = 0;
        const bool good = base == 10 && base::Text::toUInt64(base::Text::trimmed(s), &v);
        if (ok) *ok = good;
        return good ? v : 0;
    }
    static double toDouble(std::string_view s, bool *ok = nullptr)
    {
        const std::string t = base::Text::trimmed(s);
        char *end = nullptr;
        const double v = t.empty() ? 0 : std::strtod(t.c_str(), &end);
        const bool good = !t.empty() && end && *end == '\0';
        if (ok) *ok = good;
        return good ? v : 0;
    }
    static std::string right(std::string_view s, std::int64_t n)
    {
        return n >= std::int64_t(s.size()) ? std::string(s) : std::string(s.substr(s.size() - std::size_t(n < 0 ? 0 : n)));
    }
    static std::string repeated(std::string_view s, std::int64_t n)
    {
        std::string out;
        for (std::int64_t i = 0; i < n; ++i) out += s;
        return out;
    }
    // Whitespace runs as one space, none at the ends (ASCII whitespace).
    static std::string simplified(std::string_view s)
    {
        std::string out;
        bool space = false;
        for (const char c : s) {
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f') { space = !out.empty(); continue; }
            if (space) out.push_back(' ');
            space = false;
            out.push_back(c);
        }
        return out;
    }
    // UTF-8 from code points.
    static std::string fromUcs4(const char32_t *cps, std::int64_t n)
    {
        std::u32string u(cps, std::size_t(n));
        std::string out;
        for (const char32_t c : u) {
            if (c < 0x80) out.push_back(char(c));
            else if (c < 0x800) { out.push_back(char(0xC0 | (c >> 6))); out.push_back(char(0x80 | (c & 0x3F))); }
            else if (c < 0x10000) { out.push_back(char(0xE0 | (c >> 12))); out.push_back(char(0x80 | ((c >> 6) & 0x3F))); out.push_back(char(0x80 | (c & 0x3F))); }
            else { out.push_back(char(0xF0 | (c >> 18))); out.push_back(char(0x80 | ((c >> 12) & 0x3F))); out.push_back(char(0x80 | ((c >> 6) & 0x3F))); out.push_back(char(0x80 | (c & 0x3F))); }
        }
        return out;
    }
    static std::string fromUcs4(const unsigned *cps, std::int64_t n) { return fromUcs4(reinterpret_cast<const char32_t *>(cps), n); }

    // %g with six significant digits.
    static std::string number(double v)
    {
        char buf[64];
        std::snprintf(buf, sizeof buf, "%g", v);
        return buf;
    }
};

} // namespace updraft::test
