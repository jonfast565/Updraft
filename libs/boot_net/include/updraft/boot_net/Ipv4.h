// +--------------------------------------------------------------------------------------------------+
// | File:        Ipv4.h                                                                              |
// | Description: Dotted-quad IPv4 addresses as numbers, for the subnet checks.                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/boot_net/Export.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::boot_net
{

// Dotted-quad IPv4 addresses as numbers, for the subnet checks.
class UPDRAFT_BOOT_NET_EXPORT Ipv4
{
public:
    static std::optional<std::uint32_t> parse(std::string_view dotted);
    static std::string text(std::uint32_t address);
    static bool isNetmask(std::uint32_t mask); // contiguous ones, then zeros
    // The interface exists and carries this address (never on Windows, where the boot server does not run).
    static bool onInterface(const std::string& interfaceName, const std::string& address);
};

} // namespace updraft::boot_net
