// +--------------------------------------------------------------------------------------------------+
// | File:        ReleaseDesk.h                                                                       |
// | Description: What the policy wants of each product here, and when: it queues a release, or holds |
// |              it until its time has come or a person said yes.                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/agent_config/ProductConfig.h"
#include "updraft/agent_install/InstallSpec.h"
#include "updraft/agent_install/PendingRelease.h"
#include "updraft/base/Time.h"
#include "updraft/io/Scheduler.h"
#include "updraft/io/Timer.h"
#include "updraft/model/GoingBack.h"
#include "updraft/model/InstallGate.h"
#include "updraft/model/Policy.h"
#include "updraft/model/PolicyTarget.h"

#include <map>
#include <optional>
#include <set>
#include <string>

namespace updraft
{

class StateDb;

} // namespace updraft

namespace updraft::agent
{

struct AgentConfig;
class InstallDesk;
class PolicyDesk;
class ReleaseHost;
class TrustKeeper;

// What the policy wants of each product here, and when: it queues a release, or holds it until its time has come or a
// person said yes.
class UPDRAFT_AGENT_EXPORT ReleaseDesk
{
public:
    // What it works with; all of it belongs to the agent.
    struct Around
    {
        const AgentConfig& config;
        StateDb& db;
        const TrustKeeper& trust;
        const PolicyDesk& policy;
        InstallDesk& installs;
        io::Scheduler& scheduler;
    };

    ReleaseDesk(const Around& around, ReleaseHost& host);

    void start(); // something may have been waiting for a time when the agent last stopped
    void apply(const Policy& policy, const std::string& deferral, bool blocked); // blocked: no downloads now
    void arm(); // for the next time something may be installed

    // Ask-before-install: "now" installs at once, "window" at the next maintenance window, or a date and time.
    bool approve(const std::string& product, const std::string& version, const std::string& when, std::string* err);
    bool skip(const std::string& product, const std::string& version, std::string* err); // never this version

    PendingRelease pending(const std::string& product) const; // the release that waits (empty = none)
    void hold(const std::string& product, const PendingRelease& p);
    std::string installMode(const std::string& product) const; // auto | ask | ...

    // Why a release may not be installed yet ("" = go ahead), and until when if that is known. In this order:
    //   1. the publisher's schedule (install_at / host-group schedule) is a floor: nothing installs before it;
    //   2. in ask / download-only mode, approval (or the policy's force_after_hours running out);
    //   3. a time the user chose;
    //   4. otherwise the admin's install_schedule, else the maintenance window.
    InstallGate::Result gate(const std::string& product, const PendingRelease& p) const;

    ResolveContext context(const ProductConfig& pc) const;
    // What the policy has for it, unless that takes this machine back without a person's word (StepBack.h).
    Resolution resolved(const Policy& policy, const ResolveContext& ctx) const;
    GoingBack goingBack(const Policy& policy) const;
    // The job that brings `product` to `version`, "" when the policy doesn't want that (any more).
    std::string kindNow(const Policy& policy, const ProductConfig& product, const std::string& version) const;

    // From the last time the policy was applied.
    const Resolution* resolution(const std::string& product) const; // null: none
    PolicyTarget target(const std::string& product) const;
    bool isTarget(const std::string& product, const std::string& version) const;
    void drop(const std::string& product); // it is being removed: the policy's answer is void

private:
    static std::string jobKind(const Resolution& res); // install, update, rollback or "" for the policy's answer
    bool scheduleTarget(const ProductConfig& pc, const Resolution& res, const PolicyTarget& ti,
                        const std::string& deferral, bool blocked, std::set<std::string>& wanted);
    bool releaseHeld(const std::string& product, const std::string& v, const PolicyTarget& ti, InstallSpec& spec);
    void scheduleFetchAhead(const ProductConfig& pc, const std::optional<PolicyTarget::Ahead>& pre, bool blocked,
                            bool enqueued, std::set<std::string>& wanted);
    void releaseUnwanted(const std::string& product, const std::set<std::string>& wanted);
    bool approveNow(const std::string& product, const std::string& v, PendingRelease p, std::string* err);
    bool approveForWindow(const std::string& product, const std::string& v, PendingRelease p, std::string* err);
    bool approveAt(const std::string& product, const std::string& v, PendingRelease p, base::TimePoint at,
                   std::string* err);
    base::TimePoint publisherNext(const std::string& product,
                                  base::TimePoint now) const; // the publisher's floor for the product, or now
    void noteGate(const std::string& product, PendingRelease p, const InstallGate::Result& g);

    const AgentConfig& m_config;
    StateDb& m_db;
    const TrustKeeper& m_trust;
    const PolicyDesk& m_policy;
    InstallDesk& m_installs;
    ReleaseHost& m_host;
    io::Timer m_timer; // fires when a held release becomes installable (a schedule, a window)
    std::map<std::string, PolicyTarget> m_targets;
    std::map<std::string, Resolution> m_resolutions;
    bool m_started = false;
};

} // namespace updraft::agent
