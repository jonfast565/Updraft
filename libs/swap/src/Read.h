// +--------------------------------------------------------------------------------------------------+
// | File:        Read.h                                                                              |
// | Description: The JSON reads QJsonValue did: a default when the value has another type.           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"

namespace updraft::selfswap
{

// The JSON reads QJsonValue did: a default when the value has another type.
class Read
{
public:
    static std::string str(const base::Json& v, std::string def = {}) { return v.isString() ? v.asString() : def; }

    static std::vector<std::string> strings(const base::Json& v);

    static base::Json array(const std::vector<std::string>& v);

    // toInt(def): a whole number in int range, else def. toInteger(): a whole number, else 0.
    static int toInt(const base::Json& v, int def)
    {
        const auto number = v.integer();

        return number && *number >= INT32_MIN && *number <= INT32_MAX ? int(*number) : def;
    }

    static std::int64_t toInteger(const base::Json& v) { return v.integer().value_or(0); }
};

} // namespace updraft::selfswap
