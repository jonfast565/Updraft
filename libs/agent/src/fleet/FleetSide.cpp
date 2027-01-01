#include "FleetSide.h"

#include "../Rounds.h"
#include "../software/AssignedKeeper.h"
#include "../software/ProductList.h"

#include <chrono>
#include <optional>
#include <string>
#include <utility>

namespace updraft::agent
{

FleetSide::FleetSide(const Around& around)
    : m_around(around),
      m_parts(around.parts)
{
    makeLink();
    makeSettings();
}

void FleetSide::makeLink()
{
    FleetLink::Host host;

    host.fields = [this]
    {
        return m_state->fields();
    };

    host.lacks = [this]
    {
        return m_state->lacks();
    };

    host.answered = [this](const base::Json& answer)
    {
        answered(answer);
    };

    host.commands = [this](const base::Json& envelopes)
    {
        m_inbox->take(envelopes);
    };

    host.trustTaken = [this](bool newer)
    {
        trustTaken(newer);
    };

    host.mayListen = [this]
    {
        return !m_around.rounds.metered();
    };

    host.hinted = [this](std::optional<std::chrono::steady_clock::time_point> check)
    {
        m_around.rounds.hinted(check);
    };

    const auto& [config, db, voice, scheduler, http, access, trust, rounds, commands, parts, catalogue, policy,
                 installs, releases, work] = m_around;

    const auto seek = [this](const auto& question, const auto& enough, const auto& stop)
    {
        return m_around.access.seek(question, enough, stop); // a test may have put another one there by then
    };

    m_link = std::make_unique<FleetLink>(FleetLink::Around
    {
        config,
        db,
        voice,
        scheduler,
        http,
        trust,
        seek
    },
                                         std::move(host));
    m_results = std::make_unique<CommandResults>(config, *m_link, installs);
    m_nearby = std::make_unique<NearbyDesk>(config, voice, scheduler, trust, *m_link, installs);
}

// Settings: the fleet's, this machine's own, and how the operating system follows them.
void FleetSide::makeSettings()
{
    const Around& a = m_around;

    const auto record = [this](const std::string& level, const std::string& message)
    {
        m_around.voice.record(level, {}, message);
    };

    m_settings = std::make_unique<CentralSettings>(a.config, record);
    m_system = std::make_unique<SystemDesk>(SystemDesk::Around
    {
        a.config,
        a.voice,
        a.scheduler,
        *m_link,
        *m_settings,
        m_parts.reports,
        a.access.machine,
        a.access.system
    });

    const auto mayStartAnew = [this]
    {
        return idle();
    };

    m_settingsRounds = std::make_unique<SettingsRounds>(
        SettingsRounds::Around
        {
            a.config,
            a.voice,
            a.scheduler,
            a.trust,
            *m_link,
            *m_settings,
            *m_system
        },
        mayStartAnew);
}

void FleetSide::connect(SoftwareDesk& software)
{
    const Around& a = m_around;
    CommandInbox::Host host;

    m_software = &software;

    host.checking = [this]
    {
        return m_around.policy->checking();
    };

    host.checkSoon = [this]
    {
        m_around.rounds.checkSoon();
    };

    m_inbox = std::make_unique<CommandInbox>(
        a.db, a.config, CommandInbox::Around
        {
            a.trust,
            a.voice,
            *m_link,
            *m_results,
            a.commands,
            m_parts.told
        },
        std::move(host));
    m_state = std::make_unique<MachineState>(
        MachineState::Around
        {
            a.config,
            a.db,
            *m_link,
            a.trust,
            *m_settings,
            a.access.relay,
            m_inbox,
            a.catalogue,
            a.policy,
            a.releases,
            m_parts.sessions,
            m_parts.self,
            m_parts.adminTerms
        },
        software.products());
}

bool FleetSide::idle() const
{
    return !m_around.rounds.busy() && !(m_parts.sessions && m_parts.sessions->active()) &&
           m_around.work->inTheWay().empty();
}

void FleetSide::trustTaken(bool newer)
{
    m_nearby->share();

    if (newer)
    {
        m_link->trustChanged();
        m_parts.reports->trust(); // only then: what is queued here goes out at once
    }
}

void FleetSide::answered(const base::Json& answer)
{
    if (m_settingsRounds->answered(answer))
    {
        m_software->changed();
        m_around.rounds.checkSoon(); // what is assigned may have been published a moment ago
    }

    if (m_parts.self)
    {
        m_parts.self->advised(answer);
    }

    m_link->renew(answer["certificate"]);

    if (m_parts.sessions)
    {
        m_parts.sessions->take(answer["tickets"]);
    }
}

// The machine as a whole: when something of it changed.
void FleetSide::report()
{
    m_parts.reports->all();
    m_state->reportTerms();
    m_software->assigned().report();
    m_state->report();
}

} // namespace updraft::agent
