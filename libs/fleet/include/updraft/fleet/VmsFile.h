// +--------------------------------------------------------------------------------------------------+
// | File:        VmsFile.h                                                                           |
// | Description: A file of virtual machines: {"vms": [...]} or the bare list.                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Export.h"
#include "updraft/fleet/Vms.h"

#include <cstddef>
#include <string>
#include <string_view>

namespace updraft::fleet
{

// A file of virtual machines: {"vms": [...]} or the bare list.
class UPDRAFT_FLEET_EXPORT VmsFile
{
public:
    static constexpr std::size_t kMaxBytes = 1 << 20;
    static bool read(const std::string& path, Vms* out, std::string* why);
    static bool parse(std::string_view json, Vms* out, std::string* why);
    static std::string text(const Vms& v);
};

} // namespace updraft::fleet
