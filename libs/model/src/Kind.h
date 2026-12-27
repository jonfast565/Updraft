// +--------------------------------------------------------------------------------------------------+
// | File:        Kind.h                                                                              |
// | Description: How the ids of one kind of system item begin, which setting they come from and what |
// |              they are called.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string_view>

namespace updraft
{

struct Kind
{
    std::string_view prefix;
    std::string_view path;
    std::string_view name;
};

} // namespace updraft
