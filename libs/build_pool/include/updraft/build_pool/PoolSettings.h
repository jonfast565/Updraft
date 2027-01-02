// +--------------------------------------------------------------------------------------------------+
// | File:        PoolSettings.h                                                                      |
// | Description: One pool as a person approved it: everything its VMs may be and use.                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/build_pool/Export.h"

#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::build_pool
{

// One pool as a person approved it: everything its VMs may be and use. Nothing outside of these numbers is done without
// another approval.
struct UPDRAFT_BUILD_POOL_EXPORT PoolSettings
{
    std::string hypervisor = "proxmox";
    std::string templateName; // the owner's name for it, of vms.templates
    std::string network;      // likewise, of vms.networks
    int waiting = 1;          // VMs that are ready for a job
    int atOnce = 2;           // all of them together, those on their way in or out included
    int cpus = 2;
    int memoryMib = 4096;
    int maxMinutes = 120; // for one job
    std::string organization;
    std::string runnerGroup = "Default";
    std::vector<std::string> labels;

    bool operator==(const PoolSettings&) const = default;

    static constexpr int kMaxAtOnce = 32;
    static constexpr std::size_t kMaxPools = 8;

    static bool validName(std::string_view name); // a pool's: lower-case letters, digits, dashes; at most 16
    static bool validOrganization(std::string_view name);
    static bool validGroup(std::string_view name);
    static bool validLabel(std::string_view label);

    // vms.pools whole: nullopt and the reason when one thing in it is wrong.
    static std::optional<std::map<std::string, PoolSettings>> readAll(const base::Json& json, std::string* why);
    static std::optional<PoolSettings> read(const base::Json& json, std::string* why);
    base::Json toJson() const;

private:
    std::string readGitHub(const base::Json& json);

    static bool plain(char c);
    static bool onlyKnown(const base::Json& json, const std::set<std::string>& names, std::string* why);
};

} // namespace updraft::build_pool
