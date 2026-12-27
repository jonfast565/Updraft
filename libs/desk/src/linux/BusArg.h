// +--------------------------------------------------------------------------------------------------+
// | File:        BusArg.h                                                                            |
// | Description: The arguments of a call, in order, typed as D-Bus wants them.                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <dbus/dbus.h>
#include <cstdint>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace updraft::desk
{

// The arguments of a call, in order, typed as D-Bus wants them.
struct BusArg
{
    struct Path
    {
        std::string value;
    };

    using Option = std::variant<bool, std::int32_t, std::uint32_t, std::string>;
    using Options = std::vector<std::pair<std::string, Option>>; // a{sv}
    using Value = std::variant<std::string, Path, std::int32_t, std::uint32_t, double, Options>;
};

} // namespace updraft::desk
