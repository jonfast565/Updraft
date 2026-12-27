// +--------------------------------------------------------------------------------------------------+
// | File:        Grammar.h                                                                           |
// | Description: Hand-rolled semver grammar (semver.org section 2, 9, 10); each helper consumes from |
// |              the front of `s`.                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <algorithm>
#include <cctype>
#include <string_view>
#include <vector>

namespace updraft::base
{

// Hand-rolled semver grammar (semver.org section 2, 9, 10); each helper consumes from the front of `s`.
class Grammar
{
public:
    static bool isDigits(std::string_view s)
    {
        const auto matches = [](unsigned char c)
        {
            return std::isdigit(c);
        };

        return !s.empty() && std::all_of(s.begin(), s.end(), matches);
    }

    static bool isIdentChar(unsigned char c) { return std::isalnum(c) || c == '-'; }

    // "0" or digits without a leading zero; false on overflow of int.
    static bool number(std::string_view s, int* out);

    static std::vector<std::string_view> split(std::string_view s, char sep);

    // An identifier of [0-9A-Za-z-]; numeric ones in a pre-release have no leading zero.
    static bool identifier(std::string_view s, bool preRelease);

    static std::string_view trim(std::string_view s);
};

} // namespace updraft::base
