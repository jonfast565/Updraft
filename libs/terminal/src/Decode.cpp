#include "Decode.h"

#include "Kind.h"
#include "updraft/terminal/Wire.h"

namespace updraft::terminal
{

Wire::Any Decode::body(std::uint8_t kind)
{
    switch (kind)
    {
    case kReady:
        return sized<M::Ready>();
    case kResize:
        return sized<M::Resize>();
    case kInput:
        return M::Input
        {
            data()
        };
    case kPing:
        return M::Ping
        {
            m_r.num<std::uint64_t>()
        };
    case kWelcome:
        return welcome();
    case kOutput:
        return M::Output
        {
            data()
        };
    case kPong:
        return M::Pong
        {
            m_r.num<std::uint64_t>()
        };
    case kExit:
        return M::Exit
        {
            std::int32_t(m_r.num<std::uint32_t>())
        };
    case kAck:
        return M::Ack
        {
            m_r.num<std::uint64_t>()
        };
    case kBye:
        return M::Bye
        {
            m_r.text(64)
        };
    default:
        m_r.check(false);
        return M::Bye{};
    }
}

} // namespace updraft::terminal
