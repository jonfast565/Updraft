// +--------------------------------------------------------------------------------------------------+
// | File:        Value.h                                                                             |
// | Description: Reads with the defaults the config format always had: a value of another type       |
// |              counts as absent.                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"

#include <limits>

namespace updraft::agent
{

// Reads with the defaults the config format always had: a value of another type counts as absent.
class Value
{
public:
    static std::string str(const base::Json& v, const std::string& def = {})
    {
        return v.isString() ? v.asString() : def;
    }

    static bool flag(const base::Json& v, bool def) { return v.isBool() ? v.asBool() : def; }

    // A whole number in int range, else def (2.5, 1e10 and "3" are def).
    static int whole(const base::Json& v, int def)
    {
        const auto number = v.integer();

        return number && *number >= std::numeric_limits<int>::min() && *number <= std::numeric_limits<int>::max()
                   ? int(*number)
                   : def;
    }

    // Truncated toward zero, 0 below zero, the largest int64 past it.
    static std::int64_t bytes(const base::Json& v);

    // Each element as a string ("" for one of another type).
    static std::vector<std::string> strings(const base::Json& v);

    // 1..max characters from `allowed` (ASCII letters and digits always), nothing else.
    static bool name(const std::string& s, std::size_t max, std::string_view allowed);

    static bool oneLine(const std::string& s)
    {
        return s.find('\r') == std::string::npos && s.find('\n') == std::string::npos;
    }
};

} // namespace updraft::agent
