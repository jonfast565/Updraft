// +--------------------------------------------------------------------------------------------------+
// | File:        CommandField.h                                                                      |
// | Description: Field rules.                                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <algorithm>
#include <cctype>
#include <cstddef>
#include <string_view>

namespace updraft::fleet
{

// Field rules. Each accepts the whole string or nothing (no trailing newline slips through).
class CommandField
{
public:
    static bool hex(std::string_view s)
    {
        const auto data = [](char c)
        {
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
        };

        return span(s, 8, 64) && all(s, data);
    }

    static bool name(std::string_view s, std::size_t max) { return span(s, 1, max) && all(s, nameChar); }

    // One line: no control characters, at most `max` UTF-16 units.
    static bool line(std::string_view s, std::size_t max);

private:
    static bool span(std::string_view s, std::size_t lo, std::size_t hi) { return s.size() >= lo && s.size() <= hi; }

    template <typename P>
    static bool all(std::string_view s, P p)
    {
        return std::all_of(s.begin(), s.end(), p);
    }

    static bool nameChar(char c)
    {
        return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_' ||
               c == '-';
    }
};

} // namespace updraft::fleet
