// +--------------------------------------------------------------------------------------------------+
// | File:        RawSocket.h                                                                         |
// | Description: A raw client connection (a Unix socket, or a named pipe on Windows), for peers that |
// |              do what the real clients never would.                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstring>
#ifdef _WIN32
#include <windows.h>
#include <aclapi.h>
#include <sddl.h>
#else
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#endif
#include <cerrno>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

using namespace updraft;
using namespace std::chrono_literals;

namespace updraft::test::ipc_cases
{

// A raw client connection (a Unix socket, or a named pipe on Windows), for peers that do what the real clients never
// would.
class RawSocket
{
public:
#ifdef _WIN32
    explicit RawSocket(const std::string& path, DWORD access = GENERIC_READ | GENERIC_WRITE)
    {
        m_h = CreateFileA(path.c_str(), access, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    }

    ~RawSocket()
    {
        if (ok())
        {
            CloseHandle(m_h);
        }
    }

    bool ok() const { return m_h != INVALID_HANDLE_VALUE; }

    bool write(const std::string& s)
    {
        DWORD n = 0;

        return WriteFile(m_h, s.data(), DWORD(s.size()), &n, nullptr) && n == s.size();
    }

    // What has arrived, without waiting.
    std::string readSome()
    {
        DWORD avail = 0;

        if (!PeekNamedPipe(m_h, nullptr, 0, nullptr, &avail, nullptr) || avail == 0)
        {
            return {};
        }

        std::string text(avail, '\0');
        DWORD n = 0;

        if (!ReadFile(m_h, text.data(), avail, &n, nullptr))
        {
            return {};
        }

        text.resize(n);
        return text;
    }

    HANDLE handle() const { return m_h; }

private:
    HANDLE m_h = INVALID_HANDLE_VALUE;
#else
    explicit RawSocket(const std::string& path)
    {
        m_fd = ::socket(AF_UNIX, SOCK_STREAM, 0);

        sockaddr_un address{};
        address.sun_family = AF_UNIX;

        std::memcpy(address.sun_path, path.c_str(), path.size() + 1);
        m_ok = ::connect(m_fd, reinterpret_cast<sockaddr*>(&address), sizeof address) == 0;

#ifdef SO_NOSIGPIPE
        const int one = 1;

        ::setsockopt(m_fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
    }

    ~RawSocket() { ::close(m_fd); }

    bool ok() const { return m_ok; }

    bool write(const std::string& s) { return ::send(m_fd, s.data(), s.size(), 0) == ssize_t(s.size()); }

    std::string readSome()
    {
        char buf[256];
        const ssize_t n = ::recv(m_fd, buf, sizeof buf, MSG_DONTWAIT);

        return n > 0 ? std::string(buf, std::size_t(n)) : std::string();
    }

private:
    int m_fd = -1;
    bool m_ok = false;
#endif
};

} // namespace updraft::test::ipc_cases

using namespace updraft::test::ipc_cases;
