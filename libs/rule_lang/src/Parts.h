// +--------------------------------------------------------------------------------------------------+
// | File:        Parts.h                                                                             |
// | Description: [epoch:]version[-release]                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <algorithm>
#include <optional>
#include <string_view>

namespace updraft::fleet
{

// [epoch:]version[-release]
struct Parts
{
    static bool digit(char c) { return c >= '0' && c <= '9'; }

    static bool letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

    // The digits at the front, without leading zeros; `s` moves past them.
    static std::string_view number(std::string_view* s);

    static bool wordOf(std::string_view s, std::string_view also)
    {
        const auto matches = [&](char c)
        {
            return digit(c) || letter(c) || also.find(c) != std::string_view::npos;
        };

        return !s.empty() && std::all_of(s.begin(), s.end(), matches);
    }

    std::string_view epoch;
    std::string_view version;
    std::string_view release;
    bool hasRelease = false;

    static std::optional<Parts> of(std::string_view s, std::string_view versionChars, std::string_view releaseChars);
};

} // namespace updraft::fleet
