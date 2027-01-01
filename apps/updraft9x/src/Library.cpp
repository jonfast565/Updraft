#include "Library.h"

#include <winsock.h> // before windows.h, which would bring Winsock 2
#include <cstdio>
#include <windows.h>
#include <string>
#include <type_traits>

namespace updraft::win9x
{

const Library* Library::get(std::string* why)
{
    static Library library;
    static const bool started = library.start();

    if (!started)
    {
        *why = "this computer has no network (TCP/IP is not installed)";
    }

    return started ? &library : nullptr;
}

bool Library::start()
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

    find(sendto, "sendto");
    find(setsockopt, "setsockopt");

    WSADATA data;

    return find(startup, "WSAStartup") && find(socket, "socket") && find(connect, "connect") &&
           find(select, "select") && find(send, "send") && find(recv, "recv") && find(closesocket, "closesocket") &&
           find(ioctlsocket, "ioctlsocket") && find(inet_addr, "inet_addr") && find(gethostbyname, "gethostbyname") &&
           find(htons, "htons") && find(lastError, "WSAGetLastError") && startup(MAKEWORD(1, 1), &data) == 0;
}

} // namespace updraft::win9x
