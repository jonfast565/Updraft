#include "updraft/results/RingCount.h"

namespace updraft::results
{

std::string RingCount::text() const
{
    const std::string wait =
        !waitingKnown ? "waiting not known" : (waitingEstimate ? "about " : "") + std::to_string(waiting) + " waiting";

    return name + ": " + std::to_string(healthy) + " healthy, " + std::to_string(failed) + " failed, " +
           std::to_string(refused) + " refused, " + wait;
}

} // namespace updraft::results
