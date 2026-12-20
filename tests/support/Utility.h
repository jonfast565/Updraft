#pragma once
// Small tools the suites use: seeded random numbers (the same sequence QRandomGenerator gave for a seed, so fuzz
// inputs stay as they were), timers, a log line to stderr, and regular expressions with captures.
#include <chrono>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <random>
#include <regex>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::test {

// The process environment (qputenv / qgetenv): set and read variables for code under test that reads them.
class Env {
public:
    static std::string get(const char *name, const std::string &def = {})
    {
        const char *v = std::getenv(name);
        return v ? std::string(v) : def;
    }
    static std::string get(const std::string &name, const std::string &def = {}) { return get(name.c_str(), def); }
    static bool isSet(const std::string &name) { return std::getenv(name.c_str()) != nullptr; }
    static bool isEmpty(const std::string &name) { return get(name).empty(); }
    static int intValue(const std::string &name, bool *ok = nullptr)
    {
        const std::string v = get(name);
        char *end = nullptr;
        const long n = v.empty() ? 0 : std::strtol(v.c_str(), &end, 0);
        const bool good = !v.empty() && end && *end == '\0';
        if (ok) *ok = good;
        return good ? int(n) : 0;
    }
    static bool set(const std::string &name, const std::string &value)
    {
#ifdef _WIN32
        return _putenv_s(name.c_str(), value.c_str()) == 0;
#else
        return ::setenv(name.c_str(), value.c_str(), 1) == 0;
#endif
    }
    static bool unset(const std::string &name)
    {
#ifdef _WIN32
        return _putenv_s(name.c_str(), "") == 0;
#else
        return ::unsetenv(name.c_str()) == 0;
#endif
    }
};

class Random {
public:
    explicit Random(std::uint32_t seed = 1)
    {
        std::seed_seq s{seed};
        m_mt.seed(s);
    }
    static Random *global()
    {
        thread_local Random g(std::random_device{}());
        return &g;
    }
    static Random securelySeeded() { return Random(std::random_device{}()); }

    std::uint32_t generate() { return std::uint32_t(m_mt()); }
    std::uint64_t generate64()
    {
        const std::uint64_t lo = generate();
        return lo | (std::uint64_t(generate()) << 32);
    }
    double generateDouble() { return double(generate64() >> 11) / double(std::uint64_t(1) << 53); }

    std::uint32_t bounded(std::uint32_t highest) { return std::uint32_t((std::uint64_t(generate()) * highest) >> 32); }
    int bounded(int highest) { return int(bounded(std::uint32_t(highest))); }
    int bounded(int lowest, int highest) { return bounded(highest - lowest) + lowest; }
    std::int64_t bounded(std::int64_t highest) { return std::int64_t(generate64() % std::uint64_t(highest)); }
    std::int64_t bounded(std::int64_t lowest, std::int64_t highest) { return bounded(highest - lowest) + lowest; }
    std::uint32_t bounded(std::uint32_t lowest, std::uint32_t highest) { return bounded(highest - lowest) + lowest; }
    double bounded(double highest) { return generateDouble() * highest; }

private:
    std::mt19937 m_mt;
};

class ElapsedTimer {
public:
    using Clock = std::chrono::steady_clock;
    void start() { m_start = Clock::now(); m_valid = true; }
    std::int64_t restart()
    {
        const std::int64_t ms = elapsed();
        start();
        return ms;
    }
    void invalidate() { m_valid = false; }
    bool isValid() const { return m_valid; }
    std::int64_t elapsed() const
    {
        return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - m_start).count();
    }
    std::int64_t nsecsElapsed() const
    {
        return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - m_start).count();
    }
    bool hasExpired(std::int64_t ms) const { return elapsed() > ms; }

private:
    Clock::time_point m_start = Clock::now();
    bool m_valid = false;
};

