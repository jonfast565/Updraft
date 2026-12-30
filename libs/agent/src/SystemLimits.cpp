#include "updraft/agent/SystemLimits.h"

#include <vector>

namespace updraft::agent
{

fleet::Abilities SystemLimits::of(base::Os os)
{
    using base::Os;
    using fleet::CommandAction;

    struct Row
    {
        Os os;
        std::vector<CommandAction> never;
    };

    static const std::vector<Row> kRows
    {
        {
            Os::Windows,
            { CommandAction::Netboot }
        },
        {
            Os::Haiku,
            { CommandAction::Netboot, CommandAction::Vm, CommandAction::Manage, CommandAction::LocalAccount }
        }
    };

    fleet::Abilities out;

    for (const Row& row : kRows)
    {
        if (row.os != os)
        {
            continue;
        }

        for (const CommandAction a : row.never)
        {
            out.lack(a, fleet::Abilities::Why::System);
        }
    }

    return out;
}

} // namespace updraft::agent
