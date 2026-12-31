#include "SystemCare.h"

#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/legacy/Computer.h"
#include "updraft/legacy/State.h"
#include "updraft/legacy/SystemAccess.h"
#include "updraft/legacy/SystemSettings.h"
#include "updraft/model/SettingsKeeper.h"
#include "updraft/model/SystemItems.h"

#include <chrono>
#include <string>
#include <utility>
#include <vector>

namespace updraft::legacy
{

using base::Json;

SystemCare::SystemCare(Common& common)
    : m_common(common)
{}

SystemKeeper SystemCare::systemKeeper()
{
    const SystemKeeper::Store store
    {
        [this]
        {
            return m_common.state.kept;
        },
        [this](const std::string& text)
        {
            State next = m_common.state;
            next.kept = text;
            std::string why;

            return m_common.save(std::move(next), &why);
        }
    };

    const SystemAccess* access = m_common.host.system();

    Computer* computer = m_common.host.computer();
    if (!access || !computer || !computer->administrator())
    {
        return { store, {}, access ? access->system() : "", access ? "own-user" : "not-here" };
    }

    return { store, SystemSettings::parts(m_common.host, m_common.folder), access->system() };
}

void SystemCare::keepSystem()
{
    if (m_common.takesOver || std::exchange(m_looked, true))
    {
        return;
    }

    if (m_common.config.system.apply == SystemItems::Apply::Off && m_common.state.kept.empty())
    {
        return forgetSystem();
    }

    m_common.host.working("Looking at the system's settings");

    const SystemKeeper::Wish wish
    {
        m_common.config.system,
        SystemKeeper::locked(m_common.config.locks),
        SettingsKeeper::parse(m_common.state.settings).onTrial()
    };

    const auto out = systemKeeper().pass(
        wish, std::chrono::duration_cast<std::chrono::seconds>(m_common.host.now().time_since_epoch()).count());

    if (m_common.config.system.apply == SystemItems::Apply::Off)
    {
        return forgetSystem();
    }

    noteSystem(out);
}

// Nothing is kept, so nothing is told any more.
void SystemCare::forgetSystem()
{
    if (m_common.state.system.empty())
    {
        return;
    }

    State next = m_common.state;

    next.system.clear();

    std::string why;

    m_common.save(std::move(next), &why);
}

// What the server hasn't heard yet stays in it. Nothing new is the same report: it is not told again.
void SystemCare::noteSystem(const SystemKeeper::Outcome& out)
{
    const auto before = SystemReport::read(Json::parse(m_common.state.system).value_or(Json()));

    SystemReport now
    {
        base::Time::toIso(m_common.host.now()), out.states, before ? before->events : std::vector<SystemReport::Event>()
    };

    const std::size_t had = now.events.size();

    if (m_common.membership)
    {
        addEvents(out, &now);
    }

    if (before && before->states == now.states && now.events.size() == had)
    {
        return;
    }

    State next = m_common.state;
    next.system = now.states.empty() && now.events.empty() ? std::string() : now.toJson().dump();
    std::string why;

    m_common.save(std::move(next), &why);
}

void SystemCare::addEvents(const SystemKeeper::Outcome& out, SystemReport* report)
{
    for (const auto& change : out.changes)
    {
        if (SystemReport::tells(change.what) && report->events.size() < SystemReport::kMostEvents)
        {
            report->events.push_back({ change.id, change.what, change.why });
        }
    }
}

// The server answered with these settings in force: there is no way back any more, and it has heard what was done.
void SystemCare::systemTold()
{
    std::string why;

    const auto keptText = [this]
    {
        return m_common.state.kept;
    };

    const auto keepText = [this, &why](const std::string& text)
    {
        State next = m_common.state;
        next.kept = text;

        return m_common.save(std::move(next), &why);
    };

    SystemKeeper::confirm({ keptText, keepText });

    auto told = SystemReport::read(Json::parse(m_common.state.system).value_or(Json()));

    if (!told || told->events.empty())
    {
        return;
    }

    told->events.clear();

    State next = m_common.state;
    next.system = told->toJson().dump();

    m_common.save(std::move(next), &why);
}

} // namespace updraft::legacy
