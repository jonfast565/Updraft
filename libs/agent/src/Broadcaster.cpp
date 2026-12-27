#include "Broadcaster.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace updraft::agent
{

Broadcaster::~Broadcaster()
{
#ifdef _WIN32
    if (valid())
    {
        ::closesocket(m_fd);
    }
#else
    if (valid())
    {
        ::close(m_fd);
    }
#endif
}

} // namespace updraft::agent
