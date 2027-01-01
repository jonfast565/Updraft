#include "MachineState.h"

#include "updraft/agent/Catalogue.h"
#include "updraft/agent/CentralSettings.h"
#include "updraft/agent/PolicyDesk.h"
#include "updraft/agent/ReleaseDesk.h"
#include "updraft/agent/SelfService.h"
#include "updraft/agent_sessions/LiveSessions.h"
#include "updraft/machine_care/AdminTerms.h"

#include "../software/ProductList.h"
#include "CommandInbox.h"
#include "FleetLink.h"
#include "updraft/agent/ReportFacts.h"
#include "updraft/agent/SystemLimits.h"
#include "updraft/agent_config/ProductConfig.h"
#include "updraft/agent_install/InstallJob.h"
#include "updraft/agent_install/OwnUpdate.h"
#include "updraft/agent_install/PendingRelease.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/base/Os.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Time.h"
#include "updraft/fleet/Abilities.h"
#include "updraft/fleet/CommandAction.h"
#include "updraft/machine_care/StoredValues.h"
#include "updraft/machine_facts/ComputerProbe.h"
#include "updraft/machine_facts/TelemetryCollector.h"
#include "updraft/model/AdminTerm.h"
#include "updraft/os_packages/PackageManagers.h"
#include "updraft/terminal/Pty.h"

#include <algorithm>

