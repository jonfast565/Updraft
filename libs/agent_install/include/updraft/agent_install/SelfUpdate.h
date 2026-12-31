// +--------------------------------------------------------------------------------------------------+
// | File:        SelfUpdate.h                                                                        |
// | Description: The agent's side of a self-update: hands a verified package to updraft-swap (see    |
// |              updraft/swap/Swap.h), and after a restart holds the agent, confirms that the new    |
// |              version stayed up, resumes a helper that died, and records the outcome (installed   |
// |              version, install log, job, a version that was rolled back) in the state database.   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_install/Export.h"
#include "updraft/base/Json.h"
#include "updraft/base/Os.h"
#include "updraft/io/Timer.h"
#include "updraft/state/JobRecord.h"
#include "updraft/state/ProductRecord.h"
#include "updraft/state/StateDb.h"
#include "updraft/swap/SwapDir.h"
#include "updraft/swap/SwapPlan.h"
#include "updraft/swap/SwapState.h"

#include <string>
#include <vector>

namespace updraft::agent
{

struct AgentConfig;

// The agent's side of a self-update: hands a verified package to updraft-swap (see updraft/swap/Swap.h), and after a
// restart holds the agent, confirms that the new version stayed up, resumes a helper that died, and records the
// outcome (installed version, install log, job, a version that was rolled back) in the state database.
class UPDRAFT_AGENT_INSTALL_EXPORT SelfUpdate
{
public:
    class Host
    {
    public:
        virtual ~Host() = default;
        virtual void selfUpdateLog(const std::string& level, const std::string& product,
                                   const std::string& message) = 0;
        virtual void selfUpdateEvent(const std::string& name, const base::Json& params) = 0;
        // A rolled-back version is not retried automatically; "" = a confirmed update cleared it.
        virtual void selfUpdateBadVersion(const std::string& product, const std::string& version) = 0;
        virtual void selfUpdateSettled() = 0; // the swap is over and recorded: the agent may run jobs again
    };

    SelfUpdate(const AgentConfig& config, StateDb& db, io::Scheduler& scheduler, Host& host);

    bool holding() const { return m_holding; } // a swap is in the helper's hands: run no jobs meanwhile

    // Writes the plan, starts the helper and marks job `jobId` as handed off.
    bool handOff(const selfswap::SwapPlan& plan, int jobId, std::string* err);
    void resume(); // on start: hold, confirm, restart the helper or record what it did
    void removeStaleFiles(const std::string& product, const InstallLog& oldLog, const InstallLog& newLog);

private:
    selfswap::SwapDir dir() const;

    bool prepareDir(const selfswap::SwapDir& dir, std::string* err) const;
    static bool keepPrevious(const selfswap::SwapPlan& plan, const selfswap::SwapDir& dir, std::string* err);
    static std::vector<std::string> runtimeFiles(const std::string& dir);
    static std::string runtimeFile(base::Os os, const std::string& file); // what it is copied as; "" for others
    static bool runsHere(const selfswap::SwapDir& dir, std::string* err);
    static bool startHelper(const selfswap::SwapDir& dir);
    bool trusted(const selfswap::SwapDir& dir);
    int confirmMs(const std::string& product) const; // how long the new version has to stay up
    void confirm();
    void poll();
    void reconcile();
    void recordCommitted(const selfswap::SwapPlan& plan, const selfswap::SwapState& st,
                         const std::optional<JobRecord>& job, ProductRecord& rec);
    void recordFailed(const selfswap::SwapPlan& plan, const selfswap::SwapState& st,
                      const std::optional<JobRecord>& job);
    static void remove(const selfswap::SwapDir& dir);

    const AgentConfig& m_config;
    StateDb& m_db;
    Host& m_host;
    io::Timer m_confirm; // the new agent confirms the swap after it stayed up this long
    io::Timer m_poll;
    bool m_holding = false;
};

} // namespace updraft::agent
