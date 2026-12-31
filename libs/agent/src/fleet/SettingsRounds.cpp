#include "SettingsRounds.h"

#include "updraft/agent/ReportOutbox.h"
#include "updraft/agent/TrustKeeper.h"

#include "FleetLink.h"
#include "SystemDesk.h"
#include "updraft/agent/CentralSettings.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/base/Time.h"
#include "updraft/model/SettingsSchema.h"
#include "updraft/settings/OwnSettings.h"

#include <algorithm>
#include <utility>

namespace updraft::agent
{

SettingsRounds::SettingsRounds(const Around& around, std::function<bool()> idle)
    : m_config(around.config),
      m_voice(around.voice),
      m_scheduler(around.scheduler),
      m_trust(around.trust),
      m_link(around.link),
      m_settings(around.settings),
      m_system(around.system),
      m_idle(std::move(idle)),
      m_settingsTimer(around.scheduler)
{
    const auto due = [this]
    {
        round();
    };

    m_settingsTimer.setCallback(due);
}

void SettingsRounds::begin()
{
    if (m_settings.onTrial())
    {
        m_settingsTimer.start(m_settingsEvery);
    }
}

void SettingsRounds::reached()
{
    if (!m_settings.onTrial())
    {
        return;
    }

    // First that nothing is to be put back any more. The other way round, settings that count could be taken for failed
    // ones.
    if (!m_system.confirm())
    {
        return;
    }

    m_settings.reached();
    m_link.outbox().setNewConnections(false);
    m_system.settled();
}

bool SettingsRounds::answered(const base::Json& answer)
{
    const std::string told = m_settings.seen().dump();
    const auto assigned = m_settings.serial(SettingsSchema::Part::Software);

    if (m_system.proves())
    {
        reached();
    }

    if (m_settings.take(answer["settings"], m_trust.trust(), m_link.machine(), base::Time::now()))
    {
        if (!std::exchange(m_reloadWanted, true))
        {
            reloadSoon();
        }
    }
    else if (m_settings.seen().dump() != told)
    {
        m_link.flushSoon(); // they stay, or were refused: the console should not wait hours to hear it
    }

    return m_settings.serial(SettingsSchema::Part::Software) != assigned;
}

void SettingsRounds::reloadSoon()
{
    const auto reload = [this]
    {
        reloadWhenIdle();
    };

    m_scheduler.post(reload);
}

// New settings are given half an hour to reach the server. Without it nobody could put them right from there.
void SettingsRounds::round()
{
    constexpr int kRounds = 6;

    if (m_reloadWanted)
    {
        return reloadWhenIdle();
    }

    if (!m_settings.onTrial())
    {
        return;
    }

    m_reloadWanted = ++m_settingsRounds >= kRounds && m_settings.giveUp();

    if (m_reloadWanted)
    {
        return reloadWhenIdle();
    }

    m_link.flush();
    m_settingsTimer.start(m_settingsEvery);
}

void SettingsRounds::reloadWhenIdle()
{
    if (!m_idle())
    {
        return m_settingsTimer.start(std::min(m_settingsEvery, std::chrono::milliseconds(15000)));
    }

    m_reloadWanted = false;
    m_voice.record("info", {}, "the agent starts again with new settings");
    m_voice.event("reloadPending", base::Json().set("own", m_ownFileChanged));
}

// The history says which settings, never what they are: one may be a password.
void SettingsRounds::ownFileChanged()
{
    std::string why;
    const auto text = base::Fs::readFile(m_config.file, CentralSettings::kMaxOwn, &why);
    const auto now = text ? base::Json::parse(*text, &why) : std::nullopt;

    if (!now)
    {
        return m_voice.log("error", {}, "the changed settings cannot be read: " + why);
    }

    const auto what = settings::OwnSettings::differences(base::Json::parse(m_config.own).value_or(base::Json()), *now);

    if (what.empty())
    {
        return;
    }

    m_voice.record("info", {}, "settings changed on this computer: " + base::Text::join(what, ", "));
    m_ownFileChanged = true;

    if (std::exchange(m_reloadWanted, true))
    {
        return;
    }

    reloadSoon();
}

} // namespace updraft::agent
