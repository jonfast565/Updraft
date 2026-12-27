// +--------------------------------------------------------------------------------------------------+
// | File:        Inventory.h                                                                         |
// | Description: The machines the fleet server knows, reduced to what a rollout needs (GET           |
// |              /admin/machines).                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/rollout/Export.h"

#include <map>
#include <string>
#include <vector>

namespace updraft::rollout
{

// The machines the fleet server knows, reduced to what a rollout needs (GET /admin/machines).
class UPDRAFT_ROLLOUT_EXPORT Inventory
{
public:
    struct Product
    {
        std::string installed;
        std::string channel;
    };

    struct UPDRAFT_ROLLOUT_EXPORT Machine
    {
        std::string id;      // the reported (hashed) id, the one commands are addressed to
        bool offline = true; // Offline or NeverSeen; a Stale machine still counts by its last report
        std::vector<std::string> groups;
        std::map<std::string, Product> products;
        bool in(const std::vector<std::string>& names) const;
    };

    std::vector<Machine> machines;

    static Inventory fromJson(const base::Json& machines); // the array under "machines"
    const Machine* find(const std::string& id) const;
};

} // namespace updraft::rollout
