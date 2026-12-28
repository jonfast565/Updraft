#include "Listener.h"

#include "support/Bytes.h"
#include "support/DeadlineTimer.h"
#include "support/ElapsedTimer.h"
#include "support/Env.h"
#include "support/Log.h"
#include "support/Random.h"
#include "support/Regex.h"
#include "support/RegexMatch.h"
#include "support/RegexMatchIterator.h"
#include "support/Sys.h"
#include "support/Uuid.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Sha256.h"
#include "updraft/fleet/CommandContext.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet/CommandVerifier.h"
#include "updraft/fleet/SentCommand.h"
#include "updraft/fleet/SerialsJson.h"
#include "updraft/fleet/VerifiedCommand.h"

#include <doctest/doctest.h>

#include <cerrno>
#include <cmath>
#include <cstring>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif
#include <cstring>

using namespace updraft;
using namespace updraft::agent;

Listener::Listener()
    : m_fd(::socket(AF_INET, SOCK_DGRAM, 0))
{
    sockaddr_in address{};
    address.sin_family = AF_INET;

    inet_pton(AF_INET, "127.0.0.1", &address.sin_addr);
    REQUIRE(::bind(m_fd, reinterpret_cast<const sockaddr*>(&address), sizeof address) == 0);

    socklen_t n = sizeof address;

    REQUIRE(::getsockname(m_fd, reinterpret_cast<sockaddr*>(&address), &n) == 0);
    m_port = ntohs(address.sin_port);

#ifdef _WIN32
    u_long on = 1;

    ::ioctlsocket(m_fd, FIONBIO, &on);
#else
    ::fcntl(m_fd, F_SETFL, O_NONBLOCK);
#endif
}

const std::vector<std::string>& Listener::packets()
{
    char buf[512];
    for (long n; (n = long(::recv(m_fd, buf, sizeof buf, 0))) > 0;)
    {
        m_packets.emplace_back(buf, std::size_t(n));
    }

    return m_packets;
}
