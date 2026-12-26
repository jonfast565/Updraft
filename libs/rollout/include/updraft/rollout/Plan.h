#pragma once
#include "updraft/rollout/Export.h"
#include "updraft/base/Time.h"
#include "updraft/fleet/Command.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace updraft::rollout {

// Who a ring adds: a share of the machines, or some host groups. Rings are cumulative.
struct UPDRAFT_ROLLOUT_EXPORT RingTarget {
    int percent = 0;                    // 1..100, or 0 when the ring names groups
    std::vector<std::string> groups;
    bool everyone() const { return percent == 100; }
    std::string text() const;           // "5%", "Everyone", "Groups: lab, qa"
};

// When a ring counts as going wrong, and how many answers it takes to say anything at all.
struct UPDRAFT_ROLLOUT_EXPORT GuardRail {
    int maxFailurePercent = 10;         // of the machines that answered; more than this halts the rollout
    int minResults = 3;                 // fewer answers than this are not judged
};

struct UPDRAFT_ROLLOUT_EXPORT Ring {
    RingTarget target;
    int soakMinutes = 240;              // how long it must look healthy, counted from the answer that reached minResults
    GuardRail guard;
};

// A product version, rolled out through the signed policy.
struct UPDRAFT_ROLLOUT_EXPORT VersionChange {
    std::string product, version, channel = "stable";
    std::string policyFile;             // the local channels.json that each ring edits and signs
};

// A script or an OS packages job, rolled out as one signed command per ring.
struct UPDRAFT_ROLLOUT_EXPORT CommandChange {
    fleet::Command command;             // only action, script and packages are used
    int validForMinutes = 24 * 60;
    static bool allowed(fleet::CommandAction a) { return a == fleet::CommandAction::RunScript || a == fleet::CommandAction::Packages; }
};

// One signed command of a ring and the machines it names. Unconfirmed until the server is known to have it.
struct UPDRAFT_ROLLOUT_EXPORT Send {
    std::string command;
    std::vector<std::string> machines;
    bool confirmed = false;
};

// Why a ring was signed although the plan did not allow it. It accepts the failures seen so far and no others.
struct UPDRAFT_ROLLOUT_EXPORT Override {
    std::string reason;
    std::string phase;                  // what it overrode: halted, waiting or soaking
    std::vector<int> acceptedFailures;  // per ring signed before this one
};

struct UPDRAFT_ROLLOUT_EXPORT ApprovedRing {
    base::TimePoint at{};               // the fleet server's clock, like every time in a plan
    std::int64_t mark = 0;              // version plans: the server's last report when this ring was signed
    std::int64_t policySerial = 0;      // version plans: the policy that carried it
    std::vector<Send> sends;            // command plans; none when the ring added nobody
    std::optional<Override> override;
};

struct UPDRAFT_ROLLOUT_EXPORT Halt {
    base::TimePoint at{};
    int ring = 0;
    std::string reason;
};

struct UPDRAFT_ROLLOUT_EXPORT Event {
    base::TimePoint at{};
    std::string text;
};

// A staged rollout: what changes, the rings, and what has been signed so far.
class UPDRAFT_ROLLOUT_EXPORT Plan {
public:
    static constexpr int kMaxRings = 10;
    static constexpr int kMaxSoakMinutes = 30 * 24 * 60;
    static constexpr int kMaxEvents = 200;
    static constexpr int kMaxSends = 100;   // commands of one plan, all rings together

    std::string id;                     // "rollout-<16 hex>"; also the file name
    std::string name;
    std::string server;                 // the fleet server whose answers it is judged by
    std::int64_t revision = 0;          // raised at every save, so two editors cannot overwrite each other
    base::TimePoint created{};
    std::optional<VersionChange> version;   // exactly one of these two
    std::optional<CommandChange> command;
    std::vector<Ring> rings;
    std::vector<ApprovedRing> approvedRings;    // the first approvedRings.size() rings
    std::optional<Halt> halt;           // stays until an override signs the next ring
    std::optional<base::TimePoint> finished;
    std::vector<Event> events;

    static std::string newId();
    static std::string canonicalServer(std::string url);
    bool started() const { return !approvedRings.empty(); }
    std::string change() const;         // "acme-app 2.1.0 (stable)", "Run a sh script", "OS packages: install htop"
    std::string ringName(int i) const;  // "Ring 2 (25%)"
    std::vector<std::string> groupsThrough(int ring) const;   // every host group named by rings 0..ring
    int percentThrough(int ring) const;                       // the widest percentage among rings 0..ring
    std::vector<std::string> addressed() const;               // every machine a command of this plan named
    int ringOf(const std::string &command, const std::string &machine) const;   // -1 when this plan did not send it
    std::vector<std::string> commandIds() const;
    void confirm(const std::string &command);                 // the server has it
    void note(base::TimePoint at, std::string text);          // appends to events, dropping the oldest past kMaxEvents
    std::string ringProblem(int ring) const;   // of that one, "" when it makes sense after those before it
    std::string problem() const;        // "" when the rings and the change make sense, else why not
};

// The plan file. Reading takes the whole document or refuses it with a reason: unknown keys, wrong types and records
// that contradict each other included.
class UPDRAFT_ROLLOUT_EXPORT PlanCodec {
public:
    static constexpr int kFormat = 1;
    static constexpr std::size_t kMaxBytes = 16 * 1024 * 1024;
    static std::string encode(const Plan &p);
    static std::optional<Plan> decode(std::string_view text, std::string *why = nullptr);
    // "5%,soak=4h,max-failures=10%,min-results=3", "everyone", "group:lab+qa,soak=30m": one ring on a command line.
    static std::optional<Ring> ringFromText(std::string_view text, std::string *why = nullptr);
    static std::string ringToText(const Ring &r);   // the same form, every part written out
};

} // namespace updraft::rollout
