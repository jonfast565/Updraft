// +--------------------------------------------------------------------------------------------------+
// | File:        InstallLogStream.h                                                                  |
// | Description: One install job's log on its way to the fleet server (report.install_logs): an      |
// |              "install_log" record when the job starts and when it ends, and its lines in between |
// |              as "command_output" chunks under the same log id.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_install/Export.h"
#include "updraft/agent_run/OutputChunker.h"
#include "updraft/agent_run/ScriptRunner.h"
#include "updraft/base/Json.h"

#include <functional>
#include <string>

namespace updraft::agent
{

// One install job's log on its way to the fleet server (report.install_logs): an "install_log" record when the job
// starts and when it ends, and its lines in between as "command_output" chunks under the same log id. A job started by
// a fleet command uses the command's id, so the console shows the log under that command. Engine thread only.
class UPDRAFT_AGENT_INSTALL_EXPORT InstallLogStream
{
public:
    using Sink = std::function<void(const base::Json& record)>;

    struct Job
    {
        std::string machine;
        std::string log;
        std::string product;
        std::string version;
        std::string kind;
    };

    InstallLogStream(Job job, std::size_t maxOutput, Sink sink);
    void begin();
    void line(const std::string& text, bool error = false);
    void tick();                        // sends lines that have waited long enough
    void end(const std::string& state); // succeeded | failed | rolledback | held | handed-off
    void setPaused(bool paused);        // an install_log record saying "paused", then "running" again

    const std::string& logId() const { return m_job.log; }

    static std::string newLogId(); // "job-" and 16 hex digits

private:
    static ScriptRunner::Options optionsFor(std::size_t maxOutput, const std::function<void(ScriptChunk)>& onChunk);

    base::Json record(const std::string& state) const;
    Job m_job;
    Sink m_sink;
    ScriptRunner::Options m_options; // before m_chunks, which keeps a reference to it
    OutputChunker m_chunks;
    bool m_ended = false;
};

} // namespace updraft::agent
