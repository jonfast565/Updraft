// +--------------------------------------------------------------------------------------------------+
// | File:        Blocks.h                                                                            |
// | Description: Hands every block to `use` until the end, an error, or `use` has seen enough        |
// |              (false).                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/stuffit/Stream.h"

#include <functional>
#include <string_view>

namespace updraft::legacy
{

// Hands every block to `use` until the end, an error, or `use` has seen enough (false).
class Blocks
{
public:
    enum class End
    {
        All,
        Stopped,
        Error
    };

    static End each(Stream& in, const std::function<bool(std::string_view)>& use);
};

} // namespace updraft::legacy
