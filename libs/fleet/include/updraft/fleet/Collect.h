// +--------------------------------------------------------------------------------------------------+
// | File:        Collect.h                                                                           |
// | Description: Which files to send back, and pictures of which VMs' screens.                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet/Export.h"

#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet
{

// Which files to send back, and pictures of which VMs' screens. The command only names entries of the machine owner's
// own list (collect.entries), never a path; the files are sealed to those who signed it, so the server that passes them
// on cannot read them.
struct UPDRAFT_FLEET_EXPORT Collect
{
    static constexpr std::size_t kMaxNames = 16;
    static constexpr const char* kPictures = "vm-screens"; // the pictures' folder in the archive
    std::vector<std::string> names;
    std::vector<std::string> vms = {}; // VMs the agent made; names and vms are 1 to 16 together

    std::string describe() const; // "nginx, the screen of lab01"
    static bool validName(std::string_view name);
    static bool read(const base::Json& o, Collect* out, std::string* why);
    static base::Json toJson(const Collect& c);

    static bool refuse(std::string* why, const char* text);
    static bool readNames(const base::Json& list, bool (*valid)(std::string_view), std::vector<std::string>* out);
};

} // namespace updraft::fleet
