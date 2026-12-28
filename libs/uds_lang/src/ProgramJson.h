// +--------------------------------------------------------------------------------------------------+
// | File:        ProgramJson.h                                                                       |
// | Description: Reads and writes the JSON values of a compiled script, taking a missing or mistyped |
// |              member as empty.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"

#include <limits>

namespace updraft::uds
{

class ProgramJson
{
public:
    // Reading follows the Qt reader it replaced: a missing or mistyped member is the type's empty value (or the
    // default).
    static std::string str(const base::Json& v) { return v.asString(); }

    static std::vector<std::string> strs(const base::Json& v);

    static int num(const base::Json& v, int def = 0)
    {
        const auto number = v.integer();

        return number && *number >= std::numeric_limits<int>::min() && *number <= std::numeric_limits<int>::max()
                   ? int(*number)
                   : def;
    }

    static base::Json strArray(const std::vector<std::string>& v);
};

} // namespace updraft::uds
