#include "Tcp.h"

#include "Socket.h"

#include <cerrno>
#include <fcntl.h>
#include <netdb.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

namespace updraft::macosx
{

std::unique_ptr<legacy::Stream> Tcp::connect(const std::string& server, int port, int patience, std::string* why)
{
    addrinfo hints = {};
    addrinfo* found = nullptr;
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;

    if (getaddrinfo(server.c_str(), std::to_string(port).c_str(), &hints, &found) != 0)
    {
        *why = "that name is not known";

        return nullptr;
    }

    std::unique_ptr<Socket> uniquePtr;

    for (const addrinfo* a = found; a; a = a->ai_next)
    {
        // a name may have several addresses
        uniquePtr = std::make_unique<Socket>(a->ai_family, patience);

        if (uniquePtr->connect(*a))
        {
            break;
        }

        uniquePtr.reset();
    }

    freeaddrinfo(found);

    if (!uniquePtr)
    {
        *why = "nobody answers on port " + std::to_string(port);
    }

    return uniquePtr;
}

} // namespace updraft::macosx
