// +--------------------------------------------------------------------------------------------------+
// | File:        OwnUpdateWay.h                                                                      |
// | Description: The agent's own update: updraft-swap does it, and needs the way back first when it  |
// |              is a .deb.                                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "InstallWay.h"
#include "updraft/agent_install/ApprovedPackage.h"
#include "updraft/agent_install/OwnDebs.h"
#include "updraft/swap/SwapPlan.h"

#include <string>

namespace updraft::agent
{

// The agent's own update: updraft-swap does it, and needs the way back first when it is a .deb.
class OwnUpdateWay : public InstallWay
{
public:
    explicit OwnUpdateWay(const Tools& tools);
    void start(InstallJob& j) override;
    void fetched(InstallJob& job) override;
    void fetchFailed(InstallJob& job, const std::string& why) override;

    std::string stopRefusal(const InstallJob& j) const override { return changesSomething(j) ? "not-stoppable" : ""; }

private:
    void phaseWayBack(InstallJob& j);
    void downloadWayBack(InstallJob& j, const ApprovedPackage::Found& found);
    void noWayBack(const std::string& why);
    void handOff(InstallJob& j);
    selfswap::SwapPlan swapPlan(const InstallJob& j) const;

    OwnDebs m_ownDebs;
};

} // namespace updraft::agent
