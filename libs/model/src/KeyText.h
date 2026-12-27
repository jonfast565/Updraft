// +--------------------------------------------------------------------------------------------------+
// | File:        KeyText.h                                                                           |
// | Description: Checks that a text is lower-case hex of a given length, as keys are written.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <algorithm>
#include <cstddef>
#include <string_view>

namespace updraft
{

class KeyText
{
public:
    static bool hex(std::string_view s, std::size_t length)
    {
        const auto matches = [](char c)
        {
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
        };

        return s.size() == length && std::all_of(s.begin(), s.end(), matches);
    }
};

} // namespace updraft
