#include "updraft/fleet/ApprovedBy.h"

#include "updraft/fleet/Approver.h"

#include <cstddef>

namespace updraft::fleet
{

std::vector<std::string> ApprovedBy::keys() const
{
    std::vector<std::string> all;

    for (const Approver& s : approvers)
    {
        if (!s.key.empty())
        {
            all.push_back(s.key);
        }
    }

    return all;
}

std::string ApprovedBy::describe() const
{
    if (approvers.empty())
    {
        return "an unknown approver"; // nothing was verified: never a claim that something was
    }

    std::string text = approvers.front().name();

    for (std::size_t i = 1; i < approvers.size(); ++i)
    {
        text += (i + 1 == approvers.size() ? " and " : ", ") + approvers[i].name();
    }

    return text;
}

} // namespace updraft::fleet
