#include "Winsock.h"

#include "Library.h"
#include "Socket.h"

#include <winsock.h> // before windows.h, which would bring Winsock 2
#include <windows.h>

namespace updraft::win9x
{

std::unique_ptr<legacy::Stream> Winsock::connect(const std::string& server, int port, int patience, GoOn goOn,
                                                 std::string* why)
{
    const Library* w = Library::get(why);

    if (!w)
    {
        return nullptr;
    }

    unsigned long address = w->inet_addr(server.c_str());

    if (address == INADDR_NONE)
    {
        const hostent* found = w->gethostbyname(server.c_str());

        if (!found || found->h_addrtype != AF_INET || !found->h_addr_list[0])
        {
            *why = "that name is not known";
            return nullptr;
        }

        address = *reinterpret_cast<const unsigned long*>(found->h_addr_list[0]);
    }

    auto s = std::make_unique<Socket>(*w, patience, std::move(goOn));
    return s->connect(address, port, why) ? std::move(s) : nullptr;
}

} // namespace updraft::win9x
