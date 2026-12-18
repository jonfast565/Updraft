#pragma once
#include "updraft/agent/AgentConfig.h"
#include <QJsonObject>

namespace updraft::agent {

// The "telemetry" entry an agent sends when report.telemetry is on: a few scalar facts about the agent and the machine
// (version, uptime, free space of the state directory, OS, queued reports) for the fleet console and its compliance
// rules. Nothing here names a user, a path or an address. report.identify additionally adds the admin's label and the
// host name so people can find the machine.
class UPDRAFT_AGENT_EXPORT TelemetryCollector {
public:
    struct Inputs {
        qint64 uptimeSeconds = 0;
        int queuedReports = 0;
        QString machineHash;      // the 32-hex id the server already knows this machine by
        QString agentVersion;
    };
    static QJsonObject collect(const AgentConfig &config, const Inputs &in);

private:
    static QJsonObject facts(const AgentConfig &config, const Inputs &in);
    static double freeGigabytes(const QString &dir);
};

} // namespace updraft::agent
