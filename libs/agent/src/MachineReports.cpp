#include "updraft/agent/MachineReports.h"

#include "updraft/agent_config/AgentConfig.h"

#include "updraft/agent_install/OwnUpdate.h"
#include "updraft/base/Crypto.h"
#include "updraft/machine_care/StoredValues.h"
#include "updraft/machine_facts/DiskCollector.h"
#include "updraft/machine_facts/NetworkCard.h"
#include "updraft/state/StateDb.h"

#include <algorithm>
#include <chrono>
#include <utility>

namespace updraft::agent
{

MachineReports::MachineReports(const AgentConfig& config, StateDb& db, io::Scheduler& scheduler, Host host,
                               Collect collect)
    : m_config(config),
      m_db(db),
      m_scheduler(scheduler),
      m_host(std::move(host)),
      m_collect(std::move(collect))
{}

void MachineReports::all()
{
    trust();
    wake();
    telemetry();
    disks();
    system();
    accounts();
}

void MachineReports::happened(const SystemReport::Event& e)
{
    if (m_events.size() < SystemReport::kMostEvents)
    {
        m_events.push_back(e);
    }
}

void MachineReports::accountsChanged()
{
    if (m_accounts)
    {
        m_accounts->forget();
    }

    accounts();
}

std::chrono::minutes MachineReports::interval() const
{
    return std::chrono::minutes(std::min(60, std::max(1, m_config.checkIntervalMinutes)));
}

base::Json MachineReports::about(const char* type) const
{
    return base::Json().set("type", type).set("machine", m_host.machine());
}

// Another server hasn't heard any of it.
std::string MachineReports::signatureOf(const base::Json& json) const
{
    return base::Crypto::sha256Hex(m_config.report.url + json.dump());
}

bool MachineReports::told(const std::string& report, const std::string& sig, base::TimePoint now) const
{
    const auto last = StoredValues::time(m_db.setting(report + ".report.ts"));

    return sig == m_db.setting(report + ".report.sig") && last && now >= *last && now - *last < std::chrono::hours(24);
}

void MachineReports::remember(const std::string& report, const std::string& sig, base::TimePoint now)
{
    m_db.setSetting(report + ".report.sig", sig);
    m_db.setSetting(report + ".report.ts", StoredValues::timeText(now));
}

bool MachineReports::postureReady(base::TimePoint now)
{
    if (!m_config.report.posture)
    {
        return true;
    }

    if (!m_posture)
    {
        const auto onPostureRead = [this]
        {
            telemetry();
        };

        m_posture = std::make_unique<PostureRunner>(m_scheduler, onPostureRead, m_collect.posture);
    }

    return m_posture->refresh(now);
}

void MachineReports::telemetry()
{
    if (!on() || !(m_config.report.telemetry || m_config.report.posture))
    {
        return;
    }

    const base::TimePoint now = base::Time::now();
    const std::string sent = "telemetry.report.ts";

    if (const auto last = StoredValues::time(m_db.setting(sent)); last && now - *last < interval())
    {
        return;
    }

    if (!postureReady(now))
    {
        return; // it calls this again when it is done
    }

    TelemetryCollector::Inputs in;

    if (m_posture)
    {
        in.posture = m_posture->facts(now);
    }

    in.uptimeSeconds = std::chrono::duration_cast<std::chrono::seconds>(now - m_startedAt).count();
    in.queuedReports = m_db.pendingReportCount();

    const base::SystemStats::CpuTimes cpu = base::SystemStats::cpuTimes();

    in.cpuPercent = base::SystemStats::cpuPercent(m_cpuBefore, cpu);
    m_cpuBefore = cpu;
    in.machineHash = m_host.machine();
    in.agentVersion = OwnUpdate::running().toString();
    m_host.facts(&in);

    base::Json collected = TelemetryCollector::collect(m_config, in);

    collected.set("ts", StoredValues::timeText(now));
    m_db.setSetting(sent, StoredValues::timeText(now));
    m_host.queue(collected);
}

// Every volume and the health of the disks, at most hourly.
void MachineReports::disks()
{
    constexpr std::chrono::minutes kEvery{ 60 };
    const std::string sent = "disks.report.ts";
    const auto last = StoredValues::time(m_db.setting(sent));

    if (!on() || (!m_config.report.disks && !last))
    {
        return;
    }

    const base::TimePoint now = base::Time::now();
    base::Json json = about("disks");

    if (m_config.report.disks)
    {
        if (last && now >= *last && now - *last < interval())
        {
            return;
        }

        if (!m_disks)
        {
            const auto onDisksRead = [this]
            {
                disks();
            };

            m_disks = std::make_unique<BackgroundFact<DiskReport>>(m_scheduler, kEvery, onDisksRead, m_collect.disks);
        }

        if (!m_disks->refresh(now))
        {
            return; // it calls this again when it is done
        }

        m_disksBefore = DiskCollector::keepAsleep(*m_disks->last(), m_disksBefore);
        json.set("report", m_disksBefore.toJson());
    }

    m_db.setSetting(sent, m_config.report.disks ? StoredValues::timeText(now) : std::string());
    m_host.queue(json);
}

// When it changed, when something was put back, and once a day.
void MachineReports::system()
{
    const std::string kSent = "system.report.ts";
    const bool kept = m_config.systemItems.apply != SystemItems::Apply::Off;

    if (!on() || (!kept && !StoredValues::time(m_db.setting(kSent))))
    {
        return;
    }

    const auto states = m_host.systemStates();

    if (kept && !states)
    {
        return; // the end of the first look comes back here
    }

    const base::TimePoint now = base::Time::now();
    base::Json json = about("system");

    if (!kept)
    {
        m_events.clear();
        m_db.setSetting("system.report.sig", {});
        m_db.setSetting(kSent, {});
        m_host.queue(json);
        return;
    }

    const SystemReport report{ base::Time::toIso(now), *states, m_events };
    const std::string sig = signatureOf(SystemReport::toJson(report.states));

    if (m_events.empty() && told("system", sig, now))
    {
        return;
    }

    json.set("report", report.toJson());
    m_events.clear();
    remember("system", sig, now);
    m_host.queue(json);
}

// When it changed and once a day.
void MachineReports::accounts()
{
    constexpr std::chrono::minutes kEvery{ 60 };
    const std::string kSent = "accounts.report.ts";

    if (!on() || (!m_config.report.accounts && !StoredValues::time(m_db.setting(kSent))))
    {
        return;
    }

    const base::TimePoint now = base::Time::now();
    base::Json json = about("accounts");

    if (!m_config.report.accounts)
    {
        m_db.setSetting("accounts.report.sig", signatureOf(json));
        m_db.setSetting(kSent, {});
        m_host.queue(json);
        return;
    }

    if (!m_accounts)
    {
        const auto onAccountsRead = [this]
        {
            accounts();
        };

        const auto readAccounts = [this](const auto& cancelled)
        {
            return m_collect.accounts(cancelled)->read();
        };

        m_accounts = std::make_unique<BackgroundFact<AccountReport>>(m_scheduler, kEvery, onAccountsRead, readAccounts);
    }

    if (!m_accounts->refresh(now))
    {
        return; // it calls this again when it is done
    }

    json.set("report", m_accounts->last()->toJson());

    const std::string sig = signatureOf(json);

    if (told("accounts", sig, now))
    {
        return;
    }

    remember("accounts", sig, now);
    m_host.queue(json);
}

// How this machine can be woken (report.wake): when that changed and once a day.
void MachineReports::wake()
{
    const std::string& network = m_config.report.wakeNetwork;

    if (!on() || (network.empty() && m_db.setting("wake.report.sig").empty()))
    {
        return;
    }

    base::Json macs = base::Json::Array{};

    if (!network.empty())
    {
        for (const NetworkCard& c : NetworkCard::all())
        {
            macs.push(c.mac);
        }
    }

    const base::Json json =
        about("machine_wake").set("network", network).set("macs", std::move(macs)).set("send", m_config.wakeSend);
    const std::string sig = network.empty() ? std::string() : signatureOf(json);
    const base::TimePoint now = base::Time::now();

    if (told("wake", sig, now))
    {
        return;
    }

    remember("wake", sig, now);
    m_host.queue(json);
}

// Which trust file this machine has, when that changed and once a day: an old certificate is dropped only when all
// machines are past it.
void MachineReports::trust()
{
    if (!on() || !m_config.report.state)
    {
        return;
    }

    base::Json json = m_host.trust().set("type", "trust").set("machine", m_host.machine());

    if (const auto serial = m_db.currentPolicySerial())
    {
        json.set("policy", *serial); // the last it accepted
    }

    const std::string sig = signatureOf(json);
    const base::TimePoint now = base::Time::now();

    if (told("trust", sig, now))
    {
        return;
    }

    remember("trust", sig, now);
    m_host.queue(json);
}

bool MachineReports::on() const
{
    return !m_config.report.url.empty();
}

} // namespace updraft::agent
