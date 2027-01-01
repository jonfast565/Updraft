// +--------------------------------------------------------------------------------------------------+
// | File:        UdpBlock.h                                                                          |
// | Description: What the MacTCP driver is asked with for UDP ("MacTCP Programmer's Guide", chapter  |
// |              3): the toolchain's headers have only the part for TCP.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdint>

namespace updraft::macos9
{

#pragma pack(push, 2)

// What the MacTCP driver is asked with for UDP ("MacTCP Programmer's Guide", chapter 3): the toolchain's headers have
// only the part for TCP.
struct UdpBlock
{
    enum What : short
    {
        Create = 20,
        Read = 21,
        Return = 22, // the buffer of a read
        Write = 23,
        Release = 24
    };

    struct ForCreate
    {
        char* buffer;
        std::uint32_t size;
        void* notify;
        std::uint16_t port; // 0: any, and then it says which
        char* user;
        std::uint16_t lastPort;
    };

    struct ForWrite
    {
        std::uint16_t reserved;
        std::uint32_t host;
        std::uint16_t port;
        char* pieces; // as for TCPSend
        std::uint8_t checksum;
        std::uint8_t pad;
        std::uint16_t length;
        char* user;
        std::uint16_t localPort;
    };

    struct ForRead
    {
        std::uint16_t seconds; // at least 2
        std::uint32_t host;
        std::uint16_t port;
        char* text;
        std::uint16_t length;
        std::uint16_t secondStamp;
        char* user;
        std::uint32_t toHost;
        std::uint16_t toPort;
    };

    char head[12];
    void* completion;
    short result;
    char* name;
    short volume;
    short driver;
    short what;
    void* stream;

    union
    {
        ForCreate create;
        ForWrite write;
        ForRead read;
    } with;
};

#pragma pack(pop)

} // namespace updraft::macos9
