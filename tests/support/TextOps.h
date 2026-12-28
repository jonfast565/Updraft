// +--------------------------------------------------------------------------------------------------+
// | File:        TextOps.h                                                                           |
// | Description: String operations that stay lenient as Qt's are: empty when out of range, 0 for a   |
// |              bad number.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// String operations the suites use whose standard spelling would change behaviour: out-of-range positions give an
// empty string instead of throwing, a failed number parse gives 0, and doubles print as QString::number does.
#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::test
{

class TextOps
{
public:
    // The n bytes from pos (to the end when n < 0); empty when pos is past the end.
    static std::string mid(std::string_view s, std::int64_t pos, std::int64_t n = -1)
    {
        if (pos < 0 || std::size_t(pos) >= s.size())
        {
            return {};
        }

        return std::string(s.substr(std::size_t(pos), n < 0 ? std::string_view::npos : std::size_t(n)));
    }

    // QString::mid on UTF-8 text: pos and n count UTF-16 units, as positions the editor uses do (rule diagnostics).
    static std::string mid16(std::string_view utf8, std::int64_t pos, std::int64_t n = -1)
    {
        const std::u16string wide = base::Text::toUtf16(utf8);

        if (pos < 0 || std::size_t(pos) >= wide.size())
        {
            return {};
        }

        return base::Text::fromUtf16(
            std::u16string_view(wide).substr(std::size_t(pos), n < 0 ? std::u16string_view::npos : std::size_t(n)));
    }

    // The integer s spells (surrounding ASCII spaces allowed), or 0; *ok says which. Like QByteArray::toInt, the text
    // ends at a NUL (tar header fields are NUL-terminated).
    static std::int64_t toInt(std::string_view s, bool* ok = nullptr, int base = 10)
    {
        s = s.substr(0, s.find('\0'));

        std::int64_t v = 0;
        const bool good = base::Text::toInt64(base::Text::trimmed(s), &v, base);

        if (ok)
        {
            *ok = good;
        }

        return good ? v : 0;
    }

    // QByteArray's base64: standard alphabet with padding; decoding skips what is not base64 and stops at '='.
    static std::string toBase64(std::string_view raw) { return base::Crypto::toBase64(raw); }

    static std::string fromBase64(std::string_view text)
    {
        static const std::string_view alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        std::string out;

        unsigned buf = 0;
        int bits = 0;
        for (const char c : text)
        {
            if (c == '=')
            {
                break;
            }

            const auto at = alphabet.find(c);

            if (at == std::string_view::npos)
            {
                continue;
            }

            buf = (buf << 6) | unsigned(at);
            bits += 6;

            if (bits >= 8)
            {
                bits -= 8;
                out.push_back(char((buf >> bits) & 0xFF));
            }
        }

        return out;
    }

    // An unsigned integer in `base`, or 0; like toInt, the text ends at a NUL (cpio and tar fields).
    static std::uint64_t toUInt(std::string_view s, bool* ok = nullptr, int base = 10)
    {
        const std::string trimmed = base::Text::trimmed(s.substr(0, s.find('\0')));
        std::uint64_t v = 0;
        const auto [end, ec] = std::from_chars(trimmed.data(), trimmed.data() + trimmed.size(), v, base);
        const bool good =
            !trimmed.empty() && trimmed[0] != '-' && ec == std::errc() && end == trimmed.data() + trimmed.size();

        if (ok)
        {
            *ok = good;
        }

        return good ? v : 0;
    }

    static double toDouble(std::string_view s, bool* ok = nullptr)
    {
        const std::string trimmed = base::Text::trimmed(s);
        char* end = nullptr;
        const double v = trimmed.empty() ? 0 : std::strtod(trimmed.c_str(), &end);
        const bool good = !trimmed.empty() && end && *end == '\0';

        if (ok)
        {
            *ok = good;
        }

        return good ? v : 0;
    }

    static std::string right(std::string_view s, std::int64_t n)
    {
        return n >= std::int64_t(s.size()) ? std::string(s)
                                           : std::string(s.substr(s.size() - std::size_t(n < 0 ? 0 : n)));
    }

    static std::string repeated(std::string_view s, std::int64_t n)
    {
        std::string out;

        for (std::int64_t i = 0; i < n; ++i)
        {
            out += s;
        }

        return out;
    }

    // Whitespace runs as one space, none at the ends (ASCII whitespace).
    static std::string simplified(std::string_view s)
    {
        std::string out;

        bool space = false;
        for (const char c : s)
        {
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f')
            {
                space = !out.empty();
                continue;
            }

            if (space)
            {
                out.push_back(' ');
            }

            space = false;
            out.push_back(c);
        }

        return out;
    }

    // UTF-8 from code points.
    static std::string fromUcs4(const char32_t* cps, std::int64_t n)
    {
        std::u32string text(cps, std::size_t(n));
        std::string out;

        for (const char32_t c : text)
        {
            if (c < 0x80)
            {
                out.push_back(char(c));
            }
            else if (c < 0x800)
            {
                out.push_back(char(0xC0 | (c >> 6)));
                out.push_back(char(0x80 | (c & 0x3F)));
            }
            else if (c < 0x10000)
            {
                out.push_back(char(0xE0 | (c >> 12)));
                out.push_back(char(0x80 | ((c >> 6) & 0x3F)));
                out.push_back(char(0x80 | (c & 0x3F)));
            }
            else
            {
                out.push_back(char(0xF0 | (c >> 18)));
                out.push_back(char(0x80 | ((c >> 12) & 0x3F)));
                out.push_back(char(0x80 | ((c >> 6) & 0x3F)));
                out.push_back(char(0x80 | (c & 0x3F)));
            }
        }

        return out;
    }

    static std::string fromUcs4(const unsigned* cps, std::int64_t n)
    {
        return fromUcs4(reinterpret_cast<const char32_t*>(cps), n);
    }

    // %g with six significant digits.
    static std::string number(double v)
    {
        char buf[64];

        std::snprintf(buf, sizeof buf, "%g", v);
        return buf;
    }

    // QString::section: the fields from start to end (negative: counted from the last), joined by sep.
    static std::string section(std::string_view s, std::string_view sep, int start, int end = -1)
    {
        std::vector<std::string_view> list;

        for (std::size_t at = 0;;)
        {
            const auto next = sep.empty() ? std::string_view::npos : s.find(sep, at);

            list.push_back(s.substr(at, next == std::string_view::npos ? std::string_view::npos : next - at));

            if (next == std::string_view::npos)
            {
                break;
            }

            at = next + sep.size();
        }

        const int n = int(list.size());

        if (start < 0)
        {
            start += n;
        }

        if (end < 0)
        {
            end += n;
        }

        if (start < 0)
        {
            start = 0;
        }

        if (start >= n || end < start)
        {
            return {};
        }

        std::string out;

        for (int i = start; i <= std::min(end, n - 1); ++i)
        {
            out += (i > start ? std::string(sep) : std::string()) + std::string(list[std::size_t(i)]);
        }

        return out;
    }

    static std::string section(std::string_view s, char sep, int start, int end = -1)
    {
        return section(s, std::string_view(&sep, 1), start, end);
    }

    // QByteArray::count: occurrences of a byte, or of a string counting overlaps.
    static std::int64_t count(std::string_view s, char c) { return std::ranges::count(s, c); }

    static std::int64_t count(std::string_view s, std::string_view part)
    {
        if (part.empty())
        {
            return std::int64_t(s.size()) + 1;
        }

        std::int64_t n = 0;

        for (auto at = s.find(part); at != std::string_view::npos; at = s.find(part, at + 1))
        {
            ++n;
        }

        return n;
    }

    // QString::contains(part, Qt::CaseInsensitive), for the ASCII text the suites look for
    static bool containsIgnoreCase(std::string_view s, std::string_view part)
    {
        return base::Text::lower(s).find(base::Text::lower(part)) != std::string::npos;
    }

    // QString::arg(a1, a2, ...): in one pass the lowest-numbered marker (%1, %L2, ... %99) gets a1, the next lowest a2,
    // and so on; unlike chained arg() calls, text put in is never searched for markers again.
    static std::string args(std::string_view s, std::initializer_list<std::string_view> values)
    {
        struct Marker
        {
            std::size_t at;
            std::size_t len;
            int n;
        };

        std::vector<Marker> found;

        for (std::size_t i = 0; i < s.size(); ++i)
        {
            std::size_t j = i + 1;

            if (s[i] != '%')
            {
                continue;
            }

            if (j < s.size() && s[j] == 'L')
            {
                ++j;
            }

            if (j >= s.size() || s[j] < '0' || s[j] > '9')
            {
                continue;
            }

            int n = s[j++] - '0';

            if (j < s.size() && s[j] >= '0' && s[j] <= '9')
            {
                n = n * 10 + (s[j++] - '0');
            }

            found.push_back({ i, j - i, n });
            i = j - 1;
        }

        std::vector<int> order;

        for (const Marker& m : found)
        {
            order.push_back(m.n);
        }

        std::ranges::sort(order);
        order.erase(std::unique(order.begin(), order.end()), order.end());

        std::string out;
        std::size_t from = 0;

        for (const Marker& m : found)
        {
            const auto rank = std::size_t(std::ranges::lower_bound(order, m.n) - order.begin());

            if (rank >= values.size())
            {
                continue;
            }

            out.append(s.substr(from, m.at - from)).append(*(values.begin() + rank));
            from = m.at + m.len;
        }

        return out.append(s.substr(from));
    }

    // QString::arg(number, fieldWidth, base, fill): right-aligned in |fieldWidth| (left-aligned when negative).
    static std::string formatNumber(std::int64_t n, int width = 0, int base = 10, char fill = ' ')
    {
        static const char digits[] = "0123456789abcdefghijklmnopqrstuvwxyz";
        std::string out;

        std::uint64_t u = n < 0 ? std::uint64_t(0) - std::uint64_t(n) : std::uint64_t(n);
        do
        {
            out.insert(out.begin(), digits[u % std::uint64_t(base)]);
            u /= std::uint64_t(base);
        } while (u);

        if (n < 0)
        {
            out.insert(out.begin(), '-');
        }

        const std::size_t w = std::size_t(width < 0 ? -width : width);
        if (out.size() < w)
        {
            if (width < 0)
            {
                out.append(w - out.size(), fill);
            }
            else
            {
                out.insert(0, w - out.size(), fill);
            }
        }

        return out;
    }

    // QString::compare(other, Qt::CaseInsensitive), ASCII case folding.
    static int compareCi(std::string_view a, std::string_view b)
    {
        const auto low = [](char c)
        {
            return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c;
        };

        for (std::size_t i = 0; i < a.size() && i < b.size(); ++i)
        {
            if (low(a[i]) != low(b[i]))
            {
                return low(a[i]) < low(b[i]) ? -1 : 1;
            }
        }

        return a.size() == b.size() ? 0 : a.size() < b.size() ? -1 : 1;
    }

    // QByteArray::fromHex: pairs of hex digits, other characters skipped.
    static std::string fromHex(std::string_view hex)
    {
        std::string out;

        int high = -1;
        for (const char c : hex)
        {
            const int v = c >= '0' && c <= '9'   ? c - '0'
                          : c >= 'a' && c <= 'f' ? c - 'a' + 10
                          : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                                 : -1;

            if (v < 0)
            {
                continue;
            }

            if (high < 0)
            {
                high = v;
                continue;
            }

            out.push_back(char(high * 16 + v));
            high = -1;
        }

        return out;
    }
};

} // namespace updraft::test
