#include "updraft/agent_run/CommandReports.h"

#include "updraft/model/SealedOutput.h"

#include <utility>

namespace updraft::agent
{

CommandReports::CommandReports(const MachineIdentity& identity, Host host)
    : m_host(std::move(host)),
      m_secrecy(identity, m_host.machine())
{}

void CommandReports::output(const std::string& commandId, const ScriptChunk& chunk)
{
    base::Json json;

    json.set("type", "command_output")
        .set("machine", m_host.machine())
        .set("command", commandId)
        .set("seq", chunk.seq)
        .set("stream", chunk.stream)
        .set("data", chunk.data);

    if (m_secrecy.seals(commandId))
    {
        // if it can't be sealed it is lost, never sent in clear
        const std::string sealed = m_secrecy.seal(chunk.seq, chunk.stream, chunk.data);

        if (sealed.empty())
        {
            return m_host.log("error", "command " + commandId +
                                           ": a piece of its output could not be encrypted and was not sent");
        }

        json.set("stream", SealedOutput::kStream).set("data", sealed);
    }

    m_host.queue(json);
}

void CommandReports::ended(const std::string& command, const std::string& outcome, const std::string& code,
                           const base::Json& more)
{
    base::Json json;

    json.set("type", "command_result")
        .set("machine", m_host.machine())
        .set("command", command)
        .set("outcome", outcome)
        .set("code", code)
        .set("final", true);

    for (const auto& [name, value] : more.object())
    {
        json.set(name, value);
    }

    m_host.queue(json);
}

void CommandReports::endedAs(const std::string& kind, const std::string& command, const std::string& outcome,
                             const std::string& code, const std::string& detail)
{
    m_host.record(outcome == "applied" ? "info" : "warn", "command " + command + " (" + kind + "): " + outcome +
                                                              (code.empty() ? "" : " (" + code + ")") +
                                                              (detail.empty() ? "" : ": " + detail));
    ended(command, outcome, code);
}

} // namespace updraft::agent
