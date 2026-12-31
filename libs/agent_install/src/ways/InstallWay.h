// +--------------------------------------------------------------------------------------------------+
// | File:        InstallWay.h                                                                        |
// | Description: One way to change what is installed here: a package, a vendor's installer, a        |
// |              feature of Windows Installer, a removal, or the agent's own update.                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_install/InstallCourse.h"
#include "updraft/agent_install/InstallHost.h"
#include "updraft/agent_install/JobTeller.h"
#include "updraft/agent_install/PackageCache.h"
#include "updraft/agent_install/PackageFetch.h"
#include "updraft/agent_install/VendorInstalls.h"
#include "updraft/state/StateDb.h"

#include <string>

namespace updraft::agent
{

// One way to change what is installed here: a package, a vendor's installer, a feature of Windows Installer, a removal,
// or the agent's own update. The InstallDesk has gone through the phases before it and goes on after it, in the same
// order for all; InstallWays says which way a job takes.
class InstallWay
{
public:
    // What all of them work with.
    struct Tools
    {
        const AgentConfig& config;
        StateDb& db;
        InstallHost& host;
        InstallCourse& course;
        JobTeller& teller;
        PackageFetch& fetch;
        const VendorInstalls& vendors;
    };

    explicit InstallWay(const Tools& tools)
        : m_tools(tools)
    {}

    InstallWay(const InstallWay&) = delete;
    InstallWay& operator=(const InstallWay&) = delete;
    virtual ~InstallWay() = default;

    virtual bool needsRelease() const { return true; } // looked up, fetched and checked before start()

    virtual void start(InstallJob& job) = 0; // the install phase

    // "" when it can be stopped now, with everything put back.
    virtual std::string stopRefusal(const InstallJob&) const { return {}; }

    // What a way fetched by itself, in the middle of it.
    virtual void fetched(InstallJob&) {}

    virtual void fetchFailed(InstallJob&, const std::string& /*why*/) {}

protected:
    static bool changesSomething(const InstallJob& j) { return j.phase != "resolve" && j.phase != "download"; }

    PackageCache cache() const { return PackageCache(m_tools.config.stateDir + "/cache", m_tools.config.platform); }

    const Tools& m_tools;
};

} // namespace updraft::agent