class DeadlineTimer {
public:
    explicit DeadlineTimer(std::int64_t ms) : m_end(std::chrono::steady_clock::now() + std::chrono::milliseconds(ms)) {}
    bool hasExpired() const { return std::chrono::steady_clock::now() >= m_end; }
    std::int64_t remainingTime() const
    {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(m_end - std::chrono::steady_clock::now()).count();
        return left > 0 ? left : 0;
    }

private:
    std::chrono::steady_clock::time_point m_end;
};

// A diagnostic line on stderr: Log::warning() << a << b prints "a b" and a newline; Log::warning("%d", n) is printf.
class Log {
public:
    class Line {
    public:
        explicit Line(const char *level) : m_level(level) {}
        Line(const Line &) = delete;
        ~Line() { std::cerr << m_level << m_out.str() << '\n'; }
        Line &noquote() { return *this; }
        Line &nospace() { m_space = false; return *this; }
        template <typename T>
        Line &operator<<(const T &v)
        {
            if (m_any && m_space) m_out << ' ';
            m_out << v;
            m_any = true;
            return *this;
        }

    private:
        const char *m_level;
        std::ostringstream m_out;
        bool m_any = false, m_space = true;
    };

    static Line warning() { return Line("warning: "); }
    static Line info() { return Line(""); }
    static Line debug() { return Line(""); }
    static Line critical() { return Line("critical: "); }
    static void warning(const char *fmt, ...) __attribute__((format(printf, 1, 2)))
    {
        va_list ap;
        va_start(ap, fmt);
        print("warning: ", fmt, ap);
        va_end(ap);
    }
    static void info(const char *fmt, ...) __attribute__((format(printf, 1, 2)))
    {
        va_list ap;
        va_start(ap, fmt);
        print("", fmt, ap);
        va_end(ap);
    }
    static void debug(const char *fmt, ...) __attribute__((format(printf, 1, 2)))
    {
        va_list ap;
        va_start(ap, fmt);
        print("", fmt, ap);
        va_end(ap);
    }
    [[noreturn]] static void fatal(const char *fmt, ...) __attribute__((format(printf, 1, 2)))
    {
        va_list ap;
        va_start(ap, fmt);
        print("fatal: ", fmt, ap);
        va_end(ap);
        std::abort();
    }

private:
    static void print(const char *level, const char *fmt, va_list ap)
    {
        std::fputs(level, stderr);
        std::vfprintf(stderr, fmt, ap);
        std::fputc('\n', stderr);
    }
};

class RegexMatch {
public:
    RegexMatch() = default;
    RegexMatch(std::smatch m, std::string subject) : m_subject(std::move(subject)), m_found(!m.empty())
    {
        for (const auto &g : m) m_groups.push_back(g.matched ? g.str() : std::string());
    }
    bool hasMatch() const { return m_found; }
    std::string captured(int n = 0) const { return n >= 0 && std::size_t(n) < m_groups.size() ? m_groups[std::size_t(n)] : std::string(); }
    int lastCapturedIndex() const { return int(m_groups.size()) - 1; }

private:
    std::string m_subject;
    std::vector<std::string> m_groups;
    bool m_found = false;
};

// An ECMAScript regular expression; match() finds the first match anywhere, as QRegularExpression::match did.
class Regex {
public:
    enum PatternOption { NoPatternOption = 0, CaseInsensitiveOption = 1 };
    Regex() = default;
    Regex(std::string_view pattern, int options = NoPatternOption) : m_pattern(pattern)
    {
        try {
            m_re = std::regex(m_pattern, (options & CaseInsensitiveOption) ? std::regex::ECMAScript | std::regex::icase
                                                                           : std::regex::ECMAScript);
            m_valid = true;
        } catch (const std::regex_error &) {
            m_valid = false;
        }
    }
    bool isValid() const { return m_valid; }
    const std::string &pattern() const { return m_pattern; }
    RegexMatch match(const std::string &subject) const
    {
        std::smatch m;
        if (!m_valid || !std::regex_search(subject, m, m_re)) return {};
        return RegexMatch(m, subject);
    }

private:
    std::string m_pattern;
    std::regex m_re;
    bool m_valid = false;
};

} // namespace updraft::test
