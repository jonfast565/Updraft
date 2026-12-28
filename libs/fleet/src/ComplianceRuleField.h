// +--------------------------------------------------------------------------------------------------+
// | File:        ComplianceRuleField.h                                                               |
// | Description: Whole-string character rules (a trailing newline never slips through).              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string_view>

namespace updraft::fleet
{

// Whole-string character rules (a trailing newline never slips through).
class ComplianceRuleField
{
public:
    static bool name(std::string_view s, std::size_t max, bool lowerOnly)
    {
        const auto matches = [&](char c)
        {
            return allowed(c, lowerOnly);
        };

        return !s.empty() && s.size() <= max && std::all_of(s.begin(), s.end(), matches);
    }

    // A fact may hold a package's name, such as libstdc++6.
    static bool fact(std::string_view s)
    {
        const auto matches = [](char c)
        {
            return c == '+' || allowed(c, false);
        };

        return !s.empty() && s.size() <= 80 && std::all_of(s.begin(), s.end(), matches);
    }

private:
    static bool allowed(char c, bool lowerOnly)
    {
        const bool upper = c >= 'A' && c <= 'Z';

        return (c >= 'a' && c <= 'z') || (upper && !lowerOnly) || (c >= '0' && c <= '9') || c == '.' || c == '_' ||
               c == '-';
    }
};

} // namespace updraft::fleet
