#pragma once
#include "updraft/rollout/Inventory.h"

namespace updraft::rollout {

// What one machine's latest report says about this rollout.
struct UPDRAFT_ROLLOUT_EXPORT Answer {
    enum class Outcome {
        Healthy,    // it reported success and still stands by it
        Failed,     // it failed, or went back
        Refused,    // its owner's settings said no: neither healthy nor failed
        Waiting,    // running, held, cancelled, offline, or something this version doesn't know
    };
    std::string machine;
    int ring = 0;
    Outcome outcome = Outcome::Waiting;
    base::TimePoint at{};
    std::string detail;     // a few words for a person: "health", "offline since", ...
};

// Everything the state machine judges by, at one moment of the fleet server's clock.
struct UPDRAFT_ROLLOUT_EXPORT Observation {
    base::TimePoint now{};
    std::int64_t mark = 0;                  // the server's last report: a ring signed now starts after it
    std::vector<Answer> answers;            // at most one per machine
    std::vector<int> reach;                 // per signed ring; -1 when nobody can know (an earlier policy percentage)
    bool reachEstimate = false;             // the newest ring's reach is a guess
    int already = 0;                        // machines on the version that reported no install: no evidence either way
    std::vector<std::string> known;         // command plans: the ids the server has
};

// Turns the server's GET /admin/rollout answer into an Observation. Reported facts only; anything unknown is Waiting.
class UPDRAFT_ROLLOUT_EXPORT Evidence {
public:
    static std::string path(const Plan &p);   // what to GET
    static std::optional<Observation> read(const Plan &p, const base::Json &reply, const Inventory &inv, std::string *why = nullptr);

private:
    static Answer versionAnswer(const Plan &p, const base::Json &r, const Inventory &inv);
    static Answer commandAnswer(const Plan &p, const base::Json &r, const Inventory &inv);
    static void versionReach(const Plan &p, const Inventory &inv, Observation *o);
};

} // namespace updraft::rollout
