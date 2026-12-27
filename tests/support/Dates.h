#pragma once
// Dates and times for the suites, on base::TimePoint and base::LocalTime: a moment that remembers whether it was
// given in local time or UTC (so ISO text is written as the suites expect: no offset for local, "Z" for UTC), and
// compares as the instant it is. It converts to and from base::TimePoint.
#include "updraft/base/LocalTime.h"
#include "updraft/base/Time.h"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>

namespace updraft::test
{

class Date
{
public:
    Date() = default;

    Date(int y, int m, int d)
        : m_y(y),
          m_m(m),
          m_d(d)
    {}

    bool isValid() const { return m_y > 0 && m_m >= 1 && m_m <= 12 && m_d >= 1 && m_d <= 31; }

    int year() const { return m_y; }

    int month() const { return m_m; }

    int day() const { return m_d; }

    int dayOfWeek() const { return base::LocalDateTime{ m_y, m_m, m_d, 12, 0, 0 }.weekday(); }

    Date addDays(int n) const
    {
        const auto ymd = std::chrono::year_month_day(
            std::chrono::sys_days(std::chrono::year_month_day(std::chrono::year(m_y), std::chrono::month(unsigned(m_m)),
                                                              std::chrono::day(unsigned(m_d)))) +
            std::chrono::days(n));
        return Date(int(ymd.year()), int(unsigned(ymd.month())), int(unsigned(ymd.day())));
    }

    friend bool operator==(const Date&, const Date&) = default;

private:
    int m_y = 0, m_m = 0, m_d = 0;
};

class Time
{
public:
    Time() = default;

    Time(int h, int m, int s = 0, int ms = 0)
        : m_h(h),
          m_m(m),
          m_s(s),
          m_ms(ms)
    {}

    int hour() const { return m_h; }

    int minute() const { return m_m; }

    int second() const { return m_s; }

    int msec() const { return m_ms; }

    friend bool operator==(const Time&, const Time&) = default;

private:
    int m_h = 0, m_m = 0, m_s = 0, m_ms = 0;
};

class DateTime
{
public:
    enum TimeSpec
    {
        LocalTime,
        UTC,
        OffsetFromUTC
    };

    enum DateFormat
    {
        TextDate,
        ISODate,
        ISODateWithMs
    };

    DateTime() = default;

    DateTime(base::TimePoint t, int spec = LocalTime)
        : m_t(t),
          m_valid(true),
          m_spec(TimeSpec(spec))
    {}

    DateTime(const Date& d, const Time& t, int spec = LocalTime)
        : m_valid(d.isValid()),
          m_spec(TimeSpec(spec))
    {
        const base::LocalDateTime wall{ d.year(), d.month(), d.day(), t.hour(), t.minute(), t.second() };
        m_t = (m_spec == UTC ? utcOf(wall) : base::LocalTime::toUtc(wall)) + std::chrono::milliseconds(t.msec());
    }

    operator base::TimePoint() const { return m_t; }

    static DateTime currentDateTimeUtc() { return DateTime(base::Time::now(), UTC); }

    static DateTime currentDateTime() { return DateTime(base::Time::now(), LocalTime); }

    static DateTime fromMSecsSinceEpoch(std::int64_t ms, int spec = LocalTime)
    {
        return DateTime(base::TimePoint(std::chrono::milliseconds(ms)), spec);
    }

    static DateTime fromSecsSinceEpoch(std::int64_t s, int spec = LocalTime)
    {
        return fromMSecsSinceEpoch(s * 1000, spec);
    }

    // ISO 8601; text with "Z" or an offset is UTC, without one local time. Invalid when it does not parse.
    static DateTime fromString(std::string_view text, int = ISODate)
    {
        const auto t = base::LocalTime::parse(text);

        if (!t)
        {
            return {};
        }

        const bool absolute = !text.empty() && (text.back() == 'Z' || text.find('+', 10) != std::string_view::npos ||
                                                text.find('-', 10) != std::string_view::npos);
        return DateTime(*t, absolute ? UTC : LocalTime);
    }

    // What QtTime converted between: the instant, and a local-time moment at it.
    static base::TimePoint toStd(const DateTime& t) { return t.m_t; }

    static std::optional<base::TimePoint> toStd(const std::optional<DateTime>& t)
    {
        return t ? std::optional<base::TimePoint>(t->m_t) : std::nullopt;
    }

    static DateTime fromStd(base::TimePoint t) { return DateTime(t, LocalTime); }

    static std::optional<DateTime> fromStd(const std::optional<base::TimePoint>& t)
    {
        return t ? std::optional<DateTime>(DateTime(*t, LocalTime)) : std::nullopt;
    }

