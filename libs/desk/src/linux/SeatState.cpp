#include "SeatState.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"

namespace updraft::desk
{

std::string SeatState::session(std::string_view seat)
{
    for (const std::string& line : base::Text::split(seat, '\n'))
    {
        if (line.starts_with("ACTIVE="))
        {
            return line.substr(7);
        }
    }

    return {};
}

SessionState SeatState::judge(std::string_view properties)
{
    bool person = false;
    bool locked = false;

    for (const std::string& line : base::Text::split(properties, '\n'))
    {
        if (line == "Class=user" || line == "Class=user-early")
        {
            person = true;
        }

        if (line == "LockedHint=yes")
        {
            locked = true;
        }
    }

    return !person ? SessionState::NoUser : locked ? SessionState::Locked : SessionState::Active;
}

// Asked for several times a second; loginctl takes a few milliseconds.
SessionState SeatState::state()
{
    const auto now = Clock::now();

    if (m_asked != Clock::time_point{} && now - m_asked < std::chrono::milliseconds(700))
    {
        return m_state;
    }

    m_asked = now;

    const std::string id = session(base::Fs::readFile("/run/systemd/seats/seat0", 64 * 1024).value_or(std::string()));

    if (id.empty())
    {
        return m_state = SessionState::NoUser;
    }

    base::Process::Options options;
    options.timeoutMs = 3000;
    options.maxOutput = 4096;
    const auto result =
        base::Process::run("loginctl", { "show-session", id, "-p", "Class", "-p", "LockedHint" }, options);

    return m_state = judge(result.ok() ? result.output : std::string());
}

} // namespace updraft::desk
