// +--------------------------------------------------------------------------------------------------+
// | File:        JobTeller.h                                                                         |
// | Description: Says how the running job gets on: to the windows (events), in the database, and in  |
// |              the log that is streamed to the fleet.                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_install/Export.h"
#include "updraft/agent_install/InstallCourse.h"
#include "updraft/agent_install/InstallHost.h"
#include "updraft/agent_install/InstallJob.h"
#include "updraft/agent_install/InstallWorker.h"
#include "updraft/base/Json.h"
#include "updraft/io/Scheduler.h"
#include "updraft/io/Timer.h"
#include "updraft/state/StateDb.h"

#include <functional>
#include <string>
#include <utility>

namespace updraft::agent
{

struct AgentConfig;

// Says how the running job gets on: to the windows (events), in the database, and in the log that is streamed to the
// fleet.
class UPDRAFT_AGENT_INSTALL_EXPORT JobTeller
{
public:
    struct Count
    {
        int number = 0; // which job this is since the queue was last empty
        int of = 0;
    };

    JobTeller(const AgentConfig& config, StateDb& db, io::Scheduler& scheduler, InstallHost& host,
              std::function<InstallJob*()> running, std::function<Count()> count);
    JobTeller(const JobTeller&) = delete;
    JobTeller& operator=(const JobTeller&) = delete;

    void progress(InstallJob& j, const std::string& phase, double phaseFraction, const std::string& detail,
                  base::Json extra = {});
    void line(InstallJob& j, const std::string& line, bool error = false); // the event, and the streamed log
    void beginLog(InstallJob& j);
    void endLog(InstallJob& j, const std::string& state);
    void holding(InstallJob& j, bool holding);
    void finished(const InstallJob& j, bool ok, const std::string& state, const std::string& error);

    // For the worker of that job: each hands what it is told to the scheduler's thread.
    InstallWorker::Events workerEvents(InstallCourse& course, int id);

private:
    static std::pair<double, double> shareOf(const std::string& phase);

    const AgentConfig& m_config;
    StateDb& m_db;
    InstallHost& m_host;
    std::function<Count()> m_count;
    io::Timer m_logTimer; // sends a quiet install log's waiting lines
};

} // namespace updraft::agent
