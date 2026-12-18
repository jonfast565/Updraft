#include "updraft/base/Text.h"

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

} // namespace updraft::base
