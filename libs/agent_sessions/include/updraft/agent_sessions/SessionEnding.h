// +--------------------------------------------------------------------------------------------------+
// | File:        SessionEnding.h                                                                     |
// | Description: How a live session ended: the outcome reported, and the words for the history.      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_sessions/Export.h"

#include <string>

namespace updraft::agent
{

// How a live session ended: the outcome reported, and the words for the history.
struct UPDRAFT_AGENT_SESSIONS_EXPORT SessionEnding
{
    const char* reason;
    const char* outcome;
    const char* words;

    bool applied() const { return std::string(outcome) == "applied"; }

    static const SessionEnding& of(const std::string& reason);
};

} // namespace updraft::agent
