// What the fleet hears of a command: the pieces of its output, its final result with what belongs to it, and the line
// in the activity log.
#include "support/Test.h"
#include "updraft/agent_config/MachineIdentity.h"
#include "updraft/agent_run/CommandReports.h"
#include "updraft/base/Json.h"

#include <string>
#include <vector>

using updraft::agent::CommandReports;
using updraft::agent::MachineIdentity;
using updraft::base::Json;

class TstCommandReports
{
public:
    void aPieceOfOutputIsARecordOfItsOwn()
    {
        make().output("c1", { 3, "err", "text\n" });

        UPDRAFT_COMPARE(m_sent.size(), std::size_t(1));
        UPDRAFT_COMPARE(m_sent[0].dump(), Json()
                                              .set("type", "command_output")
                                              .set("machine", "m")
                                              .set("command", "c1")
                                              .set("seq", 3)
                                              .set("stream", "err")
                                              .set("data", "text\n")
                                              .dump());
    }

    void theFinalResultTakesMoreFields()
    {
        make().ended("c1", "failed", "exit", Json().set("exit_code", 2));

        UPDRAFT_COMPARE(m_sent.size(), std::size_t(1));
        UPDRAFT_COMPARE(m_sent[0].dump(), Json()
                                              .set("type", "command_result")
                                              .set("machine", "m")
                                              .set("command", "c1")
                                              .set("outcome", "failed")
                                              .set("code", "exit")
                                              .set("final", true)
                                              .set("exit_code", 2)
                                              .dump());
        REQUIRE(m_lines.empty());
    }

    void theLogSaysHowItEnded()
    {
        CommandReports reports = make();

        reports.endedAs("vm", "c1", "applied", "", "");
        reports.endedAs("fetch", "c2", "refused", "host", "not on the list");

        UPDRAFT_COMPARE(m_sent.size(), std::size_t(2));
        UPDRAFT_COMPARE(m_lines.size(), std::size_t(2));
        UPDRAFT_COMPARE(m_lines[0], std::string("info command c1 (vm): applied"));
        UPDRAFT_COMPARE(m_lines[1], std::string("warn command c2 (fetch): refused (host): not on the list"));
    }

private:
    CommandReports make() // the cases share this object
    {
        m_sent.clear();
        m_lines.clear();

        CommandReports::Host host;

        host.machine = []
        {
            return std::string("m");
        };

        host.queue = [this](const Json& report)
        {
            m_sent.push_back(report);
        };

        host.record = [this](const std::string& level, const std::string& text)
        {
            m_lines.push_back(level + " " + text);
        };

        return { m_identity, host };
    }

    MachineIdentity m_identity{ "" };
    std::vector<Json> m_sent;
    std::vector<std::string> m_lines;
};

UPDRAFT_CASE(TstCommandReports, aPieceOfOutputIsARecordOfItsOwn)
UPDRAFT_CASE(TstCommandReports, theFinalResultTakesMoreFields)
UPDRAFT_CASE(TstCommandReports, theLogSaysHowItEnded)
