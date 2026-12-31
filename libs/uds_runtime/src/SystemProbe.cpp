#include "updraft/uds/SystemProbe.h"

#include "system/VersionSource.h"

#include "updraft/uds/Files.h"
#include "updraft/uds/Registry.h"
#include "updraft/uds/RegValue.h"

#include "updraft/base/Process.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <charconv>
#include <filesystem>

namespace updraft::uds
{

// As QVersionNumber::fromString read it: each segment may start with white space or '+', must fit an int, and
// segments continue only across a '.'.
SystemProbe::Segments SystemProbe::segments(std::string_view s)
{
    Segments segments;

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

        segments.push_back(n);
        i = std::size_t(ptr - s.data());

        if (i >= s.size() || s[i] != '.')
        {
            break;
        }

        ++i;
    }

    return segments;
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
    std::string text;

    for (const std::uint64_t n : v)
    {
        text += (text.empty() ? "" : ".") + std::to_string(n);
    }

    return text;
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

std::size_t SystemProbe::numberEnd(std::string_view text, std::size_t at, bool* dotted)
{
    while (at < text.size())
    {
        while (at < text.size() && isDigit(text[at]))
        {
            ++at;
        }

        if (at + 1 >= text.size() || text[at] != '.' || !isDigit(text[at + 1]))
        {
            break;
        }

        *dotted = true;

        ++at;
    }

    return at;
}

std::string SystemProbe::firstVersion(std::string_view text)
{
    for (std::size_t i = 0; i < text.size(); ++i)
    {
        if (!isDigit(text[i]))
        {
            continue;
        }

        bool dotted = false;
        const std::size_t end = numberEnd(text, i, &dotted);

        if (dotted)
        {
            return std::string(text.substr(i, end - i));
        }

        i = end;
    }

    return {};
}

std::vector<std::string> SystemProbe::wordsOf(const std::string& line)
{
    std::vector<std::string> words;

    std::string word;
    for (const char c : line + " ")
    {
        if (c != ' ' && c != '\t' && c != '\r' && c != '\v' && c != '\f')
        {
            word += c;
            continue;
        }

        if (!word.empty())
        {
            words.push_back(word);
        }

        word.clear();
    }

    return words;
}

std::string SystemProbe::newestRuntime(std::string_view listing, const std::string& family, int major)
{
    Segments best;

    for (const std::string& line : base::Text::split(listing, '\n'))
    {
        const std::vector<std::string> words = wordsOf(line);

        if (words.size() < 2 || words[0] != family)
        {
            continue;
        }

        const Segments version = segments(words[1]);
        const int versionMajor = version.empty() ? 0 : int(version[0]);
        if ((major < 0 || versionMajor == major) && compare(version, best) > 0)
        {
            best = version;
        }
    }

    return format(best);
}

std::string SystemProbe::osVersion()
{
    return VersionSource::here().osVersion();
}

std::string SystemProbe::productVersion()
{
    const std::string v = VersionSource::here().productVersion();

    return v.empty() ? "unknown" : v;
}

bool SystemProbe::hasDesktop(std::string_view os, const std::string& sysRoot)
{
    if (os == "windows")
    {
        const auto registry = Registry::open(sysRoot, nullptr);
        RegValue kind;
        const bool known = registry && registry->get("HKLM\\SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion",
                                                     "InstallationType", &kind);

        return known && kind.data != "Server Core" && kind.data != "Nano Server";
    }

    if (os == "linux")
    {
        // a desktop brings the list of its sessions, for the screen where people sign in
        return Files::isDir(sysRoot + "/usr/share/xsessions") || Files::isDir(sysRoot + "/usr/share/wayland-sessions");
    }

    return true;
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

    base::Process::Options options;
    options.timeoutMs = 15000;
    const auto result = base::Process::run(program, parts, options);

    if (!result.started || result.timedOut)
    {
        return {};
    }

    return result.output.substr(0, 64 * 1024);
}

std::string SystemProbe::nativeSeparators(std::string path)
{
#ifdef _WIN32
    std::replace(path.begin(), path.end(), '/', '\\');
#endif
    return path;
}

} // namespace updraft::uds
