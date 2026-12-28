#include "MacTcp.h"

#include "Mixed.h"
#include "Resolver.h"
#include "Socket.h"
#include "updraft/legacy/Address.h"

#include <cstring>
#include <Devices.h>
#include <Files.h>
#include <Memory.h>
#include <Resources.h>

namespace updraft::macos9
{

std::optional<std::uint32_t> MacTcp::address(const std::string& server, int patience, const Idle& idle)
{
    if (const auto number = legacy::Address::ipv4(server))
    {
        return number;
    }

    static std::string lastName; // every file of an update comes from the same server
    static std::uint32_t last = 0;

    if (server == lastName)
    {
        return last;
    }

    const auto found = Resolver().find(server, patience, idle);

    if (found)
    {
        lastName = server;
        last = *found;
    }

    return found;
}

std::unique_ptr<legacy::Stream> MacTcp::connect(const std::string& server, int port, int patience, const Idle& idle,
                                                std::string* why)
{
    auto socket = std::make_unique<Socket>(patience, idle);

    if (!socket->open(why))
    {
        return nullptr;
    }

    const auto to = address(server, patience, idle);

    if (!to)
    {
        *why = "that name is not known";

        return nullptr;
    }

    if (socket->connect(*to, port))
    {
        return socket;
    }

    *why = "nobody answers on port " + std::to_string(port);

    return nullptr;
}

} // namespace updraft::macos9
