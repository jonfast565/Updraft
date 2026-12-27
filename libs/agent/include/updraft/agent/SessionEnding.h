#pragma once
#include "updraft/agent/Export.h"

#include <string>

namespace updraft::agent
{

// How a live session ended: the outcome reported, and the words for the history.
struct UPDRAFT_AGENT_EXPORT SessionEnding
{
    const char *reason, *outcome, *words;

    bool applied() const { return std::string(outcome) == "applied"; }

    static const SessionEnding& of(const std::string& reason);
};

} // namespace updraft::agent
