// +--------------------------------------------------------------------------------------------------+
// | File:        Env.h                                                                               |
// | Description: The process environment (qputenv / qgetenv): set and read variables for code under  |
// |              test that reads them.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <string>
#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

namespace updraft::test
{

// The process environment (qputenv / qgetenv): set and read variables for code under test that reads them.
class Env
{
public:
    static std::string get(const char* name, const std::string& def = {})
    {
        const char* v = std::getenv(name);

        return v ? std::string(v) : def;
    }

    static std::string get(const std::string& name, const std::string& def = {}) { return get(name.c_str(), def); }

    static bool isSet(const std::string& name) { return std::getenv(name.c_str()) != nullptr; }

    static bool isEmpty(const std::string& name) { return get(name).empty(); }

    static int intValue(const std::string& name, bool* ok = nullptr)
    {
        const std::string answer = get(name);
        char* end = nullptr;
        const long n = answer.empty() ? 0 : std::strtol(answer.c_str(), &end, 0);
        const bool good = !answer.empty() && end && *end == '\0';

        if (ok)
        {
            *ok = good;
        }

        return good ? int(n) : 0;
    }

    static bool set(const std::string& name, const std::string& value)
    {
#ifdef _WIN32
        return _putenv_s(name.c_str(), value.c_str()) == 0;
#else
        return ::setenv(name.c_str(), value.c_str(), 1) == 0;
#endif
    }

    static bool unset(const std::string& name)
    {
#ifdef _WIN32
        return _putenv_s(name.c_str(), "") == 0;
#else
        return ::unsetenv(name.c_str()) == 0;
#endif
    }
};

} // namespace updraft::test
