#pragma once
#include "updraft/agent/AgentConfig.h"
#include "updraft/base/Json.h"

#include <cstdint>
#include <string>

namespace updraft::agent {

// The "telemetry" entry an agent sends when report.telemetry is on: a few scalar facts about the agent and the machine
// (version, uptime, processor load, memory, space of the state directory's volume, OS, queued reports) for the fleet console and its compliance
// rules. Nothing here names a user, a path or an address. report.identify additionally adds the admin's label and the
// host name so people can find the machine.
class UPDRAFT_AGENT_EXPORT TelemetryCollector {
public:
    struct Inputs {
        std::int64_t uptimeSeconds = 0;
        int queuedReports = 0;
        std::string machineHash;      // the 32-hex id the server already knows this machine by
        std::string agentVersion;
        double cpuPercent = -1;       // busy share since the previous report, 0..100; -1 when not measured yet
    };
    static base::Json collect(const AgentConfig &config, const Inputs &in);
    static double freeGigabytes(const std::string &dir);   // one decimal; -1 when unknown

private:
    static base::Json facts(const AgentConfig &config, const Inputs &in);
    static void loadFacts(const AgentConfig &config, const Inputs &in, base::Json *f);
    static void packageFacts(const AgentConfig &config, base::Json *f);
};

} // namespace updraft::agent
