// +--------------------------------------------------------------------------------------------------+
// | File:        SoftwareSide.h                                                                      |
// | Description: The agent as the classes of its software see it.                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "fleet/FleetLink.h"
#include "fleet/FleetSide.h"
#include "InstallOrders.h"
#include "Rounds.h"
#include "software/SoftwareHost.h"
#include "updraft/agent/TrustKeeper.h"
#include "updraft/agent_install/InstallDesk.h"

#include <memory>

namespace updraft::agent
{

// The agent as the classes of its software see it.
class SoftwareSide : public SoftwareHost
{
public:
    struct Around
    {
        TrustKeeper& trust;
        Rounds& rounds;
        FleetSide& fleet;
        const std::unique_ptr<InstallOrders>& orders;
        const std::unique_ptr<InstallDesk>& installs;
    };

    explicit SoftwareSide(const Around& around)
        : m_around(around)
    {}

    bool paused() const override { return m_around.rounds.paused(); }

    std::string deferralReason() const override { return m_around.rounds.deferralReason(); }

    bool busy() const override { return m_around.rounds.busy(); }

    bool install(Chosen::By by, const std::string& product, const std::string& version, std::string* err) override
    {
        return m_around.orders->take(by, product, version, err);
    }

    bool enqueue(const InstallSpec& spec, std::string* err) override { return m_around.installs->enqueue(spec, err); }

    std::string machine() const override { return m_around.trust.machineHash(); }

    void send(const base::Json& record) override { m_around.fleet.link().queue(record); }

private:
    const Around m_around;
};

} // namespace updraft::agent