namespace updraft::agent
{

// A snapshot of this machine, not an event: per product what is installed and what is downloaded and waiting (and until
// when). It is only sent when it differs from the last one, or after a day. Same privacy rules as job reports; the host
// groups are the admin's own labels for rings and are what lets a fleet view roll machines up.
void MachineState::report()
{
    if (m_context.config.report.url.empty() || !m_context.config.report.state)
    {
        return;
    }

    base::Json products = base::Json::Array{};

    for (const ProductConfig& pc : m_products.all())
    {
        products.push(stateOf(pc));
    }

    base::Json json;

    json.set("type", "state")
        .set("machine", m_context.link.machine())
        .set("platform", m_context.config.platform)
        .set("agent", OwnUpdate::running().toString())
        .set("products", std::move(products));

    if (!m_context.config.hostGroups.empty())
    {
        base::Json groups = base::Json::Array{};

        for (const std::string& g : m_context.config.hostGroups)
        {
            groups.push(g);
        }

        json.set("host_groups", std::move(groups));
    }

    TelemetryCollector::addName(m_context.config, &json);

    if (m_context.config.report.details)
    {
        json.set("computer", ComputerProbe::read().toJson());
    }

    const std::string sig = base::Crypto::sha256Hex(json.dump());
    const base::TimePoint now = base::Time::now();

    const auto last = StoredValues::time(m_context.db.setting("state.report.ts"));
    if (sig == m_context.db.setting("state.report.sig") && last && now - *last < std::chrono::hours(24))
    {
        return;
    }

    json.set("ts", StoredValues::timeText(now));
    m_context.db.setSetting("state.report.sig", sig);
    m_context.db.setSetting("state.report.ts", StoredValues::timeText(now));
    m_context.link.queue(json);
}

// One product in the state report: what is installed, and what is downloaded and waiting (and until when).
base::Json MachineState::stateOf(const ProductConfig& pc) const
{
    const auto rec = m_context.db.product(pc.name);
    base::Json json;

    json.set("product", pc.name)
        .set("installed", rec ? rec->installedVersion : std::string())
        .set("channel", rec && !rec->channel.empty() ? rec->channel : pc.channel)
        .set("install_mode", m_context.releases->installMode(pc.name));

    if (m_context.db.setting("delivery." + pc.name) == "vendor")
    {
        json.set("delivery", "vendor"); // installed by the vendor's own installer
    }

    if (const PendingRelease release = m_context.releases->pending(pc.name); !release.empty())
    {
        json.set("ready", release.version())
            .set("ready_reason", release.member("reason").isString() ? release.reason() : std::string("approval"));

        if (release.has("installAt"))
        {
            json.set("install_at", release.member("installAt"));
        }
    }

    return json;
}

// One record per finished job. Only what a fleet view needs: no user names, paths, host names or IP addresses, and
// no error text (it can contain paths), only the phase that failed. The machine is a hash of the root's key and the
// machine id, so two fleets cannot match up their machines.
void MachineState::jobEnded(const InstallJob& j, const std::string& outcome, const std::string& error)
{
    if (m_context.config.report.url.empty())
    {
        return;
    }

    const std::string code = ReportFacts::errorCode(error);
    const auto rec = m_context.db.product(j.spec.product);
    const ProductConfig* pc = m_products.find(j.spec.product);
    base::Json json;

    json.set("machine", m_context.link.machine())
        .set("platform", m_context.config.platform)
        .set("agent", OwnUpdate::running().toString())
        .set("product", j.spec.product)
        .set("from", j.from)
        .set("version", j.spec.version)
        .set("channel", rec && !rec->channel.empty() ? rec->channel : (pc ? pc->channel : std::string()))
        .set("kind", j.spec.kind)
        .set("automatic", j.spec.automatic)
        .set("outcome", outcome)
        .set("rollback", j.spec.kind == "rollback" || outcome == "rolledback")
        .set("ts", StoredValues::timeText(base::Time::now()));

    if (!code.empty())
    {
        json.set("error_code", code);
    }

    m_context.link.queue(json);
}

// When it changed and once a day: whoever looks after this machine has to hear of rights that somebody here took
// without asking.
void MachineState::reportTerms()
{
    const std::string kSent = "terms.report.ts";
    const std::string kSig = "terms.report.sig";

    if (m_context.config.report.url.empty() || !m_context.adminTerms)
    {
        return;
    }

    const auto all = m_context.adminTerms->all();

    if (all.empty())
    {
        return;
    }

    base::Json terms
    {
        base::Json::Array{}
    };

    for (const AdminTerm& t : all)
    {
        terms.push(t.toJson());
    }

    const base::Json json =
        base::Json().set("type", "admin_terms").set("machine", m_context.link.machine()).set("terms", std::move(terms));
    const std::string sig = base::Crypto::sha256Hex(m_context.config.report.url + json.dump());
    const base::TimePoint now = base::Time::now();

    const auto last = StoredValues::time(m_context.db.setting(kSent));
    if (sig == m_context.db.setting(kSig) && last && now >= *last && now - *last < std::chrono::hours(24))
    {
        return;
    }

    m_context.db.setSetting(kSig, sig);
    m_context.db.setSetting(kSent, StoredValues::timeText(now));
    m_context.link.queue(json);
}

base::Json::Object MachineState::fields() const
{
    base::Json groups = base::Json::Array{};

    for (const std::string& g : m_context.config.hostGroups)
    {
        groups.push(g);
    }

    base::Json json = base::Json()
                          .set("machine", m_context.link.machine())
                          .set("host_groups", std::move(groups))
                          .set("trust_seen", m_context.trust.seen());

    m_context.inbox->intake().describe(&json);

    if (m_context.settings.on())
    {
        json.set("settings_seen", m_context.settings.seen());
    }

    if (m_context.self && m_context.self->help())
    {
        json.set("help_seen", m_context.self->help()->seen());
    }

    if (m_context.policy->fleetHasUpdates())
    {
        json.set("updates_seen", base::Json()
                                     .set("policy", m_context.db.currentPolicySerial().value_or(-1))
                                     .set("catalog", m_context.catalogue->serial()));
    }

    return json.object();
}

// Only what the system can't do: what its owner switched off is in the settings.
fleet::Abilities MachineState::lacks() const
{
    using fleet::CommandAction;
    using Why = fleet::Abilities::Why;
    const auto os = base::Platform::currentOs();
    fleet::Abilities out = SystemLimits::of(os);

    if (!m_context.relay || !terminal::Pty::possible())
    {
        out.lack(CommandAction::Terminal, Why::System);
    }

    if (!m_context.relay)
    {
        out.lack(CommandAction::Manage, Why::System);
        out.lack(CommandAction::Files, Why::System);
    }

    if (os == base::Os::Linux && !os_packages::PackageManagers::detect(m_context.config.osPackages.manager))
    {
        out.lack(CommandAction::Packages, Why::NoManager);
    }

    if (m_context.sessions)
    {
        m_context.sessions->describe(&out);
    }

    return out;
}

} // namespace updraft::agent
