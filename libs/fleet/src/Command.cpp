#include "updraft/fleet/Command.h"

#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/fleet/CommandAction.h"
#include "updraft/model/SealedLetter.h"

#include <algorithm>
#include <cctype>

namespace updraft::fleet
{

bool Command::unusuallyLong() const
{
    if (const SessionGrant* grant = sessionGrant())
    {
        return grant->minutes > SessionGrant::kUsualMinutes;
    }

    return action == CommandAction::LocalAccount && localAccount.op == AccountChange::Op::Admin &&
           (localAccount.minutes.value_or(0) == 0 || *localAccount.minutes > AccountChange::kUsualMinutes);
}

bool Command::targets(const std::string& machineId, const std::vector<std::string>& groups) const
{
    const auto has = [](const std::vector<std::string>& v, const std::string& x)
    {
        return std::find(v.begin(), v.end(), x) != v.end();
    };

    if (allMachines || has(machines, machineId))
    {
        return true;
    }

    const auto matches = [&](const std::string& g)
    {
        return has(groups, g);
    };

    return std::any_of(hostGroups.begin(), hostGroups.end(), matches);
}

} // namespace updraft::fleet
