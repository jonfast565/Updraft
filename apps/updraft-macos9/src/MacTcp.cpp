#include "MacTcp.h"

#include "MacSystem.h"
#include "Mixed.h"
#include "updraft/legacy/Address.h"

#include <algorithm>
#include <array>
#include <cstring>

#include <Devices.h>
#include <Files.h>
#include <Memory.h>
#include <Resources.h>

namespace updraft::macos9
{

namespace
{

// The names of servers. The lookup is 68k code in a resource that Mac OS keeps with its TCP/IP control panel ('dnrp'); how it is
// found and called is Apple's dnr.c.
class Resolver
{
public:
    Resolver()
    {
        if (!load(kControlPanelFolderType, 'ztcp') && !load(kSystemFolderType, 'mtcp') &&
            !load(kControlPanelFolderType, 'mtcp'))
        {
            return;
        }

        m_open = short(call(kOpen, 1L, 0L)) == noErr;
    }

    ~Resolver()
    {
        if (m_open)
        {
            call(kClose, 2L); // gives up what is still being looked up
        }

        if (m_code)
        {
            DisposeHandle(m_code);
        }
    }

    Resolver(const Resolver&) = delete;

    std::optional<std::uint32_t> find(const std::string& name, int patience, const MacTcp::Idle& idle)
    {
        static const UniversalProcPtr done = Mixed::routine(&found, kFound);

        if (!m_open || !done)
        {
            return std::nullopt;
        }

        std::string text = name;
        const long now = call(kFind, 3L, text.data(), &m_answer, done, &m_answered);

        const auto limit = TickCount() + patience * 60;
        bool on = true;
        while (on && short(now) == cacheFault && !m_answered && TickCount() < limit)
        {
            on = idle();
        }

        const bool ok = short(now) == noErr || (short(now) == cacheFault && m_answered && m_answer.result == noErr);
        return ok && m_answer.addresses[0] ? std::optional<std::uint32_t>(m_answer.addresses[0]) : std::nullopt;
    }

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
    bool load(OSType folder, OSType creator)
    {
        short volume;
        long directory;

        if (!MacSystem::folder(folder, &volume, &directory))
        {
            return false;
        }

        Str255 name;
        for (short i = 1; i < 2000; ++i)
        {
            CInfoPBRec p;
            std::memset(&p, 0, sizeof p);
            p.hFileInfo.ioNamePtr = name;
            p.hFileInfo.ioVRefNum = volume;
            p.hFileInfo.ioDirID = directory;
            p.hFileInfo.ioFDirIndex = i;

            if (PBGetCatInfoSync(&p) != noErr)
            {
                return false;
            }

            constexpr int kIsFolder = 16;
            if (p.hFileInfo.ioFlAttrib & kIsFolder || p.hFileInfo.ioFlFndrInfo.fdType != 'cdev' ||
                p.hFileInfo.ioFlFndrInfo.fdCreator != creator)
            {
                continue;
            }

            if (take(volume, directory, name))
            {
                return true;
            }
        }

        return false;
    }

    bool take(short volume, long directory, const unsigned char* name)
    {
        const short before = CurResFile(), file = HOpenResFile(volume, directory, name, fsRdPerm);

        if (file == -1)
        {
            return false;
        }

        m_code = Get1IndResource('dnrp', 1);

        if (m_code)
        {
            DetachResource(m_code);
            MoveHHi(m_code);
            HLock(m_code);
        }

        CloseResFile(file);
        UseResFile(before);
        return m_code != nullptr;
    }

    Handle m_code = nullptr;
    bool m_open = false;
    Answer m_answer = {};
    volatile char m_answered = 0;
};

class Socket : public legacy::Stream
{
public:
    Socket(int patience, const MacTcp::Idle& idle)
        : m_patience(patience),
          m_idle(idle)
    {}

    ~Socket() override // the driver must let go of m_buffer
    {
        if (!m_stream)
        {
            return;
        }

        order(TCPAbort);
        TCPiopb p = block(TCPRelease);
        PBControlSync(reinterpret_cast<ParmBlkPtr>(&p));
    }

    bool open(std::string* why)
    {
        if (OpenDriver("\p.IPP", &m_driver) != noErr)
        {
            *why = "this Mac has no network (see the TCP/IP control panel)";
            return false;
        }

        TCPiopb p = block(TCPCreate);
        p.csParam.create.rcvBuff = m_buffer.data();
        p.csParam.create.rcvBuffLen = m_buffer.size();

        if (finish(p) != noErr)
        {
            *why = "no connection is free";
            return false;
        }

        m_stream = p.tcpStream;
        return true;
    }

