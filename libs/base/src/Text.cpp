#include "updraft/base/Text.h"

#include <charconv>

#include <utf8proc.h>

#include <cstdio>

namespace updraft::base {

std::string Text::shellQuote(std::string_view s)
{
    std::string q = "'";
    for (const char c : s) {
        if (c == '\'') q += "'\\''";
        else q += c;
    }
    q += '\'';
    return q;
}

static std::string formatted(const char *fmt, double v, const char *unit)
{
    char buf[64];
    std::snprintf(buf, sizeof buf, fmt, v, unit);
    return buf;
}

std::string Text::bytesIec(double bytes)
{
    static const char *const units[] = {"B", "KiB", "MiB", "GiB", "TiB"};
    int i = 0;
    while (bytes >= 1024 && i < 4) { bytes /= 1024; ++i; }
    if (i == 0) return std::to_string(static_cast<std::int64_t>(bytes)) + " B";
    return formatted(bytes < 10 ? "%.2f %s" : "%.1f %s", bytes, units[i]);
}

std::string Text::bytesSi(std::int64_t bytes)
{
    const double b = static_cast<double>(bytes);
    if (bytes >= 1'000'000'000) return formatted("%.1f %s", b / 1e9, "GB");
    if (bytes >= 1'000'000) return formatted("%.0f %s", b / 1e6, "MB");
    return formatted("%.0f %s", b / 1e3, "KB");
}

std::size_t Text::utf16Length(std::string_view utf8)
{
    std::size_t n = 0;
    for (unsigned char c : utf8) {
        if ((c & 0xC0) == 0x80) continue;   // continuation byte
        n += c >= 0xF0 ? 2 : 1;             // 4-byte sequences are surrogate pairs
    }
    return n;
}

std::string Text::lowerUnicode(std::string_view utf8)
{
    std::u16string out;
    const std::u16string in = toUtf16(utf8);
    out.reserve(in.size());
    for (std::size_t i = 0; i < in.size(); ++i) {
        char32_t c = in[i];
        if (c >= 0xD800 && c <= 0xDBFF && i + 1 < in.size() && in[i + 1] >= 0xDC00 && in[i + 1] <= 0xDFFF)
            c = 0x10000 + ((c - 0xD800) << 10) + (in[++i] - 0xDC00);
        if (c == 0x130) {   // the one unconditional multi-character lower case (SpecialCasing.txt): i + combining dot
            out += u"i\u0307";
            continue;
        }
        const auto l = static_cast<char32_t>(utf8proc_tolower(static_cast<utf8proc_int32_t>(c)));
        if (l < 0x10000) out += static_cast<char16_t>(l);
        else out += {static_cast<char16_t>(0xD800 + ((l - 0x10000) >> 10)), static_cast<char16_t>(0xDC00 + ((l - 0x10000) & 0x3FF))};
    }
    return fromUtf16(out);
}

namespace {

// Simple case folding (CaseFolding.txt C+S) for comparison: the lower case of the upper case gathers every cased
// form of a letter (sigma, long s, the Kelvin sign); the dotted and dotless Turkish i have no simple folding, and three
// letters fold to another letter that has no case of its own (Unicode 14).
char32_t simpleFold(char32_t c)
{
    if (c == 0x130 || c == 0x131) return c;
    if (c == 0x1FD3) return 0x390;
    if (c == 0x1FE3) return 0x3B0;
    if (c == 0xFB05) return 0xFB06;
    return static_cast<char32_t>(utf8proc_tolower(utf8proc_toupper(static_cast<utf8proc_int32_t>(c))));
}

std::u32string codePoints(std::string_view utf8)
{
    const std::u16string in = Text::toUtf16(utf8);
    std::u32string out;
    out.reserve(in.size());
    for (std::size_t i = 0; i < in.size(); ++i) {
        char32_t c = in[i];
        if (c >= 0xD800 && c <= 0xDBFF && i + 1 < in.size() && in[i + 1] >= 0xDC00 && in[i + 1] <= 0xDFFF)
            c = 0x10000 + ((c - 0xD800) << 10) + (in[++i] - 0xDC00);
        out += c;
    }
    return out;
}

} // namespace

bool Text::equalsIgnoreCase(std::string_view a, std::string_view b)
{
    if (a == b) return true;
    const std::u32string x = codePoints(a), y = codePoints(b);
    if (x.size() != y.size()) return false;
    for (std::size_t i = 0; i < x.size(); ++i)
        if (x[i] != y[i] && simpleFold(x[i]) != simpleFold(y[i])) return false;
    return true;
}

std::string Text::lower(std::string_view ascii)
{
    std::string r(ascii);
    for (char &c : r)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return r;
}

std::string Text::join(const std::vector<std::string> &parts, std::string_view sep)
{
    std::string r;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i) r += sep;
        r += parts[i];
    }
    return r;
}

