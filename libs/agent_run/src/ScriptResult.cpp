#include "updraft/agent_run/ScriptResult.h"

#include <algorithm>

namespace updraft::agent
{

bool ScriptResult::checksPass() const
{
    const auto matches = [](const Check& c)
    {
        return c.pass;
    };

    return std::ranges::all_of(checks, matches);
}

std::string ScriptResult::outcome() const
{
    return code().empty() ? "applied" : "failed";
}

std::string ScriptResult::code() const
{
    if (!started)
    {
        return "start";
    }

    if (timedOut)
    {
        return "timeout";
    }

    if (cancelled)
    {
        return "cancelled";
    }

    if (crashed)
    {
        return "crash";
    }

    if (exitCode != 0)
    {
        return "exit";
    }

    return checksPass() ? std::string() : std::string("check");
}

} // namespace updraft::agent
