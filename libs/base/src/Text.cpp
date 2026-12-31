#include "updraft/base/Text.h"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <iterator>

namespace updraft::base
{

std::string Text::shellQuote(std::string_view s)
{
    std::string text = "'";

    for (const char c : s)
    {
        if (c == '\'')
        {
            text += "'\\''";
        }
        else
        {
            text += c;
        }
    }

    text += '\'';
    return text;
}

std::string Text::formatted(const char* fmt, double v, const char* unit)
{
    char buf[64];

    std::snprintf(buf, sizeof buf, fmt, v, unit);
    return buf;
}

std::string Text::bytesIec(double bytes)
{
    static const char* const units[] = { "B", "KiB", "MiB", "GiB", "TiB" };
    int i = 0;

    while (bytes >= 1024 && i < 4)
    {
        bytes /= 1024;
        ++i;
    }

    if (i == 0)
    {
        return std::to_string(static_cast<std::int64_t>(bytes)) + " B";
    }

    return formatted(bytes < 10 ? "%.2f %s" : "%.1f %s", bytes, units[i]);
}

std::string Text::bytesSi(std::int64_t bytes)
{
    const double b = static_cast<double>(bytes);

    if (bytes >= 1'000'000'000)
    {
        return formatted("%.1f %s", b / 1e9, "GB");
    }

    if (bytes >= 1'000'000)
    {
        return formatted("%.0f %s", b / 1e6, "MB");
    }

    return formatted("%.0f %s", b / 1e3, "KB");
}

std::size_t Text::utf16Length(std::string_view utf8)
{
    std::size_t n = 0;

    for (unsigned char c : utf8)
    {
        if ((c & 0xC0) == 0x80)
        {
            continue; // continuation byte
        }

        n += c >= 0xF0 ? 2 : 1; // 4-byte sequences are surrogate pairs
    }

    return n;
}

std::string Text::leftUtf16(std::string_view s, std::size_t n)
{
    std::size_t units = 0;
    std::size_t i = 0;

    while (i < s.size())
    {
        std::size_t len = 1;

        while (i + len < s.size() && (static_cast<unsigned char>(s[i + len]) & 0xC0) == 0x80)
        {
            ++len;
        }

        const std::size_t u = static_cast<unsigned char>(s[i]) >= 0xF0 ? 2 : 1;

        if (units + u > n)
        {
            break;
        }

        units += u;
        i += len;
    }

    return std::string(s.substr(0, i));
}

std::string Text::rightUtf16(std::string_view s, std::size_t n)
{
    std::size_t units = 0;
    std::size_t i = s.size();

    while (i > 0)
    {
        std::size_t start = i - 1;

        while (start > 0 && (static_cast<unsigned char>(s[start]) & 0xC0) == 0x80)
        {
            --start;
        }

        const std::size_t u = static_cast<unsigned char>(s[start]) >= 0xF0 ? 2 : 1;

        if (units + u > n)
        {
            break;
        }

        units += u;
        i = start;
    }

    return std::string(s.substr(i));
}

std::string Text::sanitizeUtf8(std::string_view s)
{
    return fromUtf16(toUtf16(s));
}

std::string Text::readUtf8(std::string_view s)
{
    std::string clean = sanitizeUtf8(s);

    if (clean.starts_with("\xEF\xBB\xBF"))
    {
        clean.erase(0, 3);
    }

    return clean;
}

std::string Text::lower(std::string_view ascii)
{
    std::string text(ascii);

    for (char& c : text)
    {
        if (c >= 'A' && c <= 'Z')
        {
            c = char(c - 'A' + 'a');
        }
    }

    return text;
}

bool Text::isPlainSmall(std::string_view s, std::size_t most, std::string_view marks)
{
    const auto fits = [marks](char c)
    {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || marks.find(c) != std::string_view::npos;
    };

    return !s.empty() && s.size() <= most && std::all_of(s.begin(), s.end(), fits);
}

bool Text::isPlain(std::string_view s, std::size_t most, std::string_view marks)
{
    return isPlainSmall(lower(s), most, marks);
}

std::string Text::escaped(std::string_view s)
{
    std::string out;

    for (const char c : s)
    {
        switch (c)
        {
        case '&':
            out += "&amp;";
            break;
        case '<':
            out += "&lt;";
            break;
        case '>':
            out += "&gt;";
            break;
        case '"':
            out += "&quot;";
            break;
        case '\'':
            out += "&#39;";
            break;
        default:
            out += c;
        }
    }

    return out;
}

std::string Text::windowsArgument(std::string_view s, std::string_view also)
{
    const bool plain =
        s.find_first_of(" \t\n\v\"") == std::string_view::npos && s.find_first_of(also) == std::string_view::npos;
    if (!s.empty() && plain)
    {
        return std::string(s);
    }

    std::string out = "\"";
    std::size_t slashes = 0;

    for (const char c : s)
    {
        if (c == '\\')
        {
            ++slashes;
            continue;
        }

        out.append(c == '"' ? slashes * 2 + 1 : slashes, '\\');
        slashes = 0;
        out += c;
    }

    out.append(slashes * 2, '\\'); // before the closing quote, backslashes must be doubled
    return out + '"';
}

std::string Text::join(const std::vector<std::string>& parts, std::string_view sep)
{
    std::string text;

    for (std::size_t i = 0; i < parts.size(); ++i)
    {
        if (i)
        {
            text += sep;
        }

        text += parts[i];
    }

    return text;
}

std::string Text::trimmed(std::string_view s)
{
    const auto space = [](char c)
    {
        return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f';
    };

    while (!s.empty() && space(s.front()))
    {
        s.remove_prefix(1);
    }

    while (!s.empty() && space(s.back()))
    {
        s.remove_suffix(1);
    }

    return std::string(s);
}

std::vector<std::string> Text::split(std::string_view s, char sep)
{
    std::vector<std::string> out;

    std::size_t start = 0;
    for (std::size_t i = 0; i <= s.size(); ++i)
    {
        if (i == s.size() || s[i] == sep)
        {
            out.emplace_back(s.substr(start, i - start));
            start = i + 1;
        }
    }

    return out;
}

std::vector<std::string> Text::words(std::string_view s)
{
    std::vector<std::string> out;

    for (std::string& word : split(replaceAll(s, "\t", " "), ' '))
    {
        if (!word.empty())
        {
            out.push_back(std::move(word));
        }
    }

    return out;
}

std::optional<std::int64_t> Text::numberBetween(std::string_view s, std::string_view before, std::string_view after)
{
    const std::size_t found = s.find(before);

    if (found == std::string_view::npos)
    {
        return std::nullopt;
    }

    const std::string_view rest = s.substr(found + before.size());
    const std::size_t end = rest.find(after);
    std::int64_t n = 0;

    if (end == std::string_view::npos || !toInt64(rest.substr(0, end), &n) || n < 0)
    {
        return std::nullopt;
    }

    return n;
}

std::string Text::replaceAll(std::string_view s, std::string_view from, std::string_view to)
{
    if (from.empty())
    {
        return std::string(s);
    }

    std::string out;
    std::size_t pos = 0;

    for (std::size_t hit; (hit = s.find(from, pos)) != std::string_view::npos; pos = hit + from.size())
    {
        out.append(s.substr(pos, hit - pos)).append(to);
    }

    return out.append(s.substr(pos));
}

// One code point from `s` at `i` (advanced past it), or U+FFFD for a malformed sequence (one byte consumed).
char32_t Text::decodeUtf8(std::string_view s, std::size_t& i)
{
    const auto one = [&](std::size_t k)
    {
        return static_cast<unsigned char>(s[k]);
    };

    const unsigned char c = one(i);
    const int n = c < 0x80 ? 0 : (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : -1;

    if (n == 0)
    {
        ++i;
        return c;
    }

    if (n < 0 || i + n >= s.size())
    {
        ++i;
        return 0xFFFD;
    }

    char32_t cp = c & (0x3F >> n);

    for (int k = 1; k <= n; ++k)
    {
        if ((one(i + k) & 0xC0) != 0x80)
        {
            ++i;
            return 0xFFFD;
        }

        cp = (cp << 6) | (one(i + k) & 0x3F);
    }

    static const char32_t kMin[] = { 0, 0x80, 0x800, 0x10000 };
    if (cp < kMin[n] || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
    {
        ++i;
        return 0xFFFD;
    }

    i += n + 1;
    return cp;
}

void Text::appendUtf8(std::string& out, char32_t cp)
{
    if (cp < 0x80)
    {
        out += char(cp);
        return;
    }

    if (cp < 0x800)
    {
        out += char(0xC0 | (cp >> 6));
        out += char(0x80 | (cp & 0x3F));
        return;
    }

    if (cp < 0x10000)
    {
        out += char(0xE0 | (cp >> 12));
        out += char(0x80 | ((cp >> 6) & 0x3F));
        out += char(0x80 | (cp & 0x3F));
        return;
    }

    out += char(0xF0 | (cp >> 18));
    out += char(0x80 | ((cp >> 12) & 0x3F));
    out += char(0x80 | ((cp >> 6) & 0x3F));
    out += char(0x80 | (cp & 0x3F));
}

std::u16string Text::toUtf16(std::string_view utf8)
{
    std::u16string out;

    out.reserve(utf8.size());

    for (std::size_t i = 0; i < utf8.size();)
    {
        const char32_t cp = decodeUtf8(utf8, i);

        if (cp < 0x10000)
        {
            out += char16_t(cp);
            continue;
        }

        out += char16_t(0xD800 + ((cp - 0x10000) >> 10));
        out += char16_t(0xDC00 + ((cp - 0x10000) & 0x3FF));
    }

    return out;
}

std::string Text::fromUtf16(std::u16string_view s)
{
    std::string out;

    out.reserve(s.size());

    for (std::size_t i = 0; i < s.size(); ++i)
    {
        const char16_t u = s[i];
        const bool high = u >= 0xD800 && u <= 0xDBFF;
        const bool low = u >= 0xDC00 && u <= 0xDFFF;
        if (high && i + 1 < s.size() && s[i + 1] >= 0xDC00 && s[i + 1] <= 0xDFFF)
        {
            appendUtf8(out, 0x10000 + ((char32_t(u) - 0xD800) << 10) + (s[i + 1] - 0xDC00));
            ++i;
        }
        else
        {
            appendUtf8(out, high || low ? 0xFFFD : u);
        }
    }

    return out;
}

bool Text::isUnicodeSpace(char32_t c)
{
    return (c >= 0x09 && c <= 0x0D) || c == 0x20 || c == 0x85 || c == 0xA0 || c == 0x1680 ||
           (c >= 0x2000 && c <= 0x200A) || c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F || c == 0x3000;
}

std::string Text::trimmedUnicode(std::string_view s)
{
    size_t begin = 0;
    size_t end = s.size();

    while (begin < end)
    {
        size_t next = begin;

        if (!isUnicodeSpace(decodeUtf8(s, next)))
        {
            break;
        }

        begin = next;
    }

    while (end > begin)
    {
        size_t start = end - 1;

        while (start > begin && (static_cast<unsigned char>(s[start]) & 0xC0) == 0x80)
        {
            --start;
        }

        size_t next = start;
        if (!isUnicodeSpace(decodeUtf8(s, next)) || next != end)
        {
            break;
        }

        end = start;
    }

    return std::string(s.substr(begin, end - begin));
}

bool Text::fixedDigits(std::string_view s, std::size_t at, std::size_t n, int* out)
{
    if (at + n > s.size())
    {
        return false;
    }

    int v = 0;

    for (std::size_t i = at; i < at + n; ++i)
    {
        if (s[i] < '0' || s[i] > '9')
        {
            return false;
        }

        v = v * 10 + (s[i] - '0');
    }

    *out = v;

    return true;
}

bool Text::toInt64(std::string_view s, std::int64_t* out, int base)
{
    const std::string text = trimmed(s);
    const char* begin = text.data();
    const char* end = text.data() + text.size();

    if (begin != end && *begin == '+')
    {
        ++begin;
    }

    if (begin == end || ((*begin < '0' || *begin > '9') && *begin != '-'))
    {
        return false;
    }

    if (*begin == '-' && text.data() != begin)
    {
        return false; // "+-1"
    }

    std::int64_t v = 0;

    const auto [ptr, ec] = std::from_chars(begin, end, v, base);
    if (ec != std::errc() || ptr != end)
    {
        return false;
    }

    *out = v;

    return true;
}

bool Text::toUInt64(std::string_view s, std::uint64_t* out)
{
    const std::string text = trimmed(s);
    const char* begin = text.data();
    const char* end = text.data() + text.size();

    if (begin != end && *begin == '+')
    {
        ++begin;
    }

    if (begin == end || *begin < '0' || *begin > '9')
    {
        return false;
    }

    std::uint64_t v = 0;

    const auto [ptr, ec] = std::from_chars(begin, end, v);
    if (ec != std::errc() || ptr != end)
    {
        return false;
    }

    *out = v;

    return true;
}

std::string Text::qtArg(std::string_view s, std::string_view a)
{
    const auto digit = [](char ch)
    {
        return ch >= '0' && ch <= '9';
    };

    struct Escape
    {
        std::size_t at;
        std::size_t len;
        int n;
    };

    std::vector<Escape> found;
    int lowest = 100;

    for (std::size_t i = 0; i < s.size(); ++i)
    {
        if (s[i] != '%')
        {
            continue;
        }

        std::size_t j = i + 1;

        if (j < s.size() && s[j] == 'L')
        {
            ++j;
        }

        if (j >= s.size() || !digit(s[j]))
        {
            continue;
        }

        int n = s[j++] - '0';

        if (j < s.size() && digit(s[j]))
        {
            n = n * 10 + (s[j++] - '0');
        }

        found.push_back({ i, j - i, n });
        lowest = std::min(lowest, n);
        i = j - 1;
    }

    std::string out;
    std::size_t from = 0;

    for (const Escape& e : found)
    {
        if (e.n != lowest)
        {
            continue;
        }

        out.append(s.substr(from, e.at - from)).append(a);
        from = e.at + e.len;
    }

    return out.append(s.substr(from));
}

#ifdef _WIN32
std::string Text::fromWide(const wchar_t* w)
{
    static_assert(sizeof(wchar_t) == sizeof(char16_t));
    return w ? fromUtf16(std::u16string_view(reinterpret_cast<const char16_t*>(w))) : std::string();
}
#endif

std::vector<std::string> Text::splitCommand(std::string_view command)
{
    // UTF-16 units, as QText::splitCommand saw them: a word ends at any Unicode space (U+00A0, U+3000, ...)
    std::vector<std::string> args;
    std::u16string word;
    int quoteCount = 0;
    bool inQuote = false;
    bool quoted = false;

    const auto flush = [&]
    {
        // unlike Qt, "" is an empty word: dropping it would give the next word its place
        if (!word.empty() || quoted)
        {
            args.push_back(fromUtf16(word));
        }

        word.clear();
        quoted = false;
    };

    for (const char16_t c : toUtf16(command))
    {
        const bool isQuote = c == u'"';

        if (isQuote && ++quoteCount < 3)
        {
            continue;
        }

        if (isQuote)
        {
            // the third consecutive quote is a literal one
            quoteCount = 0;
            word += c;
            continue;
        }

        if (quoteCount == 1)
        {
            inQuote = !inQuote;
        }

        quoted = quoted || quoteCount == 2;
        quoteCount = 0;

        const bool blank = (c < 0xD800 || c > 0xDFFF) && isUnicodeSpace(c);
        if (!inQuote && blank)
        {
            flush();
        }
        else
        {
            word += c;
        }
    }

    quoted = quoted || quoteCount == 2;
    flush();
    return args;
}

} // namespace updraft::base
