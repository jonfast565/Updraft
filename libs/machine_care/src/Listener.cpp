#include "updraft/machine_care/Listener.h"

#include "UfwRule.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <array>
#include <cstddef>

namespace updraft::agent
{

using base::Text;

// "10.0.0.1:22", "[::]:22", "*:22", "127.0.0.53%lo:53": the port, or 0 where only this computer gets there.
int Listener::openPort(const std::string& address)
{
    const std::size_t colon = address.rfind(':');
    std::int64_t port = 0;

    if (colon == std::string::npos || !Text::toInt64(address.substr(colon + 1), &port) || port < 1 || port > 65535)
    {
        return 0;
    }

    const std::string host = address.substr(0, colon);
    const bool here = host.starts_with("127.") || host.starts_with("[127.") || host.starts_with("[::1]") ||
                      host.starts_with("[::1%") || host == "::1" || host.ends_with("%lo") ||
                      host.starts_with("[::ffff:127.");

    return here ? 0 : int(port);
}

bool Listener::needed(const std::vector<std::string>& more) const
{
    static constexpr std::array<std::string_view, 11> kRemote
    {
        "sshd", "dropbear", "xrdp", "gnome-remote-de", "krdpserver", "krfb", "x11vnc", "vino", "tigervnc",
        "screensharing", "updraft"
    };

    const std::string low = Text::lower(program);

    if (remote || program == "systemd")
    {
        return true; // systemd waits for the one it starts then, often sshd
    }

    if (!udp && (port == 22 || port == 3389 || port == 5900))
    {
        return true; // whoever holds the socket for them
    }

    if (std::ranges::find(more, program) != more.end())
    {
        return true;
    }

    if (udp && port >= 32768)
    {
        return false; // of a question it asked itself
    }

    const auto matches = [&](std::string_view p)
    {
        return low.starts_with(p);
    };

    return std::ranges::any_of(kRemote, matches);
}

bool Listener::holds(std::string_view ports, int port)
{
    for (const std::string& one : Text::split(ports, ','))
    {
        const std::string trimmed = Text::trimmed(one);
        const std::size_t to = trimmed.find_first_of(":-");
        std::int64_t from = 0;
        std::int64_t until = 0;

        if (!Text::toInt64(trimmed.substr(0, to), &from))
        {
            continue;
        }

        if (to == std::string::npos)
        {
            until = from;
        }
        else if (!Text::toInt64(trimmed.substr(to + 1), &until))
        {
            continue;
        }

        if (port >= from && port <= until)
        {
            return true;
        }
    }

    return false;
}

std::vector<Listener> Listener::fromSs(std::string_view text)
{
    std::vector<Listener> all;

    for (const std::string& line : Text::split(text, '\n'))
    {
        const auto words = base::Text::words(line);

        if (words.size() < 6 || (words[0] != "tcp" && words[0] != "udp"))
        {
            continue;
        }

        Listener listener;
        listener.port = openPort(words[4]);
        listener.udp = words[0] == "udp";

        if (listener.port == 0)
        {
            continue;
        }

        // users:(("sshd",pid=7,fd=3),("systemd",pid=1,fd=99)): any of them may be the one that matters
        const std::size_t users = line.find("users:(");
        const auto names = Text::split(users == std::string::npos ? "" : line.substr(users), '"');

        for (std::size_t i = 1; i < names.size(); i += 2)
        {
            listener.program = names[i];
            all.push_back(listener);
        }

        if (names.size() < 2)
        {
            listener.program = "port";
            all.push_back(listener);
        }
    }

    return all;
}

std::vector<Listener> Listener::fromLsof(std::string_view text)
{
    std::vector<Listener> all;

    Listener now;
    for (const std::string& line : Text::split(text, '\n'))
    {
        if (line.size() < 2)
        {
            continue;
        }

        const std::string value = line.substr(1);
        if (line[0] == 'p')
        {
            now = {};
            Text::toUInt64(value, &now.pid);
        }
        else if (line[0] == 'c')
        {
            now.program = value;
        }
        else if (line[0] == 'n' && (now.port = openPort(value)) != 0)
        {
            all.push_back(now);
        }
    }

    return all;
}

} // namespace updraft::agent
