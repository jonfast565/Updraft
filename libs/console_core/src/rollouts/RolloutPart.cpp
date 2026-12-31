#include "RolloutPart.h"

#include "updraft/publish/RingApproval.h"
#include "updraft/publish/WayBack.h"

namespace updraft::fleet_ui
{

using publish::PolicyFile;
using publish::RingApproval;
using rollout::Plan;

bool RolloutPart::publishes(const Plan& p) const
{
    const Publishing* publishing = m_host.publishing();

    return publishing && publishing->on() && p.version;
}

bool RolloutPart::byServer(const Plan& p) const
{
    return publishes(p) && m_host.publishing()->byServer();
}

std::vector<std::string> RolloutPart::wayBack(const PolicyFile& policy, const Plan& p)
{
    return p.version ? publish::WayBack::targets(policy.json, RingApproval::recallOf(policy, p), p.version->product,
                                                 p.version->version)
                     : std::vector<std::string>();
}

} // namespace updraft::fleet_ui
