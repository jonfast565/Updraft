// What is looked up and not always there: the box that asks for a file, a file's version, and the network through
// WINSOCK.DLL.
#include "Arg.h"
#include "Export.h"
#include "Exports.h"
#include "Near.h"
#include "Set16.h"

#include <cstring>
#include <winsock.h>
#include <windows.h>
#include <commdlg.h>

using namespace updraft::win16;

namespace
{

struct __attribute__((packed)) File16
{
    std::uint32_t size;
    std::uint16_t owner;
    std::uint16_t instance;
    std::uint32_t filter;
    std::uint32_t custom;
    std::uint32_t customSize;
    std::uint32_t index;
    std::uint32_t file;
    std::uint32_t fileSize;
    std::uint32_t title;
    std::uint32_t titleSize;
    std::uint32_t folder;
    std::uint32_t caption;
    std::uint32_t flags;
    std::uint16_t nameAt;
    std::uint16_t endingAt;
    std::uint32_t ending;
    std::uint32_t data;
    std::uint32_t hook;
    std::uint32_t form;
};

static_assert(sizeof(File16) == 72);

struct __attribute__((packed)) Host16
{
    std::uint32_t name;
    std::uint32_t aliases;
    std::int16_t kind;
    std::int16_t length;
    std::uint32_t addresses;
};

#define N16(NAME) NEAR16("WINSOCK", NAME)

int s_started = 0; // WSAStartup's that worked

std::int32_t number(std::uint32_t r)
{
    return std::int16_t(r);
}

Set16* small(const fd_set* from, Set16& to)
{
    if (!from)
    {
        return nullptr;
    }

    to.count = std::uint16_t(from->fd_count);

    for (unsigned i = 0; i < from->fd_count; ++i)
    {
        to.all[i] = std::uint16_t(from->fd_array[i]);
    }

    return &to;
}

void big(fd_set* to, const Set16& from)
{
    if (!to)
    {
        return;
    }

    to->fd_count = from.count;

    for (unsigned i = 0; i < from.count; ++i)
    {
        to->fd_array[i] = from.all[i];
    }
}

}

