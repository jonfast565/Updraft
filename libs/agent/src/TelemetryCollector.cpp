#include "updraft/agent/TelemetryCollector.h"

#include <QJsonArray>
#include <cmath>
#include <QStorageInfo>
#include <QSysInfo>

namespace updraft::agent {

double TelemetryCollector::freeGigabytes(const QString &dir)
{
    const QStorageInfo info(dir.isEmpty() ? QStringLiteral("/") : dir);
    if (!info.isValid() || !info.isReady()) return -1;
    return std::round(double(info.bytesAvailable()) / (1024.0 * 1024.0 * 1024.0) * 10.0) / 10.0;
}

QJsonObject TelemetryCollector::facts(const AgentConfig &config, const Inputs &in)
{
    QJsonObject f{{"agent.version", in.agentVersion}, {"agent.uptime_s", double(in.uptimeSeconds)},
                  {"agent.check_interval_min", config.checkIntervalMinutes}, {"reports.queued", in.queuedReports},
                  {"os.version", QSysInfo::prettyProductName().left(100)}, {"os.kernel", QSysInfo::kernelVersion().left(40)}};
    if (const double gb = freeGigabytes(config.stateDir); gb >= 0) f["disk.free_gb"] = gb;
    return f;
}

QJsonObject TelemetryCollector::collect(const AgentConfig &config, const Inputs &in)
{
    QJsonObject o{{"type", "telemetry"}, {"machine", in.machineHash}, {"platform", config.platform}, {"agent", in.agentVersion},
                  {"check_interval_minutes", config.checkIntervalMinutes}, {"facts", facts(config, in)}};
    if (!config.hostGroups.isEmpty()) o["host_groups"] = QJsonArray::fromStringList(config.hostGroups);
    if (!config.report.identify) return o;
    if (!config.report.label.isEmpty()) o["label"] = config.report.label.left(60);
    o["hostname"] = QSysInfo::machineHostName().left(100);
    return o;
}

} // namespace updraft::agent
