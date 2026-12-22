#pragma once
#include "updraft/fleet/Wake.h"

#include <string>
#include <vector>

namespace updraft::fleet {

// Which machine sends which Wake-on-LAN packets, worked out from the fleet server's answer to GET /admin/wake. The console
// and updraftctl sign one command for each Send; the server only said what machines reported about themselves.
struct UPDRAFT_FLEET_EXPORT WakePlan {
    struct Send {
        std::string network, sender, senderName;   // the machine that sends, online and on that network
        Wake wake;
        std::vector<std::string> machines;         // whom it is for
    };
    struct Missing {
        std::string machine, name, why;            // "Lobby PC", "has not reported how to wake it (report.wake)"
    };
    std::vector<Send> sends;
    std::vector<Missing> missing;

    // False when the answer is not one.
    static bool read(const base::Json &answer, WakePlan *out);

private:
    void add(const base::Json &machine);
};

} // namespace updraft::fleet
