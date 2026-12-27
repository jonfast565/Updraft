// +--------------------------------------------------------------------------------------------------+
// | File:        ToText.h                                                                            |
// | Description: Turns any value of a database field into text.                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/db/Row.h"

#include <cstdlib>

namespace updraft::db
{

struct ToText
{
    std::string operator()(std::monostate) const { return {}; }

    std::string operator()(std::int64_t v) const { return std::to_string(v); }

    std::string operator()(double v) const { return std::to_string(v); }

    std::string operator()(const std::string& v) const { return v; }

    std::string operator()(const Blob& v) const { return std::string(v.begin(), v.end()); }
};

} // namespace updraft::db
