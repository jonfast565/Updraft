// +--------------------------------------------------------------------------------------------------+
// | File:        Token.h                                                                             |
// | Description: Tells versions, processor names and filler words apart in the parts of a file name. |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <algorithm>
#include <string>
#include <string_view>

namespace updraft::packager
{

class Token
{
public:
    static bool digit(char c) { return c >= '0' && c <= '9'; }

    static bool letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

    static bool number(std::string_view s) { return !s.empty() && std::ranges::all_of(s, digit); }

    // 2.1.0, v2.1 or 2.0b1, but not "7zip" or "64bit"
    static bool startsVersion(std::string_view s);

    static std::string arch(const std::string& lower);

    static bool filler(const std::string& lower);
};

} // namespace updraft::packager
