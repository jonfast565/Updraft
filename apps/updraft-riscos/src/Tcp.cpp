#include "Tcp.h"

#include <netdb.h>
#include <sys/socket.h>

namespace updraft::riscos
{

std::unique_ptr<legacy::Stream> Tcp::connect(const std::string& server, int port, int patience,
                                             const Socket::Pause& pause, std::string* why)
{
    addrinfo hints = {};
    addrinfo* found = nullptr;
    hints.ai_family = AF_INET; // its internet modules know no other
    hints.ai_socktype = SOCK_STREAM;

    if (getaddrinfo(server.c_str(), std::to_string(port).c_str(), &hints, &found) != 0)
    {
        *why = "that name is not known";

        return nullptr;
    }

    std::unique_ptr<Socket> out;

    for (const addrinfo* a = found; a; a = a->ai_next)
    {
        out = std::make_unique<Socket>(patience, pause);

        if (out->connect(*a))
        {
            break;
        }

        out.reset();
    }

    freeaddrinfo(found);

    if (!out)
    {
        *why = "nobody answers on port " + std::to_string(port);
    }

    return out;
}

} // namespace updraft::riscos
