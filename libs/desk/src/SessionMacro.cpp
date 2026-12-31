#include "SessionMacro.h"

#include <utility>

namespace updraft::desk
{

void SessionMacro::play(fleet::Macro macro)
{
    stop("replaced"); // joins the thread of the last one

    const std::lock_guard lock(m_lock);

    m_desktop.releaseAll();

    const auto report = [this](const Progress& p)
    {
        tell(p);
    };

    {
        // Made and announced in one step under the session's lock: an end either is seen here or finds the player.
        const std::scoped_lock both(m_host.lock, m_playerLock);

        if (m_host.over())
        {
            return;
        }

        m_player = std::make_shared<MacroPlayer>(m_desktop, report);
        m_running = true;
    }

    auto work = [this, player = m_player, macro = std::move(macro)]
    {
        run(*player, macro);
    };

    m_thread = std::thread(std::move(work));
}

void SessionMacro::run(MacroPlayer& player, const fleet::Macro& macro)
{
    const Progress progress = player.play(macro);

    m_host.count(progress);
    m_running = false;
    tell(progress);
}

void SessionMacro::tell(const Progress& p)
{
    m_paused = p.running && p.paused;
    m_host.tell(p);
}

void SessionMacro::stop(const std::string& reason)
{
    const std::lock_guard lock(m_lock);

    signal(reason);

    if (m_thread.joinable())
    {
        m_thread.join();
    }

    const std::lock_guard quick(m_playerLock);

    m_player.reset();
}

void SessionMacro::signal(const std::string& reason)
{
    const std::lock_guard lock(m_playerLock);

    if (m_player)
    {
        m_player->stop(reason);
    }
}

void SessionMacro::resume()
{
    const std::lock_guard lock(m_playerLock);

    if (m_player)
    {
        m_player->resume();
    }
}

} // namespace updraft::desk
