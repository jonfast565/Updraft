#include "updraft/results/Summary.h"

#include "updraft/base/Text.h"
#include "updraft/results/Row.h"

namespace updraft::results
{

using base::Text;
using State = Row::State;

std::string Summary::outcomes() const
{
    std::vector<std::string> parts;

    for (const State s : Row::states())
    {
        if (count(s) > 0)
        {
            parts.push_back(std::to_string(count(s)) + " " + Text::lower(Row::stateLabel(s)));
        }
    }

    return parts.empty() ? "no machines" : Text::join(parts, ", ");
}

std::string Summary::progress() const
{
    if (machines == 0 && unnamed == 0)
    {
        return "No machine has answered yet";
    }

    if (complete())
    {
        return "All " + std::to_string(machines) + " finished: " + outcomes();
    }

    std::vector<std::string> parts{ std::to_string(finished) + " of " + std::to_string(machines) + " finished" };

    for (const State s : { State::Running, State::Queued, State::Paused, State::NoAnswer })
    {
        if (count(s) > 0)
        {
            parts.push_back(std::to_string(count(s)) + " " + Text::lower(Row::stateLabel(s)));
        }
    }

    if (unnamedUnknown)
    {
        parts.push_back("an unknown number waiting");
    }
    else if (unnamed > 0)
    {
        parts.push_back((unnamedEstimate ? "about " : "") + std::to_string(unnamed) + " more waiting");
    }

    return Text::join(parts, ", ");
}

} // namespace updraft::results
