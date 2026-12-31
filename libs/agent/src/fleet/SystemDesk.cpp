#include "SystemDesk.h"

#include "updraft/agent/CentralSettings.h"
#include "updraft/agent/MachineReports.h"
#include "updraft/agent/ReportOutbox.h"

#include "FleetLink.h"
#include "updraft/agent/SystemRunner.h"
#include "updraft/agent_config/Scope.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/machine_care/FilePart.h"
#include "updraft/machine_care/ManagedSystem.h"
#include "updraft/machine_care/ServicePart.h"
#include "updraft/machine_care/SystemParts.h"
#include "updraft/machine_care/SystemServices.h"
#include "updraft/machine_facts/SystemRecordFile.h"
#include "updraft/model/SettingsKeeper.h"
#include "updraft/model/SystemItem.h"
#include "updraft/model/SystemItems.h"
#include "updraft/model/SystemKeeper.h"
#include "updraft/model/SystemReport.h"

#include <algorithm>

namespace updraft::agent
{

SystemKeeper SystemDesk::keeper(const SystemKeeper::Cancelled& cancelled) const
{
    const auto file = SystemRecordFile::at(m_config.stateDir + SystemRecordFile::kName);

    if (m_config.scope != Scope::System)
    {
        return { file, {}, SystemRecordFile::here(), "own-user", cancelled };
    }

    const auto make = m_machine ? m_machine : ManagedSystem::here();
    const auto services = std::make_shared<SystemServices>(make ? make(cancelled) : nullptr);
    std::vector<std::string> own{ m_config.stateDir };

    if (!m_config.file.empty())
    {
        own.push_back(m_config.file);
    }

    std::vector<std::string> ours;

    if (m_config.netboot.enabled)
    {
        ours.push_back("dnsmasq"); // machines start from it
    }

    SystemKeeper::Parts parts = SystemParts::here(cancelled, ours);
    parts[SystemItem::Kind::Service] = std::make_shared<ServicePart>(services);
    parts[SystemItem::Kind::File] = std::make_shared<FilePart>(m_config.stateDir + "/system-kept", own, services);

    return { file, std::move(parts), SystemRecordFile::here(), "not-here", cancelled };
}

void SystemDesk::begin()
{
    // Without anything to keep there may still be something to put back: settings that were on trial and failed.
    if (m_config.systemItems.apply == SystemItems::Apply::Off &&
        !base::Fs::existsAny(m_config.stateDir + SystemRecordFile::kName))
    {
        return;
    }

    std::string ignored;
    const auto locks = SettingsKeeper::locksOf(base::Json::parse(m_config.own).value_or(base::Json()), &ignored);
    SystemKeeper::Wish wish
    {
        m_config.systemItems,
        SystemKeeper::locked(locks),
        m_settings.onTrial()
    };

    m_link.outbox().setNewConnections(wish.onTrial);

    const auto makeKeeper = [this](const auto& cancelled)
    {
        return keeper(cancelled);
    };

    const auto onSystemLooked = [this]
    {
        looked();
    };

    m_system =
        std::make_unique<SystemRunner>(m_scheduler, std::move(wish), m_make ? m_make : makeKeeper, onSystemLooked);
    m_system->look();
}

void SystemDesk::looked()
{
    for (const auto& c : m_system->last()->changes)
    {
        m_voice.record(c.what == "failed" ? "warn" : "info", {},
                       "operating system: " + c.id + ": " + c.what + (c.why.empty() ? "" : " (" + c.why + ")"));
    }

    for (const auto& c : m_system->last()->changes)
    {
        if (SystemReport::tells(c.what))
        {
            m_reports->happened({ c.id, c.what, c.why });
        }
    }

    m_reports->system();
    m_voice.event("systemChanged", base::Json(base::Json::Object{}));

    if (!m_settings.onTrial())
    {
        return;
    }

    m_looked = m_link.outbox().begun();
    m_link.outbox().flushFresh();
}

// The server took a report. That proves new settings only once the operating system is as they say, and with an
// exchange that began after that: the answer to an earlier one says nothing about, say, a firewall that is on since.
bool SystemDesk::proves() const
{
    if (!m_system || !m_settings.onTrial())
    {
        return true;
    }

    return m_looked && !m_system->busy() && m_link.outbox().begun() > *m_looked;
}

SystemReport::States SystemDesk::states() const
{
    const bool kept = m_system && m_system->wished().apply != SystemItems::Apply::Off && m_system->last();

    return kept ? m_system->last()->states : SystemReport::States{};
}

bool SystemDesk::confirm()
{
    if (m_system && !SystemKeeper::confirm(SystemRecordFile::at(m_config.stateDir + SystemRecordFile::kName)))
    {
        m_voice.log("error", {}, "cannot write " + m_config.stateDir + SystemRecordFile::kName);
        return false;
    }

    return true;
}

void SystemDesk::settled()
{
    if (!m_system)
    {
        return;
    }

    m_system->setOnTrial(false);

    if (!m_system->wished().giveBack.empty())
    {
        m_system->look(); // which waits for this
    }
}

} // namespace updraft::agent
