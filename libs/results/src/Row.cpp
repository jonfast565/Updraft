#include "updraft/results/Row.h"

#include "StateName.h"
#include "TextName.h"
#include "updraft/base/Text.h"
#include "updraft/results/RefusalWords.h"

namespace updraft::results
{

using base::Text;
using State = Row::State;

namespace
{

const StateName kStates[] =
{
    {
        State::Succeeded,
        "succeeded",
        "Succeeded"
    },
    {
        State::Failed,
        "failed",
        "Failed"
    },
    {
        State::Refused,
        "refused",
        "Refused"
    },
    {
        State::Unconfirmed,
        "unconfirmed",
        "Unconfirmed"
    },
    {
        State::Running,
        "running",
        "Running"
    },
    {
        State::Queued,
        "queued",
        "Queued"
    },
    {
        State::Paused,
        "paused",
        "Paused"
    },
    {
        State::NoAnswer,
        "no-answer",
        "No answer"
    },
};

const TextName kTexts[] =
{
    {
        Row::Text::None,
        "none",
        ""
    },
    {
        Row::Text::Empty,
        "empty",
        "It printed nothing."
    },
    {
        Row::Text::Complete,
        "complete",
        ""
    },
    {
        Row::Text::Truncated,
        "truncated",
        "Cut short: it printed more than its agent or the server keeps."
    },
    {
        Row::Text::Incomplete,
        "incomplete",
        "Not all of its output reached the server."
    },
    {
        Row::Text::Removed,
        "removed",
        "Its output was removed from the server (retention)."
    },
    {
        Row::Text::LogsOff,
        "logs-off",
        "No log: report.install_logs is off on this machine."
    },
    {
        Row::Text::Pending,
        "pending",
        "Not finished: its output so far is not included."
    },
    {
        Row::Text::Fetching,
        "fetching",
        "Its output is still being fetched."
    },
    {
        Row::Text::NotFetched,
        "not-fetched",
        "Its output could not be fetched."
    },
    {
        Row::Text::Sealed,
        "sealed",
        "Encrypted. Only whoever approved the script can read it."
    },
    {
        Row::Text::Unchecked,
        "unchecked",
        "Encrypted; this computer can't tell yet whether the machine wrote it."
    },
    {
        Row::Text::Forged,
        "forged",
        "Encrypted, but part of what the server says did not come from the machine. That part is not shown."
    },
    {
        Row::Text::ServerOpened,
        "opened-by-server",
        "Opened by the fleet server, which could have changed it."
    },
    {
        Row::Text::ServerPart,
        "opened-by-server-part",
        "Opened by the fleet server, which could have changed it. Not all of it is here."
    },
    {
        Row::Text::Unproven,
        "unproven",
        "Not encrypted, and it can't be checked what was sent: this may not be from the machine."
    },
};

}

std::string Row::plural(std::int64_t n, const char* one)
{
    return std::to_string(n) + " " + one + (n == 1 ? "" : "s");
}

const std::vector<State>& Row::states()
{
    static const std::vector<State> all = []
    {
        std::vector<State> states;

        for (const StateName& s : kStates)
        {
            states.push_back(s.state);
        }

        return states;
    }();

    return all;
}

std::string Row::stateName(State s)
{
    for (const StateName& x : kStates)
    {
        if (x.state == s)
        {
            return x.name;
        }
    }

    return {};
}

std::string Row::stateLabel(State s)
{
    for (const StateName& x : kStates)
    {
        if (x.state == s)
        {
            return x.label;
        }
    }

    return {};
}

std::string Row::textName(Text t)
{
    for (const TextName& x : kTexts)
    {
        if (x.text == t)
        {
            return x.name;
        }
    }

    return {};
}

std::string Row::stateText() const
{
    if (state == State::Failed && exitCode && *exitCode != 0 && !timedOut)
    {
        return "Failed (exit code " + std::to_string(*exitCode) + ")";
    }

    return reason.empty()
               ? stateLabel(state)
               : stateLabel(state) + " (" + (state == State::Refused ? RefusalWords::of(reason) : reason) + ")";
}

std::string Row::textNote() const
{
    if (text == Text::Incomplete && printed > stored)
    {
        return "Not all of its output reached the server: " + std::to_string(stored) + " of " +
               plural(printed, "byte") + ".";
    }

    if (text == Text::ServerOpened && !hasText())
    {
        return "The fleet server says it printed nothing.";
    }

    for (const TextName& x : kTexts)
    {
        if (x.text == text)
        {
            return part ? std::string(x.note) + " Not all of it is here." : x.note;
        }
    }

    return {};
}

} // namespace updraft::results
