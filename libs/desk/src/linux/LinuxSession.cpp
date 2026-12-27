#include "LinuxSession.h"

#include "updraft/base/Process.h"
#include "updraft/base/Text.h"

#include <cstdlib>

namespace updraft::desk
{

SessionState LinuxSession::parse(std::string_view properties)
{
    std::string active;
    std::string locked;

    for (const std::string& line : base::Text::split(properties, '\n'))
    {
        if (line.starts_with("Active="))
        {
            active = line.substr(7);
        }

        if (line.starts_with("LockedHint="))
        {
            locked = line.substr(11);
        }
    }

    if ((active != "yes" && active != "no") || (locked != "yes" && locked != "no"))
    {
        return SessionState::Unknown;
    }

    if (locked == "yes")
    {
        return SessionState::Locked;
    }

    return active == "yes" ? SessionState::Active : SessionState::NoUser;
}

SessionState LinuxSession::judge(SessionState logind, std::string_view desktop)
{
    if (logind != SessionState::Active)
    {
        return logind;
    }

    for (const std::string& name : base::Text::split(desktop, ':'))
    {
        if (name == "GNOME" || name == "KDE")
        {
            return SessionState::Active;
        }
    }

    return SessionState::Unknown;
}

SessionState LinuxSession::ask()
{
    const auto env = [](const char* name)
    {
        const char* v = std::getenv(name);
        return std::string(v ? v : "");
    };

    const std::string id = env("XDG_SESSION_ID"); // absent for an app systemd started: "auto" is the user's own session
    base::Process::Options options;
    options.timeoutMs = 3000;
    options.maxOutput = 4096;
    const auto result = base::Process::run(
        "loginctl", { "show-session", id.empty() ? "auto" : id, "-p", "Active", "-p", "LockedHint" }, options);
    return result.ok() ? judge(parse(result.output), env("XDG_CURRENT_DESKTOP")) : SessionState::Unknown;
}

// Asking takes a few milliseconds, too long for every picture: the first question is answered on the spot, and the
// thread asks again as long as somebody wants to know.
SessionState LinuxSession::state()
{
    std::unique_lock lock(m_lock);
    m_asked = Clock::now();

    if (m_watching)
    {
        return m_state;
    }

    if (m_thread.joinable())
    {
        m_thread.join(); // it has said it is finished
    }

    m_state = ask();
    m_watching = true;
    const auto work = [this]
    {
        watch();
    };

    m_thread = std::thread(work);
    return m_state;
}

void LinuxSession::watch()
{
    std::unique_lock lock(m_lock);
    while (!m_wake.wait_for(lock, std::chrono::milliseconds(250),
                            [this]
                            {
                                return m_over;
                            }))
    {
        if (Clock::now() - m_asked > std::chrono::seconds(2))
        {
            break;
        }

        lock.unlock();
        const SessionState state = ask();
        lock.lock();
        m_state = state;
    }

    m_watching = false;
}

LinuxSession::~LinuxSession()
{
    {
        const std::lock_guard lock(m_lock);
        m_over = true;
    }

    m_wake.notify_all();

    if (m_thread.joinable())
    {
        m_thread.join();
    }
}

} // namespace updraft::desk
