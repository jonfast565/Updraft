// +--------------------------------------------------------------------------------------------------+
// | File:        Socket.h                                                                            |
// | Description: The few socket calls the std transport makes, on POSIX and Windows.                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/httpserver/Peer.h"

#include <cstddef>
#include <cstdint>
#include <string>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <netdb.h>
#include <sys/socket.h>
#endif

namespace updraft::http
{

// The few socket calls the std transport makes, on POSIX and Windows.
class Socket
{
public:
    static int listenOn(const std::string& address, std::uint16_t port, std::string* err); // -1 on failure
    static std::uint16_t localPort(int fd);
    static bool isV6(int fd);
    static Peer peerOf(int fd);
    static int accept(int listener, Peer* peer = nullptr);        // -1 when there is nothing to accept
    static long receive(int fd, char* buf, std::size_t size);     // >0 bytes, 0 end of stream, -1 would block, -2 error
    static long send(int fd, const char* data, std::size_t size); // bytes sent, -1 would block, -2 error
    static void shutdownWrite(int fd);
    static void close(int fd);

private:
    static Peer peerOf(const sockaddr_storage& a);
    static void prepare(int fd); // non-blocking, close-on-exec, no SIGPIPE
    static bool wouldBlock();
    static std::string lastError();
    static bool bindTo(int fd, const addrinfo& where);
};

} // namespace updraft::http
