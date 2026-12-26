#pragma once
#include "updraft/boot_net/Export.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::boot_net {

// What a Mac program loads when it starts. A program that root runs must bring nothing from a folder other people can change, and the
// program's own file is all that a copy protects.
class UPDRAFT_BOOT_NET_EXPORT MachO {
public:
    // Every library that any of its architectures loads, as it is written there; nullopt when this is no 64-bit Mac program.
    static std::optional<std::vector<std::string>> libraries(std::string_view program);
    // "" when it loads only the system's own, else why it must not run as root.
    static std::string foreign(std::string_view program);
};

} // namespace updraft::boot_net
