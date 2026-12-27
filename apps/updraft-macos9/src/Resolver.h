// +--------------------------------------------------------------------------------------------------+
// | File:        Resolver.h                                                                          |
// | Description: The names of servers.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "MacTcp.h"

#include <MixedMode.h>
#include <cstring>
#include <Devices.h>
#include <Files.h>
#include <Memory.h>
#include <Resources.h>

namespace updraft::macos9
{

// The names of servers. The lookup is 68k code in a resource that Mac OS keeps with its TCP/IP control panel ('dnrp');
// how it is found and called is Apple's dnr.c.
class Resolver
{
public:
    Resolver();

    ~Resolver();

    Resolver(const Resolver&) = delete;

    std::optional<std::uint32_t> find(const std::string& name, int patience, const MacTcp::Idle& idle);

private:
#pragma pack(push, 2)

    struct Answer
    {
        long result;
        char name[255];
        unsigned long addresses[4];
    };

#pragma pack(pop)
    static_assert(sizeof(Answer) == 276);

    // The code is a 68K C function whose arguments are all four bytes.
    template <typename... Args>
    long call([[maybe_unused]] unsigned long kind, Args... args)
    {
#ifdef __m68k__
        return reinterpret_cast<long (*)(Args...)>(*m_code)(args...);
#else
        return CallUniversalProc(reinterpret_cast<UniversalProcPtr>(*m_code), kind, args...);
#endif
    }

    // What Mixed Mode must know of each call: two bits for every parameter of four bytes, from bit 6 on
    enum : unsigned long
    {
        kReturnsShort = kCStackBased | kTwoByteCode << 4,
        kOpen = kReturnsShort | 0xful << kStackParameterPhase,
        kClose = kReturnsShort | 0x3ul << kStackParameterPhase,
        kFind = kReturnsShort | 0x3fful << kStackParameterPhase,
        kFound = kPascalStackBased | 0xful << kStackParameterPhase,
    };

    static pascal void found(Answer*, char* answered)
    {
        *answered = 1;
    } // may come at any moment: it only leaves a mark

    // The first file of this kind that has the code. The code stays when the file is closed.
    bool load(OSType folder, OSType creator);

    bool take(short volume, long directory, const unsigned char* name);

    Handle m_code = nullptr;
    bool m_open = false;
    Answer m_answer = {};
    volatile char m_answered = 0;
};

} // namespace updraft::macos9
