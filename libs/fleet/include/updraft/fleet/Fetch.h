// +--------------------------------------------------------------------------------------------------+
// | File:        Fetch.h                                                                             |
// | Description: A file to download into the agent's downloads folder (an ISO, a disk image).        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Export.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace updraft::fleet
{

// A file to download into the agent's downloads folder (an ISO, a disk image). The signed hash and size are the file's
// identity: the host only serves the bytes. The agent chooses the folder; the command names only the file.
struct UPDRAFT_FLEET_EXPORT Fetch
{
    static constexpr std::int64_t kMaxSize = std::int64_t(64) << 30; // 64 GiB
    std::string name;   // a bare file name: letters, digits, . _ + -, not starting with a dot
    std::string url;    // https, or http to this machine (a local mirror); no credentials or fragment
    std::string sha256; // lower-case hex
    std::int64_t size = 0;

    static bool validName(std::string_view name);
    static bool validUrl(std::string_view url);
};

} // namespace updraft::fleet
