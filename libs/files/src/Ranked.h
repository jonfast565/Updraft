// +--------------------------------------------------------------------------------------------------+
// | File:        Ranked.h                                                                            |
// | Description: The class Ranked                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdint>
#include <string>

namespace updraft::files
{

struct Ranked
{
    std::uint32_t at = 0;
    bool file = false;
    std::int64_t number = 0;
    std::string kind;
    std::string name;
};

} // namespace updraft::files
