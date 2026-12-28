// +--------------------------------------------------------------------------------------------------+
// | File:        Log.h                                                                               |
// | Description: A diagnostic line on stderr: Log::warning() << a << b prints "a b" and a newline;   |
// |              Log::warning("%d", n) is printf.                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <sstream>
#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

// Small tools the suites use: seeded random numbers (the same sequence QRandomGenerator gave for a seed, so fuzz
// inputs stay as they were), timers, a log line to stderr, and regular expressions with captures.

namespace updraft::test
{

#if defined(__GNUC__) || defined(__clang__)
// printf-style checks where the compiler has them (not MSVC).
#define UPDRAFT_TEST_PRINTF __attribute__((format(printf, 1, 2)))
#else
#define UPDRAFT_TEST_PRINTF
#endif
// A diagnostic line on stderr: Log::warning() << a << b prints "a b" and a newline; Log::warning("%d", n) is printf.
class Log
{
public:
    class Line
    {
    public:
        explicit Line(const char* level)
            : m_level(level)
        {}

        Line(const Line&) = delete;

        ~Line() { std::cerr << m_level << m_out.str() << '\n'; }

        Line& noquote() { return *this; }

        Line& nospace()
        {
            m_space = false;
            return *this;
        }

        template <typename T>
        Line& operator<<(const T& v)
        {
            if (m_any && m_space)
            {
                m_out << ' ';
            }

            m_out << v;
            m_any = true;
            return *this;
        }

    private:
        const char* m_level;
        std::ostringstream m_out;
        bool m_any = false;
        bool m_space = true;
    };

    static Line warning() { return Line("warning: "); }

    static Line info() { return Line(""); }

    static Line debug() { return Line(""); }

    static Line critical() { return Line("critical: "); }

    static void warning(const char* fmt, ...) UPDRAFT_TEST_PRINTF
    {
        va_list ap;

        va_start(ap, fmt);
        print("warning: ", fmt, ap);
        va_end(ap);
    }

    static void info(const char* fmt, ...) UPDRAFT_TEST_PRINTF
    {
        va_list ap;

        va_start(ap, fmt);
        print("", fmt, ap);
        va_end(ap);
    }

    static void debug(const char* fmt, ...) UPDRAFT_TEST_PRINTF
    {
        va_list ap;

        va_start(ap, fmt);
        print("", fmt, ap);
        va_end(ap);
    }

    [[noreturn]] static void fatal(const char* fmt, ...) UPDRAFT_TEST_PRINTF
    {
        va_list ap;

        va_start(ap, fmt);
        print("fatal: ", fmt, ap);
        va_end(ap);
        std::abort();
    }

private:
    static void print(const char* level, const char* fmt, va_list ap)
    {
        std::fputs(level, stderr);
        std::vfprintf(stderr, fmt, ap);
        std::fputc('\n', stderr);
    }
};

} // namespace updraft::test
