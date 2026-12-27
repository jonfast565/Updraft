#include "updraft/uds/SystemProbe.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <charconv>
#include <filesystem>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/utsname.h>
#endif
#ifdef __APPLE__
#include <sys/sysctl.h>
#endif

namespace updraft::uds
{

// As QVersionNumber::fromString read it: each segment may start with white space or '+', must fit an int, and
// segments continue only across a '.'.
SystemProbe::Segments SystemProbe::segments(std::string_view s)
{
    Segments v;

    std::size_t i = 0;
    for (;;)
    {
        while (i < s.size() && (s[i] == ' ' || (s[i] >= '\t' && s[i] <= '\r')))
        {
            ++i;
        }

        if (i < s.size() && s[i] == '+')
        {
            ++i;
        }

        std::uint64_t n = 0;
        const auto [ptr, ec] = std::from_chars(s.data() + i, s.data() + s.size(), n);

        if (ec != std::errc() || n > 2147483647u)
        {
            break;
        }

        v.push_back(n);
        i = std::size_t(ptr - s.data());

        if (i >= s.size() || s[i] != '.')
        {
            break;
        }

        ++i;
    }

    return v;
}

int SystemProbe::compare(const Segments& a, const Segments& b)
{
    const std::size_t common = std::min(a.size(), b.size());
    for (std::size_t i = 0; i < common; ++i)
    {
        if (a[i] != b[i])
        {
            return a[i] < b[i] ? -1 : 1;
        }
    }

    if (a.size() != b.size())
    {
        return a.size() > b.size() ? 1 : -1;
    }

    return 0;
}

std::string SystemProbe::format(const Segments& v)
{
    std::string s;

    for (const std::uint64_t n : v)
    {
        s += (s.empty() ? "" : ".") + std::to_string(n);
    }

    return s;
}

bool SystemProbe::atLeast(const std::string& have, const std::string& need)
{
    if (need.empty())
    {
        return true;
    }

    if (have.empty())
    {
        return false;
    }

    return compare(segments(have), segments(need)) >= 0;
}

std::string SystemProbe::firstVersion(std::string_view text)
{
    for (std::size_t i = 0; i < text.size(); ++i)
    {
        if (text[i] < '0' || text[i] > '9')
        {
            continue;
        }

        std::size_t j = i;
        bool dotted = false;

        while (j < text.size())
        {
            while (j < text.size() && text[j] >= '0' && text[j] <= '9')
            {
                ++j;
            }

            if (j + 1 < text.size() && text[j] == '.' && text[j + 1] >= '0' && text[j + 1] <= '9')
            {
                dotted = true;
                ++j;
                continue;
            }

            break;
        }

        if (dotted)
        {
            return std::string(text.substr(i, j - i));
        }

        i = j;
    }

    return {};
}

std::string SystemProbe::newestRuntime(std::string_view listing, const std::string& family, int major)
{
    Segments best;

    for (const std::string& line : base::Text::split(listing, '\n'))
    {
        std::vector<std::string> w;

        std::string cur;
        for (const char c : line + " ")
        {
            if (c == ' ' || c == '\t' || c == '\r' || c == '\v' || c == '\f')
            {
                if (!cur.empty())
                {
                    w.push_back(cur);
                }

                cur.clear();
            }
            else
            {
                cur += c;
            }
        }

        if (w.size() < 2 || w[0] != family)
        {
            continue;
        }

        const Segments v = segments(w[1]);
        const int vMajor = v.empty() ? 0 : int(v[0]);
        if ((major < 0 || vMajor == major) && compare(v, best) > 0)
        {
            best = v;
        }
    }

    return format(best);
}

std::string SystemProbe::osVersion()
{
#if defined(__APPLE__)
    char buf[64] = {};

    std::size_t len = sizeof buf;
    if (sysctlbyname("kern.osproductversion", buf, &len, nullptr, 0) != 0)
    {
        return {};
    }

    Segments v = segments(buf);

    while (!v.empty() && v.size() < 3)
    {
        v.push_back(0); // major.minor.patch, as the OS reports it to apps
    }

    return format(v);
#elif defined(_WIN32)
    using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
    const auto fn = reinterpret_cast<RtlGetVersionFn>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion"));
    OSVERSIONINFOW info{};
    info.dwOSVersionInfoSize = sizeof info;

    if (!fn || fn(&info) != 0)
    {
        return {};
    }

    return format({ info.dwMajorVersion, info.dwMinorVersion, info.dwBuildNumber });
#else
    utsname u{};
    return ::uname(&u) == 0 ? firstVersion(u.release) : std::string();
#endif
}

#if !defined(__APPLE__) && !defined(_WIN32) && !defined(__HAIKU__)
namespace
{

// VERSION_ID from an os-release file, unquoted; "" when absent.
std::string osReleaseVersion(const std::string& file)
{
    const auto text = base::Fs::readFile(file, 64 * 1024);

    if (!text)
    {
        return {};
    }

    for (const std::string& line : base::Text::split(*text, '\n'))
    {
        if (!line.starts_with("VERSION_ID="))
        {
            continue;
        }

        std::string v = line.substr(11);

        if (v.size() >= 2 && (v.front() == '"' || v.front() == '\'') && v.back() == v.front())
        {
            v = v.substr(1, v.size() - 2);
        }

        return v;
    }

    return {};
}

} // namespace
#endif

std::string SystemProbe::productVersion()
{
#if defined(__APPLE__)
    const std::string v = osVersion();
#elif defined(_WIN32)
    const Segments s = segments(osVersion());
    const std::string v = s.size() >= 3 && s[0] == 10 ? (s[2] >= 22000 ? "11" : "10") : osVersion();
#elif defined(__HAIKU__)
    utsname u{};
    const std::string v = ::uname(&u) == 0 ? std::string(u.release) : std::string(); // R1~beta6
#else
    std::string v = osReleaseVersion("/etc/os-release");

    if (v.empty())
    {
        v = osReleaseVersion("/usr/lib/os-release");
    }
#endif

    return v.empty() ? "unknown" : v;
}

std::string SystemProbe::commandOutput(const std::string& command)
{
    std::vector<std::string> parts = base::Process::splitCommand(command);

    if (parts.empty())
    {
        return {};
    }

    const std::string program = parts.front();
    parts.erase(parts.begin());
    base::Process::Options o;
    o.timeoutMs = 15000;
    const auto r = base::Process::run(program, parts, o);

    if (!r.started || r.timedOut)
    {
        return {};
    }

    return r.output.substr(0, 64 * 1024);
}

std::string SystemProbe::nativeSeparators(std::string path)
{
#ifdef _WIN32
    std::replace(path.begin(), path.end(), '/', '\\');
#endif
    return path;
}

} // namespace updraft::uds
