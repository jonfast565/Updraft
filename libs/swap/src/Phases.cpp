#include "updraft/swap/Phases.h"

#include "updraft/swap/Phase.h"

#include <map>
#include <span>
#include <vector>

namespace updraft::selfswap
{

namespace
{

const char* const kPhases[] =
{
    "planned", "waiting", "installing", "starting", "committed", "rollingBack", "rolledBack", "failed"
};

}

std::string Phases::name(Phase p)
{
    return kPhases[int(p)];
}

std::optional<Phase> Phases::parse(std::string_view s)
{
    for (int i = 0; i < int(std::size(kPhases)); ++i)
    {
        if (s == kPhases[i])
        {
            return Phase(i);
        }
    }

    return std::nullopt;
}

bool Phases::isTerminal(Phase p)
{
    return p == Phase::Committed || p == Phase::RolledBack || p == Phase::Failed;
}

} // namespace updraft::selfswap
