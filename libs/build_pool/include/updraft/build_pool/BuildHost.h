// +--------------------------------------------------------------------------------------------------+
// | File:        BuildHost.h                                                                         |
// | Description: Where build VMs run.                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/build_pool/Export.h"
#include "updraft/build_pool/PoolSettings.h"

#include <cstdint>
#include <string>

namespace updraft::build_pool
{

// Where build VMs run. Every call may take a while, and "I don't know" is always an answer of its own.
class UPDRAFT_BUILD_POOL_EXPORT BuildHost
{
public:
    enum class Power
    {
        Unknown,
        Gone, // the host was asked, and has no such VM
        Off,
        On
    };

    struct Found
    {
        Power power = Power::Unknown;
        std::string id; // "" = not to be told from others for certain yet
    };

    virtual ~BuildHost() = default;
    // The one VM of this name in the agent's own part of the host. Two of one name are Unknown.
    virtual Found find(const std::string& name) = 0;
    virtual Power power(const std::string& id) = 0;
    // A linked copy of the pool's template with its CPUs, memory and network, off; "" and *why when it failed.
    virtual std::string copy(const std::string& name, const PoolSettings& pool, std::string* why) = 0;
    virtual std::string start(const std::string& id) = 0;                                 // "" or why not, as all below
    virtual std::string remove(const std::string& id) = 0;                                // also while it runs
    virtual bool answers(const std::string& id) = 0;                                      // its guest agent
    virtual std::string give(const std::string& id, const std::string& registration) = 0; // to the service in the VM
    virtual std::int64_t freeGib() = 0; // where new VMs go; -1 = the host gives no answer
};

} // namespace updraft::build_pool
