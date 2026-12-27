// +--------------------------------------------------------------------------------------------------+
// | File:        FileRef.h                                                                           |
// | Description: A file the boot server already holds in its downloads folder (brought there by a    |
// |              fetch), named and pinned by hash.                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Export.h"

#include <string>

namespace updraft::fleet
{

// A file the boot server already holds in its downloads folder (brought there by a fetch), named and pinned by hash.
struct UPDRAFT_FLEET_EXPORT FileRef
{
    std::string name;   // a bare file name (Fetch::validName)
    std::string sha256; // lower-case hex

    bool empty() const { return name.empty() && sha256.empty(); }
};

} // namespace updraft::fleet
