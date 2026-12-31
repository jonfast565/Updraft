#include "updraft/agent_work/PackageDesk.h"

#include "updraft/agent_config/AgentConfig.h"

#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/fleet/GuestTools.h"
#include "updraft/machine_facts/GuestProbe.h"
#include "updraft/state/StateDb.h"

#include <cstddef>
#include <utility>

namespace updraft::agent
{

PackageDesk::PackageDesk(const AgentConfig& config, StateDb& db, io::Scheduler& scheduler, CommandReports& reports,
                         std::vector<std::string> dirs, Host host)
    : m_config(config),
      m_db(db),
      m_scheduler(scheduler),
      m_reports(reports),
      m_dirs(std::move(dirs)),
      m_host(std::move(host))
{}

std::string PackageDesk::refusal(const fleet::Packages& packages) const
{
    if (!m_config.osPackages.enabled && !m_config.osUpdates.enabled)
    {
        return fleet::Packages::takesKbs(packages.op) ? "os-updates-off" : "packages-off";
    }

    return m_runner ? m_runner->refusal(packages) : "start";
}

bool PackageDesk::start(const fleet::Command& command)
{
    return refusal(command.packages).empty() && m_runner->start(command.id, command.packages);
}

void PackageDesk::begin()
{
    const std::string saved = m_db.setting("packages.queue");
    const std::string holds =
        m_db.setting("updates.holds"); // these are lifted even when the owner has turned everything off
    const bool on = m_config.osPackages.enabled || m_config.osUpdates.enabled || !holds.empty();

    if (!on && m_db.setting(PackageRunner::kPins).empty())
    {
        // turned off since: what was waiting ends here
        abandon(saved);
        return;
    }

    m_runner = std::make_unique<PackageRunner>(m_scheduler, options(holds), runnerHost());

    if (!on)
    {
        abandon(saved);
    }
    else if (!saved.empty())
    {
        m_runner->resume(saved);
    }

    if (!m_config.osPackages.enabled)
    {
        m_runner->letGo(m_runner->pins());
    }

    if (!on)
    {
        return;
    }

    m_runner->upkeep(base::Time::now());
    installGuestTools();
    m_products = std::make_unique<PackageProducts>(*m_runner, m_host.products(), m_dirs, productsHost());
}

void PackageDesk::abandon(const std::string& saved)
{
    if (!saved.empty())
    {
        const auto refuse = [this](const std::string& id)
        {
            report(id, { "refused", "packages-off", "", {}, 0 });
        };

        PackageRunner::abandon(saved, refuse);
    }

    m_db.setSetting("packages.queue", {});
}

PackageRunner::Options PackageDesk::options(const std::string& holds)
{
    PackageRunner::Options options;
    options.config = m_config.osPackages;
    options.updates = m_config.osUpdates;
    options.holds = holds;
    options.pins = m_db.setting(PackageRunner::kPins);
    options.dirs = m_dirs;

    options.granted = m_host.granted;

    options.root = PackageRunner::isRoot();
    options.maxOutput = std::size_t(m_config.scripts.maxOutputKib) * 1024;

    return options;
}

PackageRunner::Host PackageDesk::runnerHost()
{
    PackageRunner::Host host;

    host.chunk = [this](const std::string& id, const ScriptChunk& chunk)
    {
        m_reports.output(id, chunk);
    };

    host.result = [this](const std::string& id, const PackageJob::Result& result)
    {
        report(id, result);
    };

    host.save = [this](const std::string& state)
    {
        m_db.setSetting("packages.queue", state);
    };

    host.savePins = [this](const std::string& pins)
    {
        m_db.setSetting(PackageRunner::kPins, pins);
    };

    host.saveHolds = [this](const std::string& state)
    {
        m_db.setSetting("updates.holds", state);
    };

    host.log = [this](const std::string& level, const std::string& message)
    {
        m_host.record(level, {}, message);
    };

    host.changed = m_host.changed;

    return host;
}

PackageProducts::Host PackageDesk::productsHost()
{
    PackageProducts::Host host;

    host.log = m_host.record;

    host.setting = [this](const std::string& key)
    {
        return m_db.setting(key);
    };

    host.setSetting = [this](const std::string& key, const std::string& value)
    {
        m_db.setSetting(key, value);
    };

    host.installed = m_host.installed;

    host.mayGoBack = m_host.mayGoBack;

    return host;
}

void PackageDesk::report(const std::string& commandId, const PackageJob::Result& result)
{
    base::Json versions;

    for (const auto& [name, v] : result.versions)
    {
        versions.set(name, v);
    }

    if (!result.detail.empty())
    {
        m_host.record("warn", {}, "command " + commandId + " (packages): " + result.detail);
    }

    m_reports.ended(commandId, result.outcome, result.code, base::Json().set("versions", versions));
}

// guest_tools.auto: in a VM whose tools are not running, the tools for its hypervisor are installed once per start,
// like any other package. The setting is the owner's yes: they need no grant.
void PackageDesk::installGuestTools()
{
    if (!m_config.guestTools.autoInstall || !m_runner)
    {
        return;
    }

    const GuestProbe::Facts facts = GuestProbe::probe();
    const auto hv = fleet::GuestTools::hypervisorFromName(facts.hypervisor);

    if (facts.guestTools != "absent" || !hv)
    {
        return;
    }

    fleet::Packages packages;

    for (const std::string& name : fleet::GuestTools::packages(*hv))
    {
        packages.packages.push_back({ name, {} });
    }

    if (packages.packages.empty())
    {
        return;
    }

    PackageRunner::Extras own;
    own.ownYes = true;

    if (const std::string why = m_runner->refusal(packages, true); !why.empty())
    {
        m_host.log("warn", "guest tools for " + facts.hypervisor + " are not running and cannot be installed: " + why);
        return;
    }

    m_host.record("info", {}, "guest tools for " + facts.hypervisor + " are not running: installing them");

    auto done = [this, hv = facts.hypervisor](const PackageJob::Result& r)
    {
        m_host.record(r.outcome == "applied" ? "info" : "warn", {},
                      "guest tools for " + hv + ": " + r.outcome + (r.detail.empty() ? "" : " (" + r.detail + ")"));
    };

    m_runner->submit("guest tools", packages, own, std::move(done));
}

} // namespace updraft::agent
