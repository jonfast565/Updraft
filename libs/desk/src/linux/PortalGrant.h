// +--------------------------------------------------------------------------------------------------+
// | File:        PortalGrant.h                                                                       |
// | Description: What Start answered: {"streams": [[node, {...}], ...], "devices": n,                |
// |              "restore_token": "..."}.                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PortalStream.h"
#include "updraft/base/Json.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace updraft::desk
{

// What Start answered: {"streams": [[node, {...}], ...], "devices": n, "restore_token": "..."}.
struct PortalGrant
{
    std::vector<PortalStream> streams;
    std::uint32_t devices = 0;
    std::string restoreToken;
    static std::optional<PortalGrant> read(const base::Json& results, std::string* why);
};

} // namespace updraft::desk