    bool connect(std::uint32_t address, int port)
    {
        TCPiopb p = block(TCPActiveOpen);
        auto& o = p.csParam.open;
        o.ulpTimeoutValue = o.commandTimeoutValue = Byte(m_patience);
        o.ulpTimeoutAction = 1; // gives up
        o.validityFlags = timeoutValue | timeoutAction;
        o.remoteHost = address;
        o.remotePort = tcp_port(port);
        return finish(p) == noErr;
    }

    std::ptrdiff_t read(char* to, std::size_t max) override
    {
        TCPiopb p = block(TCPRcv);
        auto& r = p.csParam.receive;
        r.commandTimeoutValue = Byte(m_patience);
        r.rcvBuff = to;
        r.rcvBuffLen = std::uint16_t(std::min<std::size_t>(max, 8 * 1024));
        const OSErr e = finish(p);

        if (e == connectionClosing)
        {
            return 0;
        }

        return e == noErr && r.rcvBuffLen > 0 ? std::ptrdiff_t(r.rcvBuffLen) : -1;
    }

    bool write(const char* from, std::size_t count) override
    {
        for (std::size_t n; count > 0; from += n, count -= n)
        {
            n = std::min<std::size_t>(count, 8 * 1024);

            wdsEntry pieces[2] =
            {
                {
                    std::uint16_t(n),
                    const_cast<Ptr>(from)
                },
                {
                    0,
                    nullptr
                }
            };

            TCPiopb p = block(TCPSend);
            auto& s = p.csParam.send;
            s.ulpTimeoutValue = Byte(m_patience);
            s.ulpTimeoutAction = 1;
            s.validityFlags = timeoutValue | timeoutAction;
            s.pushFlag = 1;
            s.wdsPtr = reinterpret_cast<Ptr>(pieces);

            if (finish(p) != noErr)
            {
                return false;
            }
        }

        return true;
    }

    bool finish() override { return true; }

private:
    TCPiopb block(short what) const
    {
        TCPiopb p;
        std::memset(&p, 0, sizeof p);
        p.ioCRefNum = m_driver;
        p.csCode = what;
        p.tcpStream = m_stream;
        return p;
    }

    OSErr order(short what)
    {
        TCPiopb p = block(what);
        return PBControlSync(reinterpret_cast<ParmBlkPtr>(&p));
    }

    // `p` and what it points at stay the driver's until it has answered. It should give up by itself, but Mac OS 9 waits for ever
    // for a server that does not answer; ending the connection ends that.
    OSErr finish(TCPiopb& p)
    {
        const volatile OSErr& result = p.ioResult;
        p.ioResult = inProgress;
        PBControlAsync(reinterpret_cast<ParmBlkPtr>(&p));

        const auto limit = TickCount() + (m_patience + 2) * 60;
        bool ended = false;
        while (result > 0)
        {
            const bool on = m_idle();
            if (!ended && m_stream && (!on || TickCount() > limit))
            {
                order(TCPAbort);
                ended = true;
            }
        }

        return result;
    }

    int m_patience;
    MacTcp::Idle m_idle;
    short m_driver = 0;
    StreamPtr m_stream = nullptr;
    std::array<char, 16 * 1024> m_buffer;
};

} // namespace

std::optional<std::uint32_t> MacTcp::address(const std::string& server, int patience, const Idle& idle)
{
    if (const auto number = legacy::Address::ipv4(server))
    {
        return number;
    }

    static std::string lastName; // every file of an update comes from the same server
    static std::uint32_t last = 0;

    if (server == lastName)
    {
        return last;
    }

    const auto found = Resolver().find(server, patience, idle);

    if (found)
    {
        lastName = server;
        last = *found;
    }

    return found;
}

std::unique_ptr<legacy::Stream> MacTcp::connect(const std::string& server, int port, int patience, const Idle& idle,
                                                std::string* why)
{
    auto s = std::make_unique<Socket>(patience, idle);

    if (!s->open(why))
    {
        return nullptr;
    }

    const auto to = address(server, patience, idle);

    if (!to)
    {
        *why = "that name is not known";
        return nullptr;
    }

    if (s->connect(*to, port))
    {
        return s;
    }

    *why = "nobody answers on port " + std::to_string(port);
    return nullptr;
}

} // namespace updraft::macos9
