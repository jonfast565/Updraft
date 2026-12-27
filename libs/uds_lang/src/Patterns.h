// +--------------------------------------------------------------------------------------------------+
// | File:        Patterns.h                                                                          |
// | Description: The script's fixed-shape values, as the regular expressions the compiler has always |
// |              used.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Regex.h"

#include <cstdlib>

namespace updraft::uds
{

// The script's fixed-shape values, as the regular expressions the compiler has always used.
class Patterns
{
public:
    static const base::Regex& get(const char* pattern);

    static bool matches(const char* pattern, std::string_view s) { return get(pattern).matchesWhole(s); }
};

} // namespace updraft::uds
