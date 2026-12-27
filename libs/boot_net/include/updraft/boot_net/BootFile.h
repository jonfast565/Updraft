// +--------------------------------------------------------------------------------------------------+
// | File:        BootFile.h                                                                          |
// | Description: A file beside others in one folder, pinned by hash.                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/boot_net/Export.h"

#include <string>
#include <string_view>

namespace updraft::boot_net
{

// A file beside others in one folder, pinned by hash.
struct UPDRAFT_BOOT_NET_EXPORT BootFile
{
    std::string name;   // a bare file name
    std::string sha256; // lower-case hex

    bool empty() const { return name.empty() && sha256.empty(); }

    bool operator==(const BootFile&) const = default;
    static bool validName(std::string_view name);
    static bool read(const base::Json& o, BootFile* out); // absent is fine and empty
};

} // namespace updraft::boot_net