extern "C"
{
    BOOL WINAPI near_GetOpenFileNameA(LPOPENFILENAMEA o)
    {
        File16 f = {};

        const auto lasting = [](const char* s, int which)
        {
            return s ? Near::through(s, which) : 0;
        };

        f.size = sizeof f;
        f.owner = std::uint16_t(reinterpret_cast<std::uint32_t>(o->hwndOwner));
        f.instance = Near::boot().instance;
        f.filter = lasting(o->lpstrFilter, 3);
        f.index = o->nFilterIndex;
        f.file = lasting(o->lpstrFile, 4);
        f.fileSize = o->nMaxFile;
        f.folder = lasting(o->lpstrInitialDir, 5);
        f.caption = lasting(o->lpstrTitle, 6);
        f.ending = lasting(o->lpstrDefExt, 7);
        f.flags = o->Flags & 0xffff;
        return NEAR16("COMMDLG", "GETOPENFILENAME")(P(&f)) & 0xffff;
    }

    DWORD WINAPI near_GetFileVersionInfoSizeA(LPCSTR file, LPDWORD none)
    {
        return NEAR16("VER", "GETFILEVERSIONINFOSIZE")(P(file), P(none));
    }

    BOOL WINAPI near_GetFileVersionInfoA(LPCSTR file, DWORD none, DWORD size, LPVOID to)
    {
        return NEAR16("VER", "GETFILEVERSIONINFO")(P(file), L(none), L(size), P(to)) & 0xffff;
    }

    BOOL WINAPI near_VerQueryValueA(LPCVOID all, LPCSTR which, LPVOID* to, PUINT length)
    {
        std::uint32_t at = 0;
        std::uint16_t n = 0;

        if (!(NEAR16("VER", "VERQUERYVALUE")(P(all), P(which), P(&at), P(&n)) & 0xffff))
        {
            return FALSE;
        }

        *to = static_cast<char*>(const_cast<void*>(all)) + (at & 0xffff);
        *length = n;

        return TRUE;
    }

    int WINAPI near_WSAStartup(WORD version, WSADATA* to)
    {
        char data[400] = {};
        const int out = number(N16("WSASTARTUP")(W(version), P(data)));

        std::memset(to, 0, sizeof *to);
        std::memcpy(to, data, 4);
        s_started += out == 0;
        return out;
    }

    // Windows 3.1 doesn't do it for a program that ends, and Winsock has places for a few only.
    void leaveNetwork()
    {
        for (; s_started > 0; --s_started)
        {
            N16("WSACLEANUP")();
        }
    }

    SOCKET WINAPI near_socket(int a, int b, int c)
    {
        return SOCKET(number(N16("SOCKET")(W(unsigned(a)), W(unsigned(b)), W(unsigned(c)))));
    }

    int WINAPI near_connect(SOCKET s, const sockaddr* to, int size)
    {
        return number(N16("CONNECT")(W(s), P(to), W(unsigned(size))));
    }

    int WINAPI near_send(SOCKET s, const char* from, int n, int how)
    {
        return int(number(N16("SEND")(W(s), P(from), W(unsigned(n > 0x4000 ? 0x4000 : n)), W(unsigned(how)))));
    }

    int WINAPI near_recv(SOCKET s, char* to, int n, int how)
    {
        return int(number(N16("RECV")(W(s), P(to), W(unsigned(n > 0x4000 ? 0x4000 : n)), W(unsigned(how)))));
    }

    int WINAPI near_sendto(SOCKET s, const char* from, int n, int how, const sockaddr* to, int size)
    {
        return number(N16("SENDTO")(W(s), P(from), W(unsigned(n)), W(unsigned(how)), P(to), W(unsigned(size))));
    }

    // Its numbers are two bytes long over there.
    int WINAPI near_setsockopt(SOCKET s, int level, int name, const char* value, int)
    {
        short v = short(*reinterpret_cast<const int*>(value));

        return number(N16("SETSOCKOPT")(W(s), W(unsigned(level)), W(unsigned(name)), P(&v), W(unsigned(sizeof v))));
    }

    int WINAPI near_closesocket(SOCKET s)
    {
        return number(N16("CLOSESOCKET")(W(s)));
    }

    int WINAPI near_ioctlsocket(SOCKET s, long what, u_long* v)
    {
        return number(N16("IOCTLSOCKET")(W(s), L(std::uint32_t(what)), P(v)));
    }

    unsigned long WINAPI near_inet_addr(const char* s)
    {
        return N16("INET_ADDR")(P(s));
    }

    u_short WINAPI near_htons(u_short v)
    {
        return u_short(v >> 8 | v << 8);
    }

    int WINAPI near_WSAGetLastError()
    {
        return number(N16("WSAGETLASTERROR")());
    }

    int WINAPI near_select(int, fd_set* a, fd_set* b, fd_set* c, const timeval* time)
    {
        Set16 x;
        Set16 y;
        Set16 z;
        const int out = number(N16("SELECT")(W(0u), P(small(a, x)), P(small(b, y)), P(small(c, z)), P(time)));

        if (out >= 0)
        {
            big(a, x);
            big(b, y);
            big(c, z);
        }

        return out;
    }

    hostent* WINAPI near_gethostbyname(const char* name)
    {
        static hostent out;
        static char address[8][4];
        static char* list[9];
        static char* none[1];
        static char itself[] = "";
        const auto* h = static_cast<const Host16*>(Near::flat(N16("GETHOSTBYNAME")(P(name))));

        if (!h)
        {
            return nullptr;
        }

        const auto* from = static_cast<const std::uint32_t*>(Near::flat(h->addresses));
        int n = 0;

        for (; n < 8 && from && from[n]; ++n)
        {
            std::memcpy(address[n], Near::flat(from[n]), 4);
            list[n] = address[n];
        }

        list[n] = nullptr;
        out.h_name = itself;
        out.h_aliases = none;
        out.h_addrtype = h->kind;
        out.h_length = h->length;
        out.h_addr_list = list;
        return &out;
    }
}

namespace updraft::win16
{

#define OF(NAME) { #NAME, reinterpret_cast<const void*>(&near_##NAME) }
static const Export s_dialogs[] = { OF(GetOpenFileNameA) };
static const Export s_version[] = { OF(GetFileVersionInfoA), OF(GetFileVersionInfoSizeA), OF(VerQueryValueA) };
static const Export s_sockets[] =
{
    OF(WSAGetLastError), OF(WSAStartup), OF(closesocket), OF(connect), OF(gethostbyname), OF(htons), OF(inet_addr),
    OF(ioctlsocket), OF(recv), OF(select), OF(send), OF(sendto), OF(setsockopt), OF(socket)
};

const Exports kDialogs =
{
    "COMDLG32",
    s_dialogs,
    sizeof s_dialogs / sizeof *s_dialogs
};

const Exports kVersion =
{
    "VERSION",
    s_version,
    sizeof s_version / sizeof *s_version
};

const Exports kSockets =
{
    "WSOCK32",
    s_sockets,
    sizeof s_sockets / sizeof *s_sockets
};

} // namespace updraft::win16
