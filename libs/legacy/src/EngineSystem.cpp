// How the operating system is to be, by the settings below `system`: looked at once in each run, before the fleet
// server hears from this computer.
#include "updraft/legacy/Engine.h"

#include "updraft/legacy/Computer.h"
#include "updraft/legacy/SystemSettings.h"
#include "updraft/model/SettingsKeeper.h"
#include "updraft/model/SystemReport.h"

#include <chrono>
#include <utility>

namespace updraft::legacy
{

using base::Json;

SystemKeeper Engine::systemKeeper()
{
    const SystemKeeper::Store store
    {
        [this]
        {
            return m_state.kept;
        },
        [this](const std::string& text)
        {
            State next = m_state;
            next.kept = text;
            std::string why;

            return save(std::move(next), &why);
        }
    };

    const SystemAccess* access = m_host.system();

    Computer* computer = m_host.computer();
    if (!access || !computer || !computer->administrator())
    {
        return { store, {}, access ? access->system() : "", access ? "own-user" : "not-here" };
    }

    return { store, SystemSettings::parts(m_host, m_folder), access->system() };
}

void Engine::keepSystem()
{
    if (m_takesOver || std::exchange(m_looked, true))
    {
        return;
    }

    if (m_config.system.apply == SystemItems::Apply::Off && m_state.kept.empty())
    {
        return forgetSystem();
    }

    m_host.working("Looking at the system's settings");

    const SystemKeeper::Wish wish
    {
        m_config.system,
        SystemKeeper::locked(m_config.locks),
        SettingsKeeper::parse(m_state.settings).onTrial()
    };

    const auto out = systemKeeper().pass(
        wish, std::chrono::duration_cast<std::chrono::seconds>(m_host.now().time_since_epoch()).count());

    if (m_config.system.apply == SystemItems::Apply::Off)
    {
        return forgetSystem();
    }

    noteSystem(out);
}

// Nothing is kept, so nothing is told any more.
void Engine::forgetSystem()
{
    if (m_state.system.empty())
    {
        return;
    }

    State next = m_state;

    next.system.clear();

    std::string why;

    save(std::move(next), &why);
}

// What the server hasn't heard yet stays in it. Nothing new is the same report: it is not told again.
void Engine::noteSystem(const SystemKeeper::Outcome& out)
{
    const auto before = SystemReport::read(Json::parse(m_state.system).value_or(Json()));

    SystemReport now
    {
        base::Time::toIso(m_host.now()), out.states, before ? before->events : std::vector<SystemReport::Event>()
    };

    const std::size_t had = now.events.size();

    if (m_membership)
    {
        addEvents(out, &now);
    }

    if (before && before->states == now.states && now.events.size() == had)
    {
        return;
    }

    State next = m_state;
    next.system = now.states.empty() && now.events.empty() ? std::string() : now.toJson().dump();
    std::string why;

    save(std::move(next), &why);
}

void Engine::addEvents(const SystemKeeper::Outcome& out, SystemReport* report)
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
void Engine::systemTold()
{
    std::string why;

    const auto keptText = [this]
    {
        return m_state.kept;
    };

    const auto keepText = [this, &why](const std::string& text)
    {
        State next = m_state;
        next.kept = text;

        return save(std::move(next), &why);
    };

    SystemKeeper::confirm({ keptText, keepText });

    auto told = SystemReport::read(Json::parse(m_state.system).value_or(Json()));

    if (!told || told->events.empty())
    {
        return;
    }

    told->events.clear();

    State next = m_state;
    next.system = told->toJson().dump();

    save(std::move(next), &why);
}

} // namespace updraft::legacy
