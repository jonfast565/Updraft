// +--------------------------------------------------------------------------------------------------+
// | File:        RingApproval.h                                                                      |
// | Description: Approves exactly one ring: the next one, now, with a key the caller loaded for it.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/BuiltCommand.h"
#include "updraft/fleet/CommandTarget.h"
#include "updraft/publish/Export.h"
#include "updraft/publish/PolicyChanges.h"
#include "updraft/publish/PolicyFile.h"
#include "updraft/publish/RingProposal.h"
#include "updraft/publish/RingResult.h"
#include "updraft/rollout/Inventory.h"
#include "updraft/rollout/Members.h"
#include "updraft/rollout/Observation.h"
#include "updraft/rollout/Plan.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace updraft::publish
{

class PolicyView;

// Approves exactly one ring: the next one, now, with a key the caller loaded for it. It asks the state machine first,
// so the console and updraftctl cannot approve past a halt or a soak unless a person gives a reason.
//
// Product versions go through the approved policy (a channel's rollout percentage, a pin per host group): it is what
// the agents hold themselves to at every check, while an install command would be undone by the next one. Scripts and
// package jobs run once, so they are commands naming the machines no earlier ring named.
class UPDRAFT_PUBLISH_EXPORT RingApproval
{
public:
    struct Request
    {
        std::string secretKey;
        std::string overrideReason;  // "" = only approve when the plan allows it
        std::int64_t lastSerial = 0; // the highest command serial the server has
        base::TimePoint localNow{};  // this computer's clock, for a command's dates
        const Trust& trust;          // what machines would refuse is not approved
        bool byServer =
            false; // version plans: no key here; `changes` goes to the server, and completed() takes its answer
        // Command plans: the machines of the proposal that the person saw. The list comes from the server, so with any
        // other nothing is approved.
        std::vector<std::string> seen = {};
        // Scripts: seals one for the machines it names, or says why it can't. Nothing is approved without it.
        std::function<fleet::BuiltCommand(fleet::Command)> seal = {};
    };

    static constexpr std::size_t kMachinesPerCommand = 200; // what fits a command next to its other fields

    static RingProposal propose(const rollout::Plan& p, const rollout::Observation& o, const rollout::Inventory& inv,
                                const std::optional<PolicyFile>& policy);
    static RingResult approve(const rollout::Plan& p, const rollout::Observation& o, const rollout::Inventory& inv,
                              const std::optional<PolicyFile>& policy, const Request& r);
    static void completed(RingResult* r, const PolicyFile& policy);
    // Whether `policy` carries the newest approved ring of a version plan, so somebody built on it.
    static bool carries(const PolicyFile& policy, const rollout::Plan& p);
    // The lasting way back for a version: its recall, as `updraftctl policy recall` makes it, and in the same edit the
    // plan's host-group pins come out. Agents don't move a machine whose own pin names a recalled version.
    static std::optional<PolicyFile> recall(const PolicyFile& current, const rollout::Plan& p,
                                            std::string_view secretKey, const Trust& trust, std::string* why,
                                            std::vector<std::string>* warnings = nullptr);
    static PolicyChanges
    recallOf(const PolicyFile& current,
             const rollout::Plan& p); // the same as changes; none when the file is not valid, or it is done already

private:
    static std::string reachText(const rollout::Members::Reach& r);
    static int newerMachines(const rollout::VersionChange& v, const rollout::Inventory& inv);
    static int elsewhere(const rollout::VersionChange& v, const std::vector<std::string>& groups,
                         const rollout::Inventory& inv);

    static std::string policyProblem(const rollout::Plan& plan, int ring, const std::string& json,
                                     const rollout::Inventory& inventory);
    // The parts of it: what stands in the way of the ring's groups, and of its percentage.
    static std::string groupsProblem(const rollout::Plan& plan, int ring, const PolicyView& now,
                                     const rollout::Inventory& inventory);
    static std::string percentProblem(const rollout::Plan& plan, int ring, const PolicyView& now);
    static std::string mayEdit(const PolicyFile& f, std::string_view secretKey, const Trust& trust, bool byServer);
    static std::optional<PolicyFile> apply(const PolicyFile& policy, const PolicyChanges& changes,
                                           std::string_view secretKey, std::string* why,
                                           std::vector<std::string>* warnings);
    static bool approvePolicy(int ring, const PolicyFile& policy, const rollout::Inventory& inv, const Request& r,
                              RingResult* out);
    static fleet::BuiltCommand buildFor(const rollout::CommandChange& change, const fleet::CommandTarget& target,
                                        std::int64_t lastSerial, const Request& r);
    static bool approveCommands(const std::vector<std::string>& machines, const Request& r, RingResult* out);
};

} // namespace updraft::publish
