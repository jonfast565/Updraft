// +--------------------------------------------------------------------------------------------------+
// | File:        Plan.h                                                                              |
// | Description: A staged rollout: what changes, the rings, and what has been signed so far.         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/rollout/ApprovedRing.h"
#include "updraft/rollout/CommandChange.h"
#include "updraft/rollout/Event.h"
#include "updraft/rollout/Export.h"
#include "updraft/rollout/Halt.h"
#include "updraft/rollout/Ring.h"
#include "updraft/rollout/VersionChange.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace updraft::rollout
{

// A staged rollout: what changes, the rings, and what has been signed so far.
class UPDRAFT_ROLLOUT_EXPORT Plan
{
public:
    static constexpr int kMaxRings = 10;
    static constexpr int kMaxSoakMinutes = 30 * 24 * 60;
    static constexpr int kMaxEvents = 200;
    static constexpr int kMaxSends = 100; // commands of one plan, all rings together

    std::string id; // "rollout-<16 hex>"; also the file name
    std::string name;
    std::string server;        // the fleet server whose answers it is judged by
    std::int64_t revision = 0; // raised at every save, so two editors cannot overwrite each other
    base::TimePoint created{};
    std::optional<VersionChange> version; // exactly one of these two
    std::optional<CommandChange> command;
    std::vector<Ring> rings;
    std::vector<ApprovedRing> approvedRings; // the first approvedRings.size() rings
    std::optional<Halt> halt;                // stays until an override signs the next ring
    std::optional<base::TimePoint> finished;
    std::vector<Event> events;

    static std::string newId();
    static std::string canonicalServer(std::string url);

    bool started() const { return !approvedRings.empty(); }

    std::string change() const;        // "acme-app 2.1.0 (stable)", "Run a sh script", "OS packages: install htop"
    std::string ringName(int i) const; // "Ring 2 (25%)"
    std::vector<std::string> groupsThrough(int ring) const; // every host group named by rings 0..ring
    int percentThrough(int ring) const;                     // the widest percentage among rings 0..ring
    std::vector<std::string> addressed() const;             // every machine a command of this plan named
    int ringOf(const std::string& commandId, const std::string& machine) const; // -1 when this plan did not send it
    std::vector<std::string> commandIds() const;
    void confirm(const std::string& command);        // the server has it
    void note(base::TimePoint at, std::string text); // appends to events, dropping the oldest past kMaxEvents
    std::string ringProblem(int ring) const;         // of that one, "" when it makes sense after those before it
    std::string problem() const;                     // "" when the rings and the change make sense, else why not
};

} // namespace updraft::rollout
