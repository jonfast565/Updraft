#include "updraft/agent/TelemetryCollector.h"

#include "updraft/base/Fs.h"
#include "updraft/base/OsVersion.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Text.h"

#include <cmath>
#include <filesystem>

namespace updraft::agent {

using base::Json;
using base::Text;

double TelemetryCollector::freeGigabytes(const std::string &dir)
{
    std::error_code ec;
    const auto info = std::filesystem::space(base::Fs::path(dir.empty() ? std::string("/") : dir), ec);
    if (ec) return -1;
    return std::round(double(info.available) / (1024.0 * 1024.0 * 1024.0) * 10.0) / 10.0;
}

Json TelemetryCollector::facts(const AgentConfig &config, const Inputs &in)
{
    Json f;
    f.set("agent.version", in.agentVersion).set("agent.uptime_s", double(in.uptimeSeconds)).set("agent.check_interval_min", config.checkIntervalMinutes)
        .set("reports.queued", in.queuedReports).set("os.version", Text::leftUtf16(base::OsVersion::prettyName(), 100))
        .set("os.kernel", Text::leftUtf16(base::OsVersion::kernelVersion(), 40));
    if (const double gb = freeGigabytes(config.stateDir); gb >= 0) f.set("disk.free_gb", gb);
    return f;
}

Json TelemetryCollector::collect(const AgentConfig &config, const Inputs &in)
{
    Json o;
    o.set("type", "telemetry").set("machine", in.machineHash).set("platform", config.platform).set("agent", in.agentVersion)
        .set("check_interval_minutes", config.checkIntervalMinutes).set("facts", facts(config, in));
    if (!config.hostGroups.empty()) {
        Json groups = Json::Array{};
        for (const std::string &g : config.hostGroups) groups.push(g);
        o.set("host_groups", groups);
    }
    if (!config.report.identify) return o;
    if (!config.report.label.empty()) o.set("label", Text::leftUtf16(config.report.label, 60));
    o.set("hostname", Text::leftUtf16(base::Platform::hostName(), 100));
    return o;
}

} // namespace updraft::agent
