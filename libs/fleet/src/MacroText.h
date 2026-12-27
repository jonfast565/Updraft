// +--------------------------------------------------------------------------------------------------+
// | File:        MacroText.h                                                                         |
// | Description: Counts the characters of UTF-8 text that a macro types.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <algorithm>
#include <cmath>
#include <string_view>

namespace updraft::fleet
{

class MacroText
{
public:
    static int codePoints(std::string_view utf8)
    {
        const auto matches = [](char c)
        {
            return (static_cast<unsigned char>(c) & 0xC0) != 0x80;
        };

        return int(std::count_if(utf8.begin(), utf8.end(), matches));
    }
};

} // namespace updraft::fleet
