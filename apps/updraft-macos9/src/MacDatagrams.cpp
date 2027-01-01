#include "MacDatagrams.h"

#include <algorithm>
#include <cstring>
#include <Devices.h>
#include <Files.h>
#include <Memory.h>
#include <Resources.h>

namespace updraft::macos9
{

std::unique_ptr<legacy::Datagrams> MacDatagrams::open(const MacTcp::Idle& idle)
{
    std::unique_ptr<MacDatagrams> out(new MacDatagrams(idle));

    return out->create() ? std::move(out) : nullptr;
}

bool MacDatagrams::create()
{
    if (OpenDriver("\p.IPP", &m_driver) != noErr)
    {
        return false;
    }

    UdpBlock p = block(UdpBlock::Create);
    p.with.create.buffer = m_buffer.data();
    p.with.create.size = m_buffer.size();

    if (finish(p) != noErr)
    {
        return false;
    }

    m_stream = p.stream;
    return true;
}

MacDatagrams::~MacDatagrams()
{
    if (m_stream)
    {
        UdpBlock p = block(UdpBlock::Release);

        PBControlSync(reinterpret_cast<ParmBlkPtr>(&p));
    }
}

bool MacDatagrams::shout(const std::string& text, int port)
{
    wdsEntry pieces[2] =
    {
        {
            std::uint16_t(text.size()),
            const_cast<Ptr>(text.data())
        },
        {
            0,
            nullptr
        }
    };

    UdpBlock p = block(UdpBlock::Write);
    p.with.write.host = 0xffffffff;
    p.with.write.port = std::uint16_t(port);
    p.with.write.pieces = reinterpret_cast<char*>(pieces);
    p.with.write.checksum = 1;

    return finish(p) == noErr;
}

std::string MacDatagrams::next(int milliseconds)
{
    UdpBlock p = block(UdpBlock::Read);
    p.with.read.seconds = std::uint16_t(std::max(2, milliseconds / 1000));

    if (finish(p) != noErr || p.with.read.length == 0)
    {
        return {};
    }

    const std::string text(p.with.read.text, std::min<std::size_t>(p.with.read.length, kMost));
    UdpBlock back = block(UdpBlock::Return);
    back.with.read.text = p.with.read.text;

    finish(back);
    return text;
}

UdpBlock MacDatagrams::block(short what) const
{
    UdpBlock p;

    std::memset(&p, 0, sizeof p);
    p.driver = m_driver;
    p.what = what;
    p.stream = m_stream;
    return p;
}

short MacDatagrams::finish(UdpBlock& p) const
{
    const volatile short& result = p.result;

    p.result = inProgress;
    PBControlAsync(reinterpret_cast<ParmBlkPtr>(&p));

    while (result > 0)
    {
        m_idle();
    }

    return result;
}

} // namespace updraft::macos9
