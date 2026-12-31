// +--------------------------------------------------------------------------------------------------+
// | File:        InstallDesk.h                                                                       |
// | Description: Installs, updates, rolls back and removes products, one job after the other:        |
// |              resolve -> download -> verify -> preflight -> install -> health check -> commit (or |
// |              automatic rollback).                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/ProductConfig.h"
#include "updraft/agent_install/Export.h"
#include "updraft/agent_install/InstallCourse.h"
#include "updraft/agent_install/InstallHost.h"
#include "updraft/agent_install/InstallJob.h"
#include "updraft/agent_install/InstallSpec.h"
#include "updraft/agent_install/JobTeller.h"
#include "updraft/agent_install/PackageCache.h"
#include "updraft/agent_install/PackageFetch.h"
#include "updraft/agent_install/ReleaseCheck.h"
#include "updraft/agent_install/Removal.h"
#include "updraft/agent_install/VendorInstalls.h"
#include "updraft/agent_install/WorkAnswer.h"
#include "updraft/agent_run/ExternalResult.h"
#include "updraft/base/Json.h"
#include "updraft/io/HttpClient.h"
#include "updraft/io/Scheduler.h"
#include "updraft/state/StateDb.h"
#include "updraft/uds/RunResult.h"

#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace updraft::agent
{

struct AgentConfig;
class InstallWays;
class ReleaseLookup;

// Installs, updates, rolls back and removes products, one job after the other:
//   resolve -> download -> verify -> preflight -> install -> health check -> commit  (or automatic rollback).
// How something is installed or taken off is a class for each way (src/ways, InstallWays).
// Whatever changes the machine runs on a thread of the job; all else on the scheduler's thread. What should be
// installed is the agent's to say (InstallHost).
class UPDRAFT_AGENT_INSTALL_EXPORT InstallDesk : private InstallCourse
{
public:
    InstallDesk(const AgentConfig& config, StateDb& db, io::HttpClient& http, io::Scheduler& scheduler,
                InstallHost& host);
    InstallDesk(const InstallDesk&) = delete;
    InstallDesk& operator=(const InstallDesk&) = delete;
    ~InstallDesk() override; // stops the running job and waits for its thread

    bool enqueue(const InstallSpec& spec, std::string* err);
    // To an older version, or with none to the one before this.
    bool rollback(const std::string& product, const std::string& version, const std::string& logId, std::string* err);
    void pump();         // starts the next job, when nothing runs
    void dropUnwanted(); // what waits and isn't what this machine should have any more

    const InstallJob* job() const { return m_job.get(); } // the running one

    const std::deque<InstallSpec>& queue() const { return m_queue; }

    InstallSpec* queued(const std::string& logId); // null when none of them waits under that id
    void drop(const std::string& logId);

    bool busy() const { return m_job || !m_queue.empty(); }

    bool has(const std::string& product) const;      // running or waiting
    bool removing(const std::string& product) const; // the same, to take it off

    // Work control of the running job.
    std::string stopRefusal(const InstallJob& job) const; // "" when it can be stopped and rolled back
    WorkAnswer stop();
    WorkAnswer pause();
    WorkAnswer resume();
    bool cancel(int jobId);

    // Versions that failed by themselves: not tried again until somebody asks, or another one is wanted.
    const std::map<std::string, std::string>& failures() const { return m_failed; }

    void noteFailure(const std::string& product, const std::string& version) { m_failed[product] = version; }

    void forgetFailure(const std::string& product) { m_failed.erase(product); }

    void retryWithNewTrust(const std::string& product); // it failed because an older trust file did not vouch for it

    PackageCache cache() const;
    void prune(const std::string& product) const; // its packages in there that nobody needs any more

    const VendorInstalls& vendors() const { return m_vendors; }

    const ReleaseCheck& check() const { return m_check; }

    void askNearby(std::vector<std::string> peers, NearbyFetch::Pass pass);
    void alsoInLog(const std::string& level, const std::string& product, const std::string& message);

private:
    // InstallCourse: what the way of the running job says.
    InstallJob* running(int id) override;
    void later(int id, std::function<void(InstallJob&)> f) override;
    void installed(InstallJob& job, const uds::RunResult& r) override;
    void inUse(InstallJob& job, const ExternalResult& r) override;
    void hold(InstallJob& job, const std::string& reason) override;
    void removed(const Removal::Result& r) override;
    void handedOff(InstallJob& job) override;
    void fail(const std::string& phase, const std::string& error) override;

    PackageFetch::Host fetchHost();
    void onFetched();
    void onFetchFailed(const std::string& why);
    void begin(const InstallSpec& spec);
    int waiting() const;
    void jobGone();

    void phaseDownload(InstallJob& j);
    void phasePreflight(InstallJob& job);
    InstallGate::Result preflightGate(const InstallJob& job) const; // why an automatic job may not go on
    void phaseInstall(InstallJob& j);
    void rememberInstall(const InstallJob& job, const uds::RunResult& r);
    void phaseHealthCheck(InstallJob& j);
    void onHealthDone(InstallJob& j, const std::string& why);

    void finishJob(bool ok, const std::string& state, const std::string& error);
    void settleSucceeded(const InstallJob& job);
    void settleFailed(const InstallJob& job);
    void tellFinished(InstallJob& job, bool ok, const std::string& state, const std::string& error);
    void holdReady(InstallJob& j, const std::string& reason, const std::optional<base::TimePoint>& until);
    static bool refused(std::string* err, const std::string& why); // always false, for the caller to return

    const AgentConfig& m_config;
    StateDb& m_db;
    io::Scheduler& m_scheduler;
    InstallHost& m_host;
    JobTeller m_teller;
    PackageFetch m_fetch;
    VendorInstalls m_vendors;
    ReleaseCheck m_check;
    std::unique_ptr<ReleaseLookup> m_lookup;
    std::unique_ptr<InstallWays> m_ways;
    std::deque<InstallSpec> m_queue;
    std::unique_ptr<InstallJob> m_job;
    int m_inARow = 0;                            // which job this is since the queue was last empty
    std::map<std::string, std::string> m_failed; // product -> version
    // product -> the trust file that did not vouch for it: tried again with another one
    std::map<std::string, std::int64_t> m_unvouched;
};

} // namespace updraft::agent
