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
#include "updraft/agent_install/ApprovedPackage.h"
#include "updraft/agent_install/Export.h"
#include "updraft/agent_install/InstallHost.h"
#include "updraft/agent_install/InstallJob.h"
#include "updraft/agent_install/InstallSpec.h"
#include "updraft/agent_install/InstallWorker.h"
#include "updraft/agent_install/OwnDebs.h"
#include "updraft/agent_install/PackageCache.h"
#include "updraft/agent_install/PackageFetch.h"
#include "updraft/agent_install/ReleaseCheck.h"
#include "updraft/agent_install/Removal.h"
#include "updraft/agent_install/VendorInstalls.h"
#include "updraft/agent_install/WorkAnswer.h"
#include "updraft/agent_run/ExternalResult.h"
#include "updraft/base/Json.h"
#include "updraft/base/Result.h"
#include "updraft/github/Release.h"
#include "updraft/io/HttpClient.h"
#include "updraft/io/Scheduler.h"
#include "updraft/io/Timer.h"
#include "updraft/state/StateDb.h"
#include "updraft/swap/SwapPlan.h"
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

// Installs, updates, rolls back and removes products, one job after the other:
//   resolve -> download -> verify -> preflight -> install -> health check -> commit  (or automatic rollback).
// Whatever changes the machine runs on a thread of the job; all else on the scheduler's thread. What should be
// installed is the agent's to say (InstallHost).
class UPDRAFT_AGENT_INSTALL_EXPORT InstallDesk
{
public:
    InstallDesk(const AgentConfig& config, StateDb& db, io::HttpClient& http, io::Scheduler& scheduler,
                InstallHost& host);
    ~InstallDesk(); // stops the running job and waits for its thread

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
    PackageFetch::Host fetchHost();
    void onFetched();
    void onFetchFailed(const std::string& why);
    void begin(const InstallSpec& spec);
    int waiting() const;
    void jobGone();

    void phaseResolve(InstallJob& j);
    void onRelease(InstallJob& j, base::Result<Release> rel);
    void acceptManifest(InstallJob& job, const std::string& bytes, const std::string& sig);
    void phaseDownload(InstallJob& j);
    void phasePreflight(InstallJob& job);
    InstallGate::Result preflightGate(const InstallJob& job) const; // why an automatic job may not go on
    void phaseInstall(InstallJob& j);
    void installPackage(InstallJob& j, const ProductConfig& pc, const std::string& mode);
    void phaseVendor(InstallJob& job);
    void phaseFeature(InstallJob& j);
    void phaseRemove(InstallJob& j);
    void finishRemoval(const Removal::Result& r);
    void phaseHealthCheck(InstallJob& j);

    InstallWorker::Events workerEvents(int id); // each hands what it is told to the scheduler's thread
    void postToJob(int id, std::function<void(InstallJob&)> f);
    void onVendorDone(InstallJob& job, const ExternalResult& external);
    void onApplicationOpen(InstallJob& job, const ExternalResult& r);
    void onInstallDone(InstallJob& job, const uds::RunResult& r);
    void rememberInstall(const InstallJob& job, const uds::RunResult& r);
    void onHealthDone(InstallJob& j, const std::string& why);

    void finishJob(bool ok, const std::string& state, const std::string& error);
    void settleSucceeded(const InstallJob& job);
    void settleFailed(const InstallJob& job);
    void tellFinished(InstallJob& job, bool ok, const std::string& state, const std::string& error);
    void failJob(const std::string& phase, const std::string& error);
    void holdReady(InstallJob& j, const std::string& reason, const std::optional<base::TimePoint>& until);
    static base::Json finishedEvent(const InstallJob& j, bool ok, const std::string& state, const std::string& error,
                                    double seconds);

    // The agent's own update: updraft-swap does it, and needs the way back first when it is a .deb.
    void phaseWayBack(InstallJob& j, const std::string& mode);
    void downloadWayBack(InstallJob& j, const ApprovedPackage::Found& found);
    void noWayBack(const std::string& why);
    void handOffSelfUpdate(InstallJob& j, const std::string& mode);
    selfswap::SwapPlan swapPlan(const InstallJob& j, const std::string& mode) const;

    static std::pair<double, double> shareOf(const std::string& phase);
    void progress(InstallJob& j, const std::string& phase, double phaseFraction, const std::string& detail,
                  base::Json extra = {});
    void jobLine(InstallJob& j, const std::string& line, bool error = false); // the event, and the streamed log
    void beginInstallLog(InstallJob& j);
    void endInstallLog(InstallJob& j, const std::string& state);
    void onHolding(InstallJob& j, bool holding);
    static bool refused(std::string* err, const std::string& why); // always false, for the caller to return

    const AgentConfig& m_config;
    StateDb& m_db;
    io::Scheduler& m_scheduler;
    InstallHost& m_host;
    PackageFetch m_fetch;
    VendorInstalls m_vendors;
    ReleaseCheck m_check;
    OwnDebs m_ownDebs;
    io::Timer m_logTimer; // sends a quiet install log's waiting lines
    std::deque<InstallSpec> m_queue;
    std::unique_ptr<InstallJob> m_job;
    int m_inARow = 0;                            // which job this is since the queue was last empty
    std::map<std::string, std::string> m_failed; // product -> version
    // product -> the trust file that did not vouch for it: tried again with another one
    std::map<std::string, std::int64_t> m_unvouched;
};

} // namespace updraft::agent
