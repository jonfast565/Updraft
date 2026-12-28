// +--------------------------------------------------------------------------------------------------+
// | File:        Parse.h                                                                             |
// | Description: Reads versions and whole numbers out of JSON with fallbacks.                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Version.h"

namespace updraft
{

class Parse
{
public:
    static std::optional<base::Version> version(const base::Json& v) { return base::Version::parse(v.asString()); }

    // A whole number that fits an int, else `def` (absent, not a number, fractional or out of range).
    static int intOr(const base::Json& v, int def)
    {
        const auto number = v.integer();

        return number && *number >= INT32_MIN && *number <= INT32_MAX ? int(*number) : def;
    }

    static bool startsWith(std::string_view s, std::string_view prefix) { return s.substr(0, prefix.size()) == prefix; }
};

} // namespace updraft
