#include "updraft/agent/SessionEnding.h"

#include <algorithm>
#include <iterator>

namespace updraft::agent
{

namespace
{

const SessionEnding kEndings[] =
{
    {
        "exited",
        "applied",
        "the shell ended"
    },
    {
        "ended-by-viewer",
        "applied",
        "the operator closed it"
    },
    {
        "ended-here",
        "applied",
        "the agent stopped"
    },
    {
        "expired",
        "applied",
        "its time was up"
    },
    {
        "disconnected",
        "failed",
        "the connection was lost"
    },
    {
        "timeout",
        "failed",
        "the operator's console stopped answering"
    },
    {
        "no-viewer",
        "failed",
        "the operator's console never joined"
    },
    {
        "not-compared",
        "failed",
        "the operator did not confirm this machine's key"
    },
    {
        "start",
        "failed",
        "the shell could not be started"
    },
    {
        "tampered",
        "failed",
        "the connection was tampered with"
    },
    {
        "protocol",
        "failed",
        "the operator's console sent something invalid"
    },
};

} // namespace

const SessionEnding& SessionEnding::of(const std::string& reason)
{
    static const SessionEnding other{ "failed", "failed", "something went wrong" };
    const auto it = std::find_if(std::begin(kEndings), std::end(kEndings),
                                 [&](const SessionEnding& e)
                                 {
                                     return reason == e.reason;
                                 });
    return it == std::end(kEndings) ? other : *it;
}

} // namespace updraft::agent
