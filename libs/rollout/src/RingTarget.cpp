#include "updraft/rollout/RingTarget.h"

#include "updraft/base/Text.h"

#include <cctype>

namespace updraft::rollout
{

using base::Text;

std::string RingTarget::text() const
{
    if (!groups.empty())
    {
        return (groups.size() == 1 ? "Group: " : "Groups: ") + Text::join(groups, ", ");
    }

    return everyone() ? "Everyone" : std::to_string(percent) + "%";
}

} // namespace updraft::rollout
