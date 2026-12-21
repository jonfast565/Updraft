#include "updraft/agent/TelemetryCollector.h"
#include "updraft/agent/GuestProbe.h"
#include "updraft/agent/PackageJob.h"

#include "updraft/base/Fs.h"
#include "updraft/base/OsVersion.h"
#include "updraft/base/Platform.h"
#include "updraft/base/SystemStats.h"
#include "updraft/base/Text.h"

#include <cmath>
#include <filesystem>

namespace updraft::agent {

using base::Json;
using base::Text;

double TelemetryCollector::freeGigabytes(const std::string &dir)
{
    const std::int64_t free = base::Fs::freeBytes(dir);
    if (free < 0) return -1;
    return std::round(double(free) / (1024.0 * 1024.0 * 1024.0) * 10.0) / 10.0;
}

Json TelemetryCollector::facts(const AgentConfig &config, const Inputs &in)
{
    Json f;
    f.set("agent.version", in.agentVersion).set("agent.uptime_s", double(in.uptimeSeconds)).set("agent.check_interval_min", config.checkIntervalMinutes)
        .set("reports.queued", in.queuedReports).set("os.version", Text::leftUtf16(base::OsVersion::prettyName(), 100))
        .set("os.kernel", Text::leftUtf16(base::OsVersion::kernelVersion(), 40));
    if (const double gb = freeGigabytes(config.stateDir); gb >= 0) f.set("disk.free_gb", gb);
    loadFacts(config, in, &f);
    const GuestProbe::Facts guest = GuestProbe::probe();
    f.set("machine.hypervisor", guest.hypervisor).set("machine.guest_tools", guest.guestTools);
    packageFacts(config, &f);
    return f;
}

// Processor load since the last report, memory, and the space of the volume that holds the agent's state (what the console
// draws as sparklines and a pie). A figure the OS would not give is left out.
void TelemetryCollector::loadFacts(const AgentConfig &config, const Inputs &in, Json *f)
{
    using base::SystemStats;
    if (in.cpuPercent >= 0) f->set("cpu.percent", in.cpuPercent);
    const SystemStats::Space mem = SystemStats::memory();
    if (mem.valid()) f->set("memory.used_gb", SystemStats::gigabytes(mem.usedBytes, 2)).set("memory.total_gb", SystemStats::gigabytes(mem.totalBytes, 2));
    const SystemStats::Space disk = SystemStats::disk(config.stateDir);
    if (disk.valid()) f->set("disk.used_gb", SystemStats::gigabytes(disk.usedBytes)).set("disk.total_gb", SystemStats::gigabytes(disk.totalBytes));
}

// The package manager in use and the installed version of each package the owner allows by name (never all of them,
// for "*"): "" = not installed. Only while os_packages is on.
void TelemetryCollector::packageFacts(const AgentConfig &config, Json *f)
{
    if (!config.osPackages.enabled) return;
    const auto kind = PackageManager::detect(config.osPackages.manager);
    f->set("os.package_manager", kind ? PackageManager::name(*kind) : "none");
    if (!kind) return;
    for (const std::string &name : config.osPackages.allow) {
        if (name == "*") continue;
        // not installed and cannot tell both leave it out: "exists" means installed
        if (const auto v = PackageJob::installed(*kind, name, {}); v && !v->empty()) f->set("package." + name + ".version", *v);
    }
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
