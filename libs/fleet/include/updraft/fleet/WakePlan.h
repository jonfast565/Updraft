// +--------------------------------------------------------------------------------------------------+
// | File:        WakePlan.h                                                                          |
// | Description: Which machine sends which Wake-on-LAN packets, worked out from the fleet server's   |
// |              answer to GET /admin/wake.                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Export.h"
#include "updraft/fleet/Wake.h"

#include <string>
#include <vector>

namespace updraft::fleet
{

// Which machine sends which Wake-on-LAN packets, worked out from the fleet server's answer to GET /admin/wake. The
// console and updraftctl sign one command for each Send; the server only said what machines reported about themselves.
struct UPDRAFT_FLEET_EXPORT WakePlan
{
    struct Send
    {
        // the machine that sends, online and on that network
        std::string network;
        std::string sender;
        std::string senderName;
        Wake wake;
        std::vector<std::string> machines; // whom it is for
    };

    struct Missing
    {
        // "Lobby PC", "has not reported how to wake it (report.wake)"
        std::string machine;
        std::string name;
        std::string why;
    };

    std::vector<Send> sends;
    std::vector<Missing> missing;

    // False when the answer is not one.
    static bool read(const base::Json& answer, WakePlan* out);

private:
    void add(const base::Json& machine);

    static std::string nameOf(const base::Json& m);
};

} // namespace updraft::fleet
