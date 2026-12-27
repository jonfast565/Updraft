// +--------------------------------------------------------------------------------------------------+
// | File:        RelayTicket.h                                                                       |
// | Description: The bearer token of one side of one session.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Export.h"

#include <string>
#include <string_view>

namespace updraft::fleet
{

// The bearer token of one side of one session. Both are made from keys only the server has: the machine gets its
// one with the answer to a report it signed, the console on request. So the tray app of an ordinary user gets nothing
// but that.
class UPDRAFT_FLEET_EXPORT RelayTicket
{
public:
    static std::string agent(std::string_view key, std::string_view session) { return make(key, "agent", session); }

    static std::string viewer(std::string_view viewerKey, std::string_view session)
    {
        return make(viewerKey, "viewer", session);
    }

private:
    static std::string make(std::string_view key, std::string_view role, std::string_view session);
};

} // namespace updraft::fleet
