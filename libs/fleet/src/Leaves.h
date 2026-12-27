// +--------------------------------------------------------------------------------------------------+
// | File:        Leaves.h                                                                            |
// | Description: Every value inside a payload with the path to it ("script.checks[0].name").         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"

#include <functional>

namespace updraft::fleet
{

// Every value inside a payload with the path to it ("script.checks[0].name").
class Leaves
{
public:
    using Visit = std::function<void(const std::string& path, const base::Json& value)>;

    static void walk(const base::Json& v, const std::string& path, const Visit& visit);

    static bool isLong(const std::string& path, const base::Json& v)
    {
        return v.isString() &&
               (path == "script.body" || v.asString().size() > 120 || base::Text::contains(v.asString(), "\n"));
    }
};

} // namespace updraft::fleet
