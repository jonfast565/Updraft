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
    packageFacts(config, in, &f);
    if (config.collect.enabled) f.set("collect.lists", listNames(config));
    if (config.vms.enabled) vmFacts(in, &f);
    if (config.vms.enabled) snapshotFacts(config, in, &f);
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

// The package manager in use and the installed version of each package the catalogue has a grant for, or why there is none. Nothing about
// any other. Only while os_packages is on.
void TelemetryCollector::packageFacts(const AgentConfig &config, const Inputs &in, Json *f)
{
    if (!config.osPackages.enabled) return;
    const auto kind = PackageManager::detect(config.osPackages.manager);
    f->set("os.package_manager", kind ? PackageManager::name(*kind) : "none");
    if (!kind) return;
    for (const std::string &name : in.packages) {
        const std::string key = "package." + name;
        if (f->size() >= kServerMaxFacts || key.size() + 8 > kMaxKey) continue;   // one fact too many and the server refuses them all
        const auto v = PackageJob::installed(*kind, name, {});
        if (v && !v->empty()) f->set(key + ".version", Text::leftUtf16(*v, 100));
        else f->set(key + ".state", v ? "absent" : "unknown");
    }
}

// The names of the owner's lists of files, for the console to choose from: never which files they are. As many as fit.
std::string TelemetryCollector::listNames(const AgentConfig &config)
{
    std::string out;
    for (const auto &[name, paths] : config.collect.entries)
        if (out.size() + name.size() + 1 <= kMaxText) out += (out.empty() ? "" : " ") + name;
    return out;
}

// The VMs the publisher's own commands made, by the names those commands gave them: "vm.<name>" is what this agent last
// did to it and the hypervisor confirmed (created, started, stopped, suspended, resumed, reverted), or "unknown". It is not the
// VM's state: someone may have used the hypervisor since. vms.count says how many there are when not all are listed.
void TelemetryCollector::vmFacts(const Inputs &in, Json *f)
{
    f->set("vms.count", double(in.vms.size()));
    for (std::size_t i = 0; i < in.vms.size() && i < kMaxVmFacts && f->size() < kServerMaxFacts; ++i)
        f->set("vm." + in.vms[i].name, in.vms[i].lastOp.empty() ? std::string("unknown") : in.vms[i].lastOp);
}

// "<time> <bytes> <with|without>", each "?" when not known.
std::string TelemetryCollector::snapshotText(const VmSnapshot &s)
{
    using Memory = VmSnapshot::Memory;
    return (s.time.empty() ? "?" : s.time) + " " + (s.bytes < 0 ? "?" : std::to_string(s.bytes)) + " " +
           (s.memory == Memory::With ? "with" : s.memory == Memory::Without ? "without" : "?");
}

// "vmsnaps.<vm>": how many snapshots the VM had when the agent last looked (after its own snapshot work), or unknown,
// off or unsupported. "vmsnap.<vm>.<snapshot>": the newest ones this agent took. Ones made by hand are only counted.
void TelemetryCollector::snapshotFacts(const AgentConfig &config, const Inputs &in, Json *f)
{
    std::size_t listed = 0;
    for (std::size_t i = 0; i < in.vms.size() && i < kMaxVmFacts && f->size() < kServerMaxFacts; ++i) {
        const OwnedVm &v = in.vms[i];
        f->set("vmsnaps." + v.name, v.hypervisor != "fusion" && v.hypervisor != "libvirt" ? "unsupported" : config.vms.maxSnapshots == 0 ? "off"
                                    : v.snapshots ? std::to_string(v.snapshots->total) : std::string("unknown"));
    }
    for (std::size_t i = 0; i < in.vms.size() && i < kMaxVmFacts; ++i) {
        if (!in.vms[i].snapshots) continue;
        const std::vector<VmSnapshot> &taken = in.vms[i].snapshots->taken;
        for (auto s = taken.rbegin(); s != taken.rend() && listed < kMaxSnapshotFacts && f->size() < kServerMaxFacts; ++s, ++listed)
            f->set("vmsnap." + in.vms[i].name + "." + s->name, snapshotText(*s));
    }
}

Json TelemetryCollector::collect(const AgentConfig &config, const Inputs &in)
{
    const bool postureOnly = config.report.posture && !config.report.telemetry;
    Json f = postureOnly ? Json(Json::Object{}) : facts(config, in);
    if (config.report.posture && in.posture.isObject())
        for (const auto &[key, value] : in.posture.object()) f.set(key, value);
    Json o;
    o.set("type", "telemetry").set("machine", in.machineHash).set("platform", config.platform).set("agent", in.agentVersion)
        .set("check_interval_minutes", config.checkIntervalMinutes).set("facts", std::move(f));
    if (!config.hostGroups.empty()) {
        Json groups = Json::Array{};
        for (const std::string &g : config.hostGroups) groups.push(g);
        o.set("host_groups", groups);
    }
    addName(config, &o);
    return o;
}

void TelemetryCollector::addName(const AgentConfig &config, Json *report)
{
    if (!config.report.identify) return;
    if (!config.report.label.empty()) report->set("label", Text::leftUtf16(config.report.label, 60));
    report->set("hostname", Text::leftUtf16(base::Platform::hostName(), 100));
}

} // namespace updraft::agent