    // The IANA name of the machine's zone: $TZ, else the target of /etc/localtime.
    static std::string systemTimeZoneId()
    {
        if (const char* tz = std::getenv("TZ"); tz && *tz)
        {
            return tz[0] == ':' ? std::string(tz + 1) : std::string(tz);
        }

        std::error_code ec;
        const std::string link = std::filesystem::read_symlink("/etc/localtime", ec).string();
        const auto at = link.find("zoneinfo/");
        return at == std::string::npos ? std::string() : link.substr(at + 9);
    }

    bool isValid() const { return m_valid; }

    TimeSpec timeSpec() const { return m_spec; }

    std::int64_t toMSecsSinceEpoch() const { return m_t.time_since_epoch().count(); }

    std::int64_t toSecsSinceEpoch() const { return toMSecsSinceEpoch() / 1000; }

    DateTime toUTC() const { return DateTime(m_t, UTC).valid(m_valid); }

    DateTime toLocalTime() const { return DateTime(m_t, LocalTime).valid(m_valid); }

    DateTime addMSecs(std::int64_t ms) const
    {
        return DateTime(m_t + std::chrono::milliseconds(ms), m_spec).valid(m_valid);
    }

    DateTime addSecs(std::int64_t s) const { return addMSecs(s * 1000); }

    // Whole days on the wall clock (the time of day stays across a daylight-saving change).
    DateTime addDays(int n) const
    {
        if (m_spec == UTC)
        {
            return addSecs(std::int64_t(n) * 86400);
        }

        const auto ms = m_t.time_since_epoch() % std::chrono::seconds(1);
        return DateTime(base::LocalTime::toUtc(base::LocalTime::addDays(base::LocalTime::fromUtc(m_t), n)) + ms, m_spec)
            .valid(m_valid);
    }

    std::int64_t secsTo(const DateTime& o) const { return msecsTo(o) / 1000; }

    std::int64_t msecsTo(const DateTime& o) const { return o.toMSecsSinceEpoch() - toMSecsSinceEpoch(); }

    Date date() const
    {
        const auto w = wall();
        return Date(w.year, w.month, w.day);
    }

    Time time() const
    {
        const auto w = wall();
        return Time(w.hour, w.minute, w.second, int(m_t.time_since_epoch().count() % 1000));
    }

    std::string toString(int format = ISODate) const
    {
        if (!m_valid)
        {
            return {};
        }

        const auto w = wall();
        char b[48];
        std::snprintf(b, sizeof b, "%04d-%02d-%02dT%02d:%02d:%02d", w.year, w.month, w.day, w.hour, w.minute, w.second);
        std::string out = b;

        if (format == ISODateWithMs)
        {
            std::snprintf(b, sizeof b, ".%03d", int(m_t.time_since_epoch().count() % 1000));
            out += b;
        }

        return m_spec == UTC ? out + "Z" : out;
    }

    friend bool operator==(const DateTime& a, const DateTime& b)
    {
        return a.m_valid == b.m_valid && (!a.m_valid || a.m_t == b.m_t);
    }

    friend bool operator!=(const DateTime& a, const DateTime& b) { return !(a == b); }

    friend bool operator<(const DateTime& a, const DateTime& b) { return a.m_t < b.m_t; }

    friend bool operator>(const DateTime& a, const DateTime& b) { return a.m_t > b.m_t; }

    friend bool operator<=(const DateTime& a, const DateTime& b) { return a.m_t <= b.m_t; }

    friend bool operator>=(const DateTime& a, const DateTime& b) { return a.m_t >= b.m_t; }

    friend std::ostream& operator<<(std::ostream& os, const DateTime& t) { return os << t.toString(ISODateWithMs); }

private:
    DateTime valid(bool v) const
    {
        DateTime c = *this;
        c.m_valid = v;
        return c;
    }

    base::LocalDateTime wall() const
    {
        if (m_spec != UTC)
        {
            return base::LocalTime::fromUtc(m_t);
        }

        const auto days = std::chrono::floor<std::chrono::days>(m_t);
        const std::chrono::year_month_day ymd(days);
        const std::chrono::hh_mm_ss hms(std::chrono::floor<std::chrono::seconds>(m_t - days));
        return
        {
            int(ymd.year()), int(unsigned(ymd.month())), int(unsigned(ymd.day())), int(hms.hours().count()),
            int(hms.minutes().count()), int(hms.seconds().count())
        };
    }

    static base::TimePoint utcOf(const base::LocalDateTime& w)
    {
        const auto days = std::chrono::sys_days(std::chrono::year_month_day(
            std::chrono::year(w.year), std::chrono::month(unsigned(w.month)), std::chrono::day(unsigned(w.day))));
        return base::TimePoint(std::chrono::duration_cast<std::chrono::milliseconds>(
            days.time_since_epoch() + std::chrono::hours(w.hour) + std::chrono::minutes(w.minute) +
            std::chrono::seconds(w.second)));
    }

    base::TimePoint m_t{};
    bool m_valid = false;
    TimeSpec m_spec = LocalTime;
};

} // namespace updraft::test
