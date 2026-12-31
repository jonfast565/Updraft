#include "LinuxScreen.h"

#include "updraft/agent_sessions/SessionHelper.h"
#include "updraft/base/Environment.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"

namespace updraft::agent
{

namespace
{

using base::Fs;
using base::Process;

}

bool LinuxScreen::holds(const ipc::Peer& peer) const
{
    const auto seat = base::Fs::readFile("/run/systemd/seats/seat0", 64 * 1024);

    if (!seat || !peer.known)
    {
        return false;
    }

    for (const std::string& line : base::Text::split(*seat, '\n'))
    {
        if (line == "ACTIVE_UID=" + std::to_string(peer.uid))
        {
            return true;
        }
    }

    return false;
}

// By that person's own systemd, which knows their display: GNOME and KDE tell it at login.
std::string LinuxScreen::startFor(const std::string& program, const std::vector<std::string>& args) const
{
    const auto seat = Fs::readFile("/run/systemd/seats/seat0", 64 * 1024);
    std::string uid;

    for (const std::string& line : base::Text::split(seat.value_or(std::string()), '\n'))
    {
        if (line.starts_with("ACTIVE_UID="))
        {
            uid = line.substr(11);
        }
    }

    if (uid.empty() || uid == "0" || uid.find_first_not_of("0123456789") != std::string::npos)
    {
        return "nobody is logged in at the screen";
    }

    std::vector<std::string> all{ "--machine=" + uid + "@.host", "--user", "--collect", "--quiet", "--", program };

    all.insert(all.end(), args.begin(), args.end());

    std::string why;

    return Process::startDetached("systemd-run", all, {}, &why) ? std::string() : why;
}

std::string LinuxScreen::startHelper(const std::string& ipcName, const std::string& pass) const
{
    const std::string exe = SessionHelper::program(Process::executableDir());

    if (exe.empty())
    {
        return "updraft-desk is not installed beside the agent";
    }

    auto environment = base::Environment::system();

    environment.insert("UPDRAFT_DESK_PASS", pass);

    std::string why;

    return Process::startDetached(exe, { "--socket", ipcName }, {}, environment, &why) ? std::string() : why;
}

void LinuxScreen::lock() const
{
    std::string why;

    Process::startDetached("loginctl", { "lock-sessions" }, {}, &why);
}

std::vector<std::string> LinuxScreen::appPlaces() const
{
    return
    {
        "/../window/bin/updraft", "/updraft", "/../updraft/updraft"
    }; // from the package updraft-window (OwnParts)
}

std::vector<std::string> LinuxScreen::helperPlaces() const
{
    return { "/updraft-desk", "/../updraft-desk/updraft-desk" };
}

} // namespace updraft::agent
