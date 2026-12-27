#include "Socket.h"

#include <algorithm>
#include <MixedMode.h>
#include <cstring>
#include <Devices.h>
#include <Files.h>
#include <Memory.h>
#include <Resources.h>

namespace updraft::macos9
{

Socket::~Socket()
{
    if (!m_stream)
    {
        return;
    }

    order(TCPAbort);
    TCPiopb p = block(TCPRelease);
    PBControlSync(reinterpret_cast<ParmBlkPtr>(&p));
}

bool Socket::open(std::string* why)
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

bool Socket::connect(std::uint32_t address, int port)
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

std::ptrdiff_t Socket::read(char* to, std::size_t max)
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

bool Socket::write(const char* from, std::size_t count)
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

TCPiopb Socket::block(short what) const
{
    TCPiopb p;
    std::memset(&p, 0, sizeof p);
    p.ioCRefNum = m_driver;
    p.csCode = what;
    p.tcpStream = m_stream;
    return p;
}

OSErr Socket::finish(TCPiopb& p)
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

} // namespace updraft::macos9
