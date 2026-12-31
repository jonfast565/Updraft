// +--------------------------------------------------------------------------------------------------+
// | File:        RingSender.h                                                                        |
// | Description: Approves the next ring of a rollout for a person: looks at the machines once more,  |
// |              approves, then publishes the policy or sends the commands.                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PolicyRelease.h"
#include "RolloutPart.h"
#include "updraft/publish/RingResult.h"

#include <QString>

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

namespace updraft::fleet_ui
{

// Approves the next ring of a rollout for a person: looks at the machines once more, approves, then publishes the
// policy or sends the commands.
class RingSender : public RolloutPart
{
public:
    RingSender(RolloutHost& host, PolicyRelease& release)
        : RolloutPart(host),
          m_release(release)
    {}

    void approve(const QString& id, const RolloutPlans::Decision& d);

private:
    using Seen = std::function<void(const rollout::Observation& o, const rollout::Inventory& inv)>;

    void look(const rollout::Plan& plan, const RolloutPlans::Decision& d);
    void lookAgain(const rollout::Plan& p,
                   Seen then); // machines and reports, fetched now rather than from the last poll
    void approveSeen(rollout::Plan plan, const RolloutPlans::Decision& decision,
                     const rollout::Observation& observation, const rollout::Inventory& inventory,
                     const base::Json& commands);
    void publishByServer(const QString& id, const std::string& file, const publish::PolicyFile& before,
                         const publish::RingResult& result);
    void completeHere(const QString& id, const rollout::Plan& plan, publish::RingResult result);
    void sendNext(rollout::Plan plan, std::vector<std::string> envelopes, std::size_t at, std::vector<std::string> lost,
                  QString problem);

    PolicyRelease& m_release;
};

} // namespace updraft::fleet_ui
