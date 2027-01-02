// +--------------------------------------------------------------------------------------------------+
// | File:        PoolRecord.h                                                                        |
// | Description: Everything known of the pools and their VMs, as it is kept on the disk.             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/build_pool/BuildVm.h"
#include "updraft/build_pool/Export.h"
#include "updraft/build_pool/PoolState.h"

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::build_pool
{

// Everything known of the pools and their VMs, as it is kept on the disk.
struct UPDRAFT_BUILD_POOL_EXPORT PoolRecord
{
    std::vector<BuildVm> vms;
    std::map<std::string, PoolState> pools;

    std::string toJson() const;
    // nullopt: it can't be read whole. Then nothing may be made or deleted by it.
    static std::optional<PoolRecord> fromJson(std::string_view text);

    BuildVm* find(const std::string& name);
    int countIn(const std::string& pool) const; // VMs that are or may be on the host

    static base::Json write(const BuildVm& vm);
    static base::Json write(const PoolState& state);
    static std::optional<BuildVm> readVm(const base::Json& json);
    static PoolState readState(const base::Json& json);
};

} // namespace updraft::build_pool
