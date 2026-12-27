#include "updraft/rollout/Verdict.h"

#include "updraft/rollout/Phase.h"

#include <cstddef>

namespace updraft::rollout
{

std::vector<int> Verdict::failures() const
{
    std::vector<int> out;

    for (int i = 0; i <= current; ++i)
    {
        out.push_back(rings[std::size_t(i)].failed);
    }

    return out;
}

std::string Verdict::phaseName() const
{
    switch (phase)
    {
    case Phase::Ready:
        return "ready";
    case Phase::Waiting:
        return "waiting";
    case Phase::Soaking:
        return "soaking";
    case Phase::Halted:
        return "halted";
    case Phase::Done:
        return "done";
    }

    return {};
}

std::string Verdict::phaseText() const
{
    switch (phase)
    {
    case Phase::Ready:
        return current < 0 ? "Not started" : "Ready for ring " + std::to_string(next + 1);
    case Phase::Waiting:
        return "Waiting for results";
    case Phase::Soaking:
        return "Soaking";
    case Phase::Halted:
        return "Halted";
    case Phase::Done:
        return "Done";
    }

    return {};
}

} // namespace updraft::rollout
