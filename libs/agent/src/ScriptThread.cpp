#include "updraft/agent/ScriptThread.h"

#include "updraft/agent_config/AgentConfig.h"

#include "updraft/agent_run/ScriptRunner.h"
#include "updraft/base/Json.h"
#include "updraft/model/SealedOutput.h"

#include <algorithm>
#include <cstddef>
#include <utility>

namespace updraft::agent
{

ScriptThread::ScriptThread(const AgentConfig& config, io::Scheduler& scheduler, CommandReports& reports, Host host)
    : m_config(config),
      m_scheduler(scheduler),
      m_reports(reports),
      m_host(std::move(host))
{}

ScriptThread::~ScriptThread()
{
    m_cancel = true;

    if (m_thread.joinable())
    {
        m_thread.join();
    }
}

std::string ScriptThread::refusal(const fleet::Script& script) const
{
    const AgentConfig::Scripts& sc = m_config.scripts;

    if (!sc.enabled)
    {
        return "scripts-off";
    }

    if (std::ranges::find(sc.interpreters, script.interpreter) == sc.interpreters.end())
    {
        return "interpreter";
    }

    if (const std::string why =
            ScriptRunner::missing(script.interpreter, m_config.platform.substr(0, m_config.platform.find('-')));
        !why.empty())
    {
        return why;
    }

    return !m_command.empty() ? "busy" : "";
}

bool ScriptThread::start(const fleet::Command& command, const fleet::ApprovedBy& by)
{
    if (!refusal(command.script).empty())
    {
        return false;
    }

    if (m_thread.joinable())
    {
        m_thread.join(); // the last one has already posted its result
    }

    m_cancel = false;
    m_pause = false;
    m_command = command.id;

    ScriptRunner::Options options;
    options.os = m_config.platform.substr(0, m_config.platform.find('-'));
    options.maxOutput = std::size_t(m_config.scripts.maxOutputKib) * 1024;
    options.cancel = &m_cancel;
    options.pause = &m_pause;

    m_reports.secrecy().begin(command, by);
    options.chunkBytes =
        SealedOutput::kChunkBytes; // the pieces grow when they are sealed, and must fit what the server takes
    options.maxOutput = std::min(options.maxOutput, std::size_t(SealedOutput::kMaxKib) * 1024);

    options.onPaused = [this, id = command.id](bool paused)
    {
        auto path = [this, id, paused]
        {
            changed(id, paused);
        };

        m_scheduler.post(std::move(path));
    };

    options.onChunk = [this, id = command.id](ScriptChunk c)
    {
        auto path = [this, id, c = std::move(c)]
        {
            m_reports.output(id, c);
        };

        m_scheduler.post(std::move(path));
    };

    if (m_config.downloads.enabled)
    {
        options.extraEnv =
        {
            {
                "UPDRAFT_DOWNLOADS",
                m_config.downloads.dir
            }
        }; // where fetched files are
    }

    auto work = [this, options = std::move(options), script = command.script, id = command.id]
    {
        const ScriptResult result = ScriptRunner::run(script, options);

        auto path = [this, id, result]
        {
            ended(id, result);
        };

        m_scheduler.post(std::move(path));
    };

    m_thread = std::thread(std::move(work));
    m_host.record("info", "command " + command.id + ": running a " + command.script.interpreter + " script");
    return true;
}

// From the script's thread, once its processes are stopped or going again.
void ScriptThread::changed(const std::string& command, bool paused)
{
    if (m_command == command)
    {
        m_host.changed(command, paused);
    }
}

void ScriptThread::ended(const std::string& command, const ScriptResult& result)
{
    m_command.clear();
    m_pause = false;
    m_host.ended(command);
    sealEnd(command, result);

    base::Json checks = base::Json::Array{};

    for (const ScriptResult::Check& c : result.checks)
    {
        checks.push(base::Json().set("name", c.name).set("pass", c.pass));
    }

    if (!result.error.empty())
    {
        m_host.record("warn", "command " + command + ": " + result.error);
    }

    m_host.record("info", "command " + command + " (run-script): " + result.outcome() +
                              (result.code().empty() ? "" : " (" + result.code() + ")"));
    m_reports.ended(command, result.outcome(), result.code(),
                    base::Json()
                        .set("exit_code", result.exitCode)
                        .set("timed_out", result.timedOut)
                        .set("bytes", result.bytes)
                        .set("truncated", result.truncated)
                        .set("checks", std::move(checks)));
}

// Says that this is all of an encrypted output, which the server could otherwise hide.
void ScriptThread::sealEnd(const std::string& command, const ScriptResult& result)
{
    ScriptSecrecy& secrecy = m_reports.secrecy();

    if (!secrecy.seals(command))
    {
        return;
    }

    const base::Json last = base::Json()
                                .set("outcome", result.outcome())
                                .set("code", result.code())
                                .set("exit_code", result.exitCode)
                                .set("bytes", result.bytes);

    m_reports.output(command, { secrecy.lastSeq() + 1, SealedOutput::kEnd, last.dump() });
    secrecy.end();
}

} // namespace updraft::agent
