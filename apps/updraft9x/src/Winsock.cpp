#include <winsock.h> // before windows.h, which would bring Winsock 2

#include "Winsock.h"

#include <algorithm>
#include <utility>
#include <windows.h>

namespace updraft::win9x
{

namespace
{

// WSOCK32.DLL's functions, by the names it exports.
class Library
{
public:
    static const Library* get(std::string* why)
    {
        static Library library;
        static const bool started = library.start();

        if (!started)
        {
            *why = "this computer has no network (TCP/IP is not installed)";
        }

        return started ? &library : nullptr;
    }

    decltype(&::socket) socket = nullptr;
    decltype(&::connect) connect = nullptr;
    decltype(&::select) select = nullptr;
    decltype(&::send) send = nullptr;
    decltype(&::recv) recv = nullptr;
    decltype(&::closesocket) closesocket = nullptr;
    decltype(&::ioctlsocket) ioctlsocket = nullptr;
    decltype(&::inet_addr) inet_addr = nullptr;
    decltype(&::gethostbyname) gethostbyname = nullptr;
    decltype(&::htons) htons = nullptr;
    decltype(&::WSAGetLastError) lastError = nullptr;

private:
    bool start()
    {
        const HMODULE dll = LoadLibraryA("wsock32.dll"); // stays loaded
        decltype(&::WSAStartup) startup = nullptr;
        const auto find = [dll](auto& f, const char* name)
        {
            f = dll ? reinterpret_cast<std::remove_reference_t<decltype(f)>>(
                          reinterpret_cast<void*>(GetProcAddress(dll, name)))
                    : nullptr;
            return f != nullptr;
        };

        WSADATA data;
        return find(startup, "WSAStartup") && find(socket, "socket") && find(connect, "connect") &&
               find(select, "select") && find(send, "send") && find(recv, "recv") && find(closesocket, "closesocket") &&
               find(ioctlsocket, "ioctlsocket") && find(inet_addr, "inet_addr") &&
               find(gethostbyname, "gethostbyname") && find(htons, "htons") && find(lastError, "WSAGetLastError") &&
               startup(MAKEWORD(1, 1), &data) == 0;
    }
};

// A socket that never blocks for longer than it should.
class Socket : public legacy::Stream
{
public:
    Socket(const Library& w, int patience, Winsock::GoOn goOn)
        : m_w(w),
          m_patience(patience),
          m_goOn(std::move(goOn)),
          m_s(w.socket(AF_INET, SOCK_STREAM, 0))
    {}

    ~Socket() override
    {
        if (m_s != INVALID_SOCKET)
        {
            m_w.closesocket(m_s);
        }
    }

    bool connect(unsigned long address, int port, std::string* why)
    {
        sockaddr_in to{};
        to.sin_family = AF_INET;
        to.sin_addr.s_addr = address;
        to.sin_port = m_w.htons(static_cast<unsigned short>(port));

        unsigned long on = 1;
        if (m_s == INVALID_SOCKET || m_w.ioctlsocket(m_s, FIONBIO, &on) != 0)
        {
            *why = "no connection is free";
            return false;
        }

        if (m_w.connect(m_s, reinterpret_cast<const sockaddr*>(&to), sizeof to) == 0)
        {
            return true;
        }

        if (m_w.lastError() == WSAEWOULDBLOCK && ready(true))
        {
            return true;
        }

        *why = "nobody answers on port " + std::to_string(port);
        return false;
    }

    std::ptrdiff_t read(char* to, std::size_t max) override
    {
        return ready(false) ? m_w.recv(m_s, to, int(std::min<std::size_t>(max, 16 * 1024)), 0) : -1;
    }

    bool write(const char* from, std::size_t count) override
    {
        while (count > 0)
        {
            const int n = ready(true) ? m_w.send(m_s, from, int(std::min<std::size_t>(count, 16 * 1024)), 0) : -1;

            if (n <= 0)
            {
                return false;
            }

            from += n;
            count -= std::size_t(n);
        }

        return true;
    }

    bool finish() override { return true; }

private:
    bool ready(bool writing) const
    {
        for (const DWORD began = GetTickCount(); GetTickCount() - began < DWORD(m_patience) * 1000;)
        {
            fd_set ok, bad;
            ok.fd_count = bad.fd_count = 1;
            ok.fd_array[0] = bad.fd_array[0] = m_s;

            const timeval step{ 0, 20 * 1000 };
            if (const int n =
                    m_w.select(0, writing ? nullptr : &ok, writing ? &ok : nullptr, writing ? &bad : nullptr, &step);
                n != 0)
            {
                return n > 0 && ok.fd_count > 0; // `bad`: a connection that failed
            }

            if (!m_goOn())
            {
                return false;
            }
        }

        return false;
    }

    const Library& m_w;
    int m_patience;
    Winsock::GoOn m_goOn;
    SOCKET m_s;
};

} // namespace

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
