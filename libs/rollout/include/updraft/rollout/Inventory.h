#pragma once
#include "updraft/rollout/Plan.h"
#include "updraft/base/Json.h"

#include <map>
#include <string>
#include <vector>

namespace updraft::rollout {

// The machines the fleet server knows, reduced to what a rollout needs (GET /admin/machines).
class UPDRAFT_ROLLOUT_EXPORT Inventory {
public:
    struct Product { std::string installed, channel; };
    struct UPDRAFT_ROLLOUT_EXPORT Machine {
        std::string id;                             // the reported (hashed) id, the one commands are addressed to
        bool offline = true;                        // Offline or NeverSeen; a Stale machine still counts by its last report
        std::vector<std::string> groups;
        std::map<std::string, Product> products;
        bool in(const std::vector<std::string> &names) const;
    };
    std::vector<Machine> machines;

    static Inventory fromJson(const base::Json &machines);   // the array under "machines"
    const Machine *find(const std::string &id) const;
};

// Who is in a ring.
//
// A percentage is always Rollout::bucket(...) < percent, the agents' own rule, so widening it only ever adds machines.
// Version plans leave the choice to the agents: they hash their raw machine id, which never leaves the machine, so the
// console can count those rings but not name them. Command plans are aimed by the console, which hashes the reported id
// with the plan's id; the same percentage therefore picks different machines in the two kinds of plan.
class UPDRAFT_ROLLOUT_EXPORT Members {
public:
    // Command plans: every machine of rings 0..ring, and the ones among them no command of this plan has named yet.
    static std::vector<std::string> through(const Plan &p, int ring, const Inventory &inv);
    static std::vector<std::string> added(const Plan &p, int ring, const Inventory &inv);
    static int bucket(const Plan &p, const std::string &machine);

    struct UPDRAFT_ROLLOUT_EXPORT Reach {
        int machines = 0;
        bool estimate = false;   // a policy percentage: only the agents know who is in it
        std::string text() const;   // "12", "about 40"
    };
    static Reach reachThrough(const Plan &p, int ring, const Inventory &inv);   // rings 0..ring together
    static Reach reachOf(const Plan &p, int ring, const Inventory &inv);        // what this ring adds
    // What to say before a plan starts: rings too small to ever be judged.
    static std::vector<std::string> warnings(const Plan &p, const Inventory &inv);
};

} // namespace updraft::rollout
