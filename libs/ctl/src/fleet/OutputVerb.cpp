#include "OutputVerb.h"

#include "fleet/OutputFollower.h"
#include "SealedCommand.h"

#include <iostream>
#include <string>

int OutputVerb::run() const
{
    const std::string id = m_p.value("command");
    const std::string log = m_p.value("log");
    const auto machines = m_p.values("machine");

    if (id.empty() == log.empty() || machines.size() != 1)
    {
        std::cerr << "error: output needs --command ID or --log ID, and one --machine ID\n";
        return kUsage;
    }

    std::string why;
    const auto reader = SealedCommand::reader(m_p, &why);

    if (!reader)
    {
        std::cerr << "error: " << why << "\n";
        return kUsage;
    }

    const OutputFollower follower(m_admin);
    const int rc = follower.follow(id, log, machines[0], m_p.isSet("follow") ? OutputFollower::kForever : 0,
                                   reader.get(), !id.empty() && follower.automatic(id, *reader));

    return rc == OutputFollower::kPending ? kFail : rc;
}
