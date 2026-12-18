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

} // namespace updraft::base
