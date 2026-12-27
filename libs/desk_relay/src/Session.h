// +--------------------------------------------------------------------------------------------------+
// | File:        Session.h                                                                           |
// | Description: One screen sharing session at the relay: the viewer's and the agent's side and      |
// |              whether they are paired.                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Side.h"
#include "updraft/base/Time.h"

#include <cstdlib>

namespace updraft::desk_relay
{

struct Session
{
    using SidePtr = std::shared_ptr<Side>;

    base::TimePoint until{};
    SidePtr sides[2];       // viewer, agent
    std::string goodbye[2]; // the client that left last: a request of it that comes late does not take the place again
    bool paired = false;
};

} // namespace updraft::desk_relay
