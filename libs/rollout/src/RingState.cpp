#include "updraft/rollout/RingState.h"

namespace updraft::rollout
{

std::string RingState::stateText() const
{
    switch (state)
    {
    case State::Planned:
        return "Not approved";
    case State::Next:
        return "Next";
    case State::Waiting:
        return "Waiting";
    case State::Soaking:
        return "Soaking";
    case State::Passed:
        return "Passed";
    case State::Halted:
        return "Halted";
    }

    return {};
}

} // namespace updraft::rollout
