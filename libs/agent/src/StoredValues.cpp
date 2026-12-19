#include "updraft/agent/StoredValues.h"

#include "updraft/base/Text.h"

#include <charconv>
#include <ctime>

namespace updraft::agent {

using namespace std::chrono;
using base::Text;

std::optional<minutes> StoredValues::offset(std::string_view z, bool *local)
{
    *local = z.empty();
    if (z.empty()) return minutes(0);
    if (z == "Z" || z == "z") return minutes(0);
    if (z[0] != '+' && z[0] != '-') return std::nullopt;
    int h = 0, m = 0;
    if (z.size() == 3 && Text::fixedDigits(z, 1, 2, &h)) {}
    else if (z.size() == 5 && Text::fixedDigits(z, 1, 2, &h) && Text::fixedDigits(z, 3, 2, &m)) {}
    else if (z.size() == 6 && z[3] == ':' && Text::fixedDigits(z, 1, 2, &h) && Text::fixedDigits(z, 4, 2, &m)) {}
    else return std::nullopt;
    if (h > 23 || m > 59) return std::nullopt;
    const minutes off = hours(h) + minutes(m);
    return z[0] == '-' ? -off : off;
}

std::optional<base::TimePoint> StoredValues::fromLocal(int y, int mo, int d, int h, int mi, int s)
{
    std::tm tm{};
    tm.tm_year = y - 1900;
    tm.tm_mon = mo - 1;
    tm.tm_mday = d;
    tm.tm_hour = h;
    tm.tm_min = mi;
    tm.tm_sec = s;
    tm.tm_isdst = -1;   // the zone's rule for that date
    const std::time_t t = std::mktime(&tm);
    if (t == std::time_t(-1) && !(y == 1969 && mo == 12 && d == 31)) return std::nullopt;
    return base::TimePoint(seconds(t));
}

std::optional<base::TimePoint> StoredValues::time(std::string_view s)
{
    int y, mo, d, h, mi, sec = 0, ms = 0;
    if (s.size() < 16 || s[4] != '-' || s[7] != '-' || (s[10] != 'T' && s[10] != ' ') || s[13] != ':') return std::nullopt;
    if (!Text::fixedDigits(s, 0, 4, &y) || !Text::fixedDigits(s, 5, 2, &mo) || !Text::fixedDigits(s, 8, 2, &d)
        || !Text::fixedDigits(s, 11, 2, &h) || !Text::fixedDigits(s, 14, 2, &mi))
        return std::nullopt;
    std::size_t i = 16;
    if (i < s.size() && s[i] == ':') {
        if (!Text::fixedDigits(s, i + 1, 2, &sec)) return std::nullopt;
        i += 3;
        if (i < s.size() && (s[i] == '.' || s[i] == ',')) {
            const std::size_t start = ++i;
            while (i < s.size() && s[i] >= '0' && s[i] <= '9') ++i;
            if (i == start) return std::nullopt;
            Text::fixedDigits(s, start, std::min<std::size_t>(3, i - start), &ms);
            for (std::size_t k = i - start; k < 3; ++k) ms *= 10;
        }
    }
    if (h > 23 || mi > 59 || sec > 59) return std::nullopt;
    const year_month_day ymd{year(y), month(unsigned(mo)), day(unsigned(d))};
    if (!ymd.ok()) return std::nullopt;
    bool local = false;
    const auto off = offset(s.substr(i), &local);
    if (!off) return std::nullopt;
    if (local) {
        const auto t = fromLocal(y, mo, d, h, mi, sec);
        return t ? std::optional<base::TimePoint>(*t + milliseconds(ms)) : std::nullopt;
    }
    return base::TimePoint(sys_days(ymd)) + hours(h) + minutes(mi) + seconds(sec) + milliseconds(ms) - *off;
}

std::tm StoredValues::localParts(base::TimePoint t)
{
    const std::time_t s = std::chrono::system_clock::to_time_t(std::chrono::floor<seconds>(t));
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &s);
#else
    localtime_r(&s, &tm);
#endif
    return tm;
}

std::string StoredValues::localTimeText(base::TimePoint t)
{
    const std::tm tm = localParts(t);
    char buf[32];
    std::strftime(buf, sizeof buf, "%Y-%m-%dT%H:%M:%S", &tm);
    return buf;
}

std::string StoredValues::localMinuteText(base::TimePoint t)
{
    const std::tm tm = localParts(t);
    char buf[32];
    std::strftime(buf, sizeof buf, "%Y-%m-%d %H:%M", &tm);
    return buf;
}

base::TimePoint StoredValues::addLocalYears(base::TimePoint t, int years)
{
    std::tm tm = localParts(t);
    tm.tm_year += years;
    // 29 February into a year without one: the last day of February, as Qt does
    if (tm.tm_mon == 1 && tm.tm_mday == 29 && !year(tm.tm_year + 1900).is_leap()) tm.tm_mday = 28;
    tm.tm_isdst = -1;
    const auto rest = t - std::chrono::floor<seconds>(t);
    return base::TimePoint(seconds(std::mktime(&tm))) + rest;
}

std::optional<std::int64_t> StoredValues::serial(std::string_view s)
{
    if (s.empty()) return 0;
    std::int64_t v = 0;
    const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
    if (ec != std::errc() || end != s.data() + s.size() || v < 0) return std::nullopt;
    return v;
}

} // namespace updraft::agent
