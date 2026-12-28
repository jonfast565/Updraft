#include "Token.h"

#include "updraft/base/Text.h"

#include <algorithm>
#include <map>
#include <string_view>
#include <vector>

namespace updraft::packager
{

bool Token::startsVersion(std::string_view s)
{
    if (!s.empty() && (s.front() == 'v' || s.front() == 'V'))
    {
        s.remove_prefix(1);
    }

    std::size_t n = 0;

    while (n < s.size() && (digit(s[n]) || s[n] == '.'))
    {
        ++n;
    }

    if (n == 0 || !digit(s.front()))
    {
        return false;
    }

    return n == s.size() || base::Text::contains(s.substr(0, n), ".");
}

std::string Token::arch(const std::string& lower)
{
    static const std::map<std::string, std::string> known =
    {
        {
            "x64",
            "x64"
        },
        {
            "amd64",
            "x64"
        },
        {
            "win64",
            "x64"
        },
        {
            "64bit",
            "x64"
        },
        {
            "x86_64",
            "x64"
        },
        {
            "intel",
            "x64"
        },
        {
            "arm64",
            "arm64"
        },
        {
            "aarch64",
            "arm64"
        },
        {
            "x86",
            "x86"
        },
        {
            "i386",
            "x86"
        },
        {
            "i686",
            "x86"
        },
        {
            "win32",
            "x86"
        },
        {
            "32bit",
            "x86"
        }
    };

    const auto it = known.find(lower);

    return it == known.end() ? std::string() : it->second;
}

bool Token::filler(const std::string& lower)
{
    static const std::vector<std::string> words =
    {
        "setup", "installer", "install", "macos", "osx", "mac", "windows", "win", "linux", "universal", "release",
        "final", "latest", "full"
    };

    return std::ranges::find(words, lower) != words.end();
}

} // namespace updraft::packager
