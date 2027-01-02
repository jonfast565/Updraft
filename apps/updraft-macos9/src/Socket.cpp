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

    TCPiopb piopb = block(TCPRelease);

    PBControlSync(reinterpret_cast<ParmBlkPtr>(&piopb));
}

bool Socket::open(std::string* why)
{
    if (OpenDriver("\p.IPP", &m_driver) != noErr)
    {
        *why = "this Mac has no network (see the TCP/IP control panel)";

        return false;
    }

    TCPiopb piopb = block(TCPCreate);
    piopb.csParam.create.rcvBuff = m_buffer.data();
    piopb.csParam.create.rcvBuffLen = m_buffer.size();

    if (finish(piopb) != noErr)
    {
        *why = "no connection is free";

        return false;
    }

    m_stream = piopb.tcpStream;
    return true;
}

bool Socket::connect(std::uint32_t address, int port)
{
    TCPiopb piopb = block(TCPActiveOpen);
    auto& open = piopb.csParam.open;
    open.ulpTimeoutValue = open.commandTimeoutValue = Byte(m_patience);
    open.ulpTimeoutAction = 1; // gives up
    open.validityFlags = timeoutValue | timeoutAction;
    open.remoteHost = address;
    open.remotePort = tcp_port(port);

    return finish(piopb) == noErr;
}

std::ptrdiff_t Socket::read(char* to, std::size_t max)
{
    TCPiopb piopb = block(TCPRcv);
    auto& receive = piopb.csParam.receive;
    receive.commandTimeoutValue = Byte(m_patience);
    receive.rcvBuff = to;
    receive.rcvBuffLen = std::uint16_t(std::min<std::size_t>(max, 8 * 1024));
    const OSErr error = finish(piopb);

    if (error == connectionClosing)
    {
        return 0;
    }

    return error == noErr && receive.rcvBuffLen > 0 ? std::ptrdiff_t(receive.rcvBuffLen) : -1;
}

// An end, or a connection that is none any more, is something to read, too.
legacy::Stream::Ready Socket::ready()
{
    constexpr Byte kEstablished = 8;
    TCPiopb piopb = block(TCPStatus);

    if (PBControlSync(reinterpret_cast<ParmBlkPtr>(&piopb)) != noErr)
    {
        return Ready::Yes;
    }

    const auto& status = piopb.csParam.status;

    return status.amtUnreadData > 0 || status.connectionState != kEstablished ? Ready::Yes : Ready::No;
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

        TCPiopb piopb = block(TCPSend);
        auto& send = piopb.csParam.send;
        send.ulpTimeoutValue = Byte(m_patience);
        send.ulpTimeoutAction = 1;
        send.validityFlags = timeoutValue | timeoutAction;
        send.pushFlag = 1;
        send.wdsPtr = reinterpret_cast<Ptr>(pieces);

        if (finish(piopb) != noErr)
        {
            return false;
        }
    }

    return true;
}

TCPiopb Socket::block(short what) const
{
    TCPiopb piopb;

    std::memset(&piopb, 0, sizeof piopb);
    piopb.ioCRefNum = m_driver;
    piopb.csCode = what;
    piopb.tcpStream = m_stream;
    return piopb;
}

OSErr Socket::finish(TCPiopb& p)
{
    const volatile OSErr& result = p.ioResult;

    p.ioResult = inProgress;
    PBControlAsync(reinterpret_cast<ParmBlkPtr>(&p));

    // Most of it is done in less than the 1/60 second that the other programs' turn takes.
    for (const auto soon = TickCount() + 1; result > 0 && TickCount() < soon;)
    {
    }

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
