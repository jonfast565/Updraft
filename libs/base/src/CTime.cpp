#include "CTime.h"

#include "updraft/base/LocalDateTime.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <optional>

namespace updraft::base
{

using namespace std::chrono;

std::tm CTime::toTm(const LocalDateTime& l, int isDst)
{
    std::tm tm{};
    tm.tm_year = l.year - 1900;
    tm.tm_mon = l.month - 1;
    tm.tm_mday = l.day;
    tm.tm_hour = l.hour;
    tm.tm_min = l.minute;
    tm.tm_sec = l.second;
    tm.tm_isdst = isDst;

    return tm;
}

std::tm CTime::local(std::time_t t)
{
    std::tm tm{};

#if defined(UPDRAFT_WIN9X)
    if (const std::tm* found = std::localtime(&t))
    {
        tm = *found;
    }
#elif defined(_WIN32)
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    return tm;
}

std::optional<std::time_t> CTime::exact(const LocalDateTime& l, int isDst)
{
    std::tm tm = toTm(l, isDst);
    const std::time_t result = std::mktime(&tm);

    if (result == std::time_t(-1))
    {
        return std::nullopt;
    }

    return fromTm(local(result)) == l ? std::optional<std::time_t>(result) : std::nullopt;
}

} // namespace updraft::base