std::string Text::trimmed(std::string_view s)
{
    const auto space = [](char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f'; };
    while (!s.empty() && space(s.front())) s.remove_prefix(1);
    while (!s.empty() && space(s.back())) s.remove_suffix(1);
    return std::string(s);
}

std::vector<std::string> Text::split(std::string_view s, char sep)
{
    std::vector<std::string> out;
    std::size_t start = 0;
    for (std::size_t i = 0; i <= s.size(); ++i)
        if (i == s.size() || s[i] == sep) { out.emplace_back(s.substr(start, i - start)); start = i + 1; }
    return out;
}

std::string Text::replaceAll(std::string_view s, std::string_view from, std::string_view to)
{
    if (from.empty()) return std::string(s);
    std::string out;
    std::size_t pos = 0;
    for (std::size_t hit; (hit = s.find(from, pos)) != std::string_view::npos; pos = hit + from.size()) out.append(s.substr(pos, hit - pos)).append(to);
    return out.append(s.substr(pos));
}

namespace {
// One code point from `s` at `i` (advanced past it), or U+FFFD for a malformed sequence (one byte consumed).
char32_t decodeUtf8(std::string_view s, std::size_t &i)
{
    const auto b = [&](std::size_t k) { return static_cast<unsigned char>(s[k]); };
    const unsigned char c = b(i);
    const int n = c < 0x80 ? 0 : (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : -1;
    if (n == 0) { ++i; return c; }
    if (n < 0 || i + n >= s.size()) { ++i; return 0xFFFD; }
    char32_t cp = c & (0x3F >> n);
    for (int k = 1; k <= n; ++k) {
        if ((b(i + k) & 0xC0) != 0x80) { ++i; return 0xFFFD; }
        cp = (cp << 6) | (b(i + k) & 0x3F);
    }
    static const char32_t kMin[] = {0, 0x80, 0x800, 0x10000};
    if (cp < kMin[n] || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) { ++i; return 0xFFFD; }
    i += n + 1;
    return cp;
}

void appendUtf8(std::string &out, char32_t cp)
{
    if (cp < 0x80) { out += char(cp); return; }
    if (cp < 0x800) { out += char(0xC0 | (cp >> 6)); out += char(0x80 | (cp & 0x3F)); return; }
    if (cp < 0x10000) { out += char(0xE0 | (cp >> 12)); out += char(0x80 | ((cp >> 6) & 0x3F)); out += char(0x80 | (cp & 0x3F)); return; }
    out += char(0xF0 | (cp >> 18)); out += char(0x80 | ((cp >> 12) & 0x3F)); out += char(0x80 | ((cp >> 6) & 0x3F)); out += char(0x80 | (cp & 0x3F));
}
} // namespace

std::u16string Text::toUtf16(std::string_view utf8)
{
    std::u16string out;
    out.reserve(utf8.size());
    for (std::size_t i = 0; i < utf8.size();) {
        const char32_t cp = decodeUtf8(utf8, i);
        if (cp < 0x10000) { out += char16_t(cp); continue; }
        out += char16_t(0xD800 + ((cp - 0x10000) >> 10));
        out += char16_t(0xDC00 + ((cp - 0x10000) & 0x3FF));
    }
    return out;
}

std::string Text::fromUtf16(std::u16string_view s)
{
    std::string out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size(); ++i) {
        const char16_t u = s[i];
        const bool high = u >= 0xD800 && u <= 0xDBFF, low = u >= 0xDC00 && u <= 0xDFFF;
        if (high && i + 1 < s.size() && s[i + 1] >= 0xDC00 && s[i + 1] <= 0xDFFF) {
            appendUtf8(out, 0x10000 + ((char32_t(u) - 0xD800) << 10) + (s[i + 1] - 0xDC00));
            ++i;
        } else appendUtf8(out, high || low ? 0xFFFD : u);
    }
    return out;
}

bool Text::isUnicodeSpace(char32_t c)
{
    return (c >= 0x09 && c <= 0x0D) || c == 0x20 || c == 0x85 || c == 0xA0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200A)
        || c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F || c == 0x3000;
}

std::string Text::trimmedUnicode(std::string_view s)
{
    size_t begin = 0, end = s.size();
    while (begin < end) {
        size_t next = begin;
        if (!isUnicodeSpace(decodeUtf8(s, next))) break;
        begin = next;
    }
    while (end > begin) {
        size_t start = end - 1;
        while (start > begin && (static_cast<unsigned char>(s[start]) & 0xC0) == 0x80) --start;
        size_t next = start;
        if (!isUnicodeSpace(decodeUtf8(s, next)) || next != end) break;
        end = start;
    }
    return std::string(s.substr(begin, end - begin));
}

bool Text::fixedDigits(std::string_view s, std::size_t at, std::size_t n, int *out)
{
    if (at + n > s.size()) return false;
    int v = 0;
    for (std::size_t i = at; i < at + n; ++i) {
        if (s[i] < '0' || s[i] > '9') return false;
        v = v * 10 + (s[i] - '0');
    }
    *out = v;
    return true;
}

bool Text::toInt64(std::string_view s, std::int64_t *out)
{
    const std::string t = trimmed(s);
    const char *begin = t.data(), *end = t.data() + t.size();
    if (begin != end && *begin == '+') ++begin;
    if (begin == end || ((*begin < '0' || *begin > '9') && *begin != '-')) return false;
    if (*begin == '-' && t.data() != begin) return false;   // "+-1"
    std::int64_t v = 0;
    const auto [ptr, ec] = std::from_chars(begin, end, v);
    if (ec != std::errc() || ptr != end) return false;
    *out = v;
    return true;
}

} // namespace updraft::base
