// +--------------------------------------------------------------------------------------------------+
// | File:        Library.h                                                                           |
// | Description: WSOCK32.DLL's functions, by the names it exports.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <winsock.h> // before windows.h, which would bring Winsock 2
#include <cstdio>
#include <windows.h>
#include <string>

namespace updraft::win9x
{

// WSOCK32.DLL's functions, by the names it exports.
class Library
{
public:
    static const Library* get(std::string* why);

    decltype(&::socket) socket = nullptr;
    decltype(&::connect) connect = nullptr;
    decltype(&::select) select = nullptr;
    decltype(&::send) send = nullptr;
    decltype(&::recv) recv = nullptr;
    // null where there are none: then nobody is asked where the server is
    decltype(&::sendto) sendto = nullptr;
    decltype(&::setsockopt) setsockopt = nullptr;
    decltype(&::closesocket) closesocket = nullptr;
    decltype(&::ioctlsocket) ioctlsocket = nullptr;
    decltype(&::inet_addr) inet_addr = nullptr;
    decltype(&::gethostbyname) gethostbyname = nullptr;
    decltype(&::htons) htons = nullptr;
    decltype(&::WSAGetLastError) lastError = nullptr;

private:
    bool start();
};

} // namespace updraft::win9x
