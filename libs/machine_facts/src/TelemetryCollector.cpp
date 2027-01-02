#include "updraft/machine_facts/TelemetryCollector.h"

#include "updraft/agent_config/AgentConfig.h"

#include "updraft/machine_facts/GuestProbe.h"
#include "updraft/os_packages/PackageManagers.h"
#include "updraft/os_packages/PackageQuery.h"
#include "updraft/vm_hosts/VmHosts.h"

#include "updraft/base/Fs.h"
#include "updraft/base/OsVersion.h"
#include "updraft/base/Platform.h"
#include "updraft/base/SystemStats.h"
#include "updraft/base/Text.h"

#include <cmath>
#include <filesystem>

namespace updraft::agent
{

using base::Json;
using base::Text;

double TelemetryCollector::freeGigabytes(const std::string& dir)
{
    const std::int64_t free = base::Fs::freeBytes(dir);

    if (free < 0)
    {
        return -1;
    }

    return std::round(double(free) / (1024.0 * 1024.0 * 1024.0) * 10.0) / 10.0;
}

Json TelemetryCollector::facts(const AgentConfig& config, const Inputs& in)
{
    Json json;

    json.set("agent.version", in.agentVersion)
        .set("agent.uptime_s", double(in.uptimeSeconds))
        .set("agent.check_interval_min", config.checkIntervalMinutes)
        .set("reports.queued", in.queuedReports)
        .set("os.version", Text::leftUtf16(base::OsVersion::prettyName(), 100))
        .set("os.kernel", Text::leftUtf16(base::OsVersion::kernelVersion(), 40));

    if (const double gb = freeGigabytes(config.stateDir); gb >= 0)
    {
        json.set("disk.free_gb", gb);
    }

    loadFacts(config, in, &json);

    const GuestProbe::Facts guest = GuestProbe::probe();

    json.set("machine.hypervisor", guest.hypervisor).set("machine.guest_tools", guest.guestTools);
    packageFacts(config, in, &json);

    if (config.collect.enabled)
    {
        json.set("collect.lists", names(config.collect.entries));
    }

    if (config.vms.enabled)
    {
        poolFacts(in, &json); // few, and alerts go by them: before the VMs, which may not all fit
        vmFacts(config, in, &json);
    }

    if (config.vms.enabled)
    {
        snapshotFacts(config, in, &json);
    }

    if (config.vms.enabled && (config.vms.copyAny || config.vms.manageOthers))
    {
        otherVmFacts(in, &json);
    }

    return json;
}

// Processor load since the last report, memory, and the space of the volume that holds the agent's state (what the
// console draws as sparklines and a pie). A figure the OS would not give is left out.
void TelemetryCollector::loadFacts(const AgentConfig& config, const Inputs& in, Json* f)
{
    using base::SystemStats;

    if (in.cpuPercent >= 0)
    {
        f->set("cpu.percent", in.cpuPercent);
    }

    const SystemStats::Space mem = SystemStats::memory();
    if (mem.valid())
    {
        f->set("memory.used_gb", SystemStats::gigabytes(mem.usedBytes, 2))
            .set("memory.total_gb", SystemStats::gigabytes(mem.totalBytes, 2));
    }

    const SystemStats::Space disk = SystemStats::disk(config.stateDir);
    if (disk.valid())
    {
        f->set("disk.used_gb", SystemStats::gigabytes(disk.usedBytes))
            .set("disk.total_gb", SystemStats::gigabytes(disk.totalBytes));
    }
}

// The package manager in use and the installed version of each package the catalogue has a grant for, or why there is
// none. Nothing about any other. Only while os_packages is on.
void TelemetryCollector::packageFacts(const AgentConfig& config, const Inputs& in, Json* f)
{
    if (!config.osPackages.enabled)
    {
        return;
    }

    const auto* manager = os_packages::PackageManagers::detect(config.osPackages.manager);

    f->set("os.package_manager", manager ? manager->name() : "none");

    if (!manager)
    {
        return;
    }

    for (const std::string& name : in.packages)
    {
        const std::string key = "package." + name;

        if (f->size() >= kServerMaxFacts || key.size() + 8 > kMaxKey)
        {
            continue; // one fact too many and the server refuses them all
        }

        const auto installed = os_packages::PackageQuery(*manager).installed(name);
        if (installed && !installed->empty())
        {
            f->set(key + ".version", Text::leftUtf16(*installed, 100));
        }
        else
        {
            f->set(key + ".state", installed ? "absent" : "unknown");
        }
    }
}

// Names the owner gave (lists of files, networks, templates), for the console to choose from: never what is behind
// them. As many as fit.
void TelemetryCollector::addWord(std::string* to, const std::string& word)
{
    if (to->size() + word.size() + 1 <= kMaxText)
    {
        *to += (to->empty() ? "" : " ") + word;
    }
}

// How each build pool stands, and for a rule to go by: how many stopped, and how long the templates are good for.
void TelemetryCollector::poolFacts(const Inputs& in, Json* f)
{
    int stopped = 0;

    for (const auto& [name, pool] : in.pools)
    {
        f->set("vmpool." + name, pool.toText());
        stopped += pool.state == "stopped" || pool.state == "record" ? 1 : 0;
    }

    if (!in.pools.empty())
    {
        f->set("vms.pools_stopped", double(stopped));
    }

    if (in.runnerDays)
    {
        f->set("vms.pool_runner_days", double(*in.runnerDays));
    }
}

// The VMs the publisher's own commands made, by the names those commands gave them: "vm.<name>" is what this agent last
// did to it and the hypervisor confirmed (created, started, stopped, suspended, resumed, reverted), or "unknown". It is
// not the VM's state: someone may have used the hypervisor since. vms.count says how many there are when not all are
// listed,
// "vms.on.<hypervisor>" which of them are there.
void TelemetryCollector::vmFacts(const AgentConfig& config, const Inputs& in, Json* f)
{
    f->set("vms.count", double(in.vms.size()));

    if (!config.vms.networks.empty())
    {
        f->set("vms.networks", names(config.vms.networks));
    }

    if (!config.vms.templates.empty())
    {
        f->set("vms.templates", names(config.vms.templates));
    }

    if (!config.vms.images.empty())
    {
        f->set("vms.images", names(config.vms.images));
    }

    if (config.vms.manageOthers)
    {
        f->set("vms.adopting", true);
    }

    const std::string& page = config.vms.proxmox.page;

    if (!page.empty())
    {
        f->set("vms.page.proxmox", page);
    }

    std::map<std::string, std::string> on;
    std::string permanent;

    for (const OwnedVm& v : in.vms)
    {
        addWord(&on[v.hypervisor], v.name);

        if (v.permanent)
        {
            addWord(&permanent, v.name);
        }
    }

    if (!permanent.empty())
    {
        f->set("vms.permanent", permanent);
    }

    for (const auto& [hypervisor, vms] : on)
    {
        f->set("vms.on." + hypervisor, vms);
    }

    for (std::size_t i = 0; i < in.vms.size() && i < kMaxVmFacts && f->size() < kServerMaxFacts; ++i)
    {
        f->set("vm." + in.vms[i].name, in.vms[i].lastOp.empty() ? std::string("unknown") : in.vms[i].lastOp);
    }

    // its number there, for a link to its page
    for (std::size_t i = 0; i < in.vms.size() && i < kMaxVmFacts && f->size() < kServerMaxFacts && !page.empty(); ++i)
    {
        if (const OwnedVm& v = in.vms[i]; v.hypervisor == "proxmox")
        {
            f->set("vmpage." + v.name, v.id.substr(0, v.id.find('/')));
        }
    }
}

// The names of the host's own VMs, for the console to choose from: "vms.others.<hypervisor>", then ".2" and so on, each
// with as many as fit, a / between them. The last facts of all, so that they push none out.
void TelemetryCollector::otherVmFacts(const Inputs& in, Json* f)
{
    std::size_t told = 0;
    for (const auto& [hypervisor, names] : in.otherVms)
    {
        setParts("vms.others." + hypervisor, nameTexts(names, &told), f);
    }
}

void TelemetryCollector::setParts(const std::string& key, const std::vector<std::string>& texts, Json* f)
{
    int part = 1;
    for (const std::string& text : texts)
    {
        if (!text.empty() && f->size() < kServerMaxFacts)
        {
            f->set(key + (part > 1 ? "." + std::to_string(part) : ""), text);
        }

        ++part;
    }
}

std::vector<std::string> TelemetryCollector::nameTexts(const std::vector<std::string>& names, std::size_t* told)
{
    std::vector<std::string> texts(1);

    for (const std::string& name : names)
    {
        if (name.size() > kMaxText || name.find('/') != std::string::npos || *told == kMaxOtherVms)
        {
            continue;
        }

        if (!texts.back().empty() && texts.back().size() + name.size() + 1 > kMaxText)
        {
            texts.emplace_back();
        }

        texts.back() += (texts.back().empty() ? "" : "/") + name;
        ++*told;
    }

    return texts;
}

// "<time> <bytes> <with|without>", each "?" when not known.
std::string TelemetryCollector::snapshotText(const vm_hosts::VmSnapshot& s)
{
    using Memory = vm_hosts::VmSnapshot::Memory;

    return (s.time.empty() ? "?" : s.time) + " " + (s.bytes < 0 ? "?" : std::to_string(s.bytes)) + " " +
           (s.memory == Memory::With      ? "with"
            : s.memory == Memory::Without ? "without"
                                          : "?");
}

// "vmsnaps.<vm>": how many snapshots the VM had when the agent last looked (after its own snapshot work), or unknown,
// off or unsupported. "vmsnap.<vm>.<snapshot>": the newest ones this agent took. Ones made by hand are only counted.
void TelemetryCollector::snapshotFacts(const AgentConfig& config, const Inputs& in, Json* f)
{
    std::size_t listed = 0;

    for (std::size_t i = 0; i < in.vms.size() && i < kMaxVmFacts && f->size() < kServerMaxFacts; ++i)
    {
        const OwnedVm& one = in.vms[i];

        const auto host = vm_hosts::VmHosts::real(one.hypervisor, config.vms);

        f->set("vmsnaps." + one.name, !host || !host->snapshotsUnsupported().empty() ? "unsupported"
                                      : config.vms.maxSnapshots == 0                 ? "off"
                                      : one.snapshots ? std::to_string(one.snapshots->total)
                                                      : std::string("unknown"));
    }

    for (std::size_t i = 0; i < in.vms.size() && i < kMaxVmFacts; ++i)
    {
        if (!in.vms[i].snapshots)
        {
            continue;
        }

        const std::vector<vm_hosts::VmSnapshot>& taken = in.vms[i].snapshots->taken;
        for (auto s = taken.rbegin(); s != taken.rend() && listed < kMaxSnapshotFacts && f->size() < kServerMaxFacts;
             ++s, ++listed)
        {
            f->set("vmsnap." + in.vms[i].name + "." + s->name, snapshotText(*s));
        }
    }
}

Json TelemetryCollector::collect(const AgentConfig& config, const Inputs& in)
{
    const bool postureOnly = config.report.posture && !config.report.telemetry;
    Json json = postureOnly ? Json(Json::Object{}) : facts(config, in);

    if (config.report.posture && in.posture.isObject())
    {
        for (const auto& [key, value] : in.posture.object())
        {
            json.set(key, value);
        }
    }

    Json otherJson;

    otherJson.set("type", "telemetry")
        .set("machine", in.machineHash)
        .set("platform", config.platform)
        .set("agent", in.agentVersion)
        .set("check_interval_minutes", config.checkIntervalMinutes)
        .set("facts", std::move(json));

    if (!config.hostGroups.empty())
    {
        Json groups = Json::Array{};

        for (const std::string& g : config.hostGroups)
        {
            groups.push(g);
        }

        otherJson.set("host_groups", groups);
    }

    addName(config, &otherJson);
    return otherJson;
}

void TelemetryCollector::addName(const AgentConfig& config, Json* report)
{
    if (!config.report.identify)
    {
        return;
    }

    if (!config.report.label.empty())
    {
        report->set("label", Text::leftUtf16(config.report.label, 60));
    }

    report->set("hostname", Text::leftUtf16(base::Platform::hostName(), 100));
}

} // namespace updraft::agent
