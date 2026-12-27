#include "Encode.h"

#include "Kind.h"
#include "updraft/desk/InputEvent.h"
#include "Writer.h"

#include <cmath>

namespace updraft::desk
{

std::string Encode::operator()(const M::Ready& m) const
{
    Writer w(kReady);
    w.u8(std::uint8_t(m.fps)).u8(std::uint8_t(m.codecs.size()));

    for (const Codec c : m.codecs)
    {
        w.u8(std::uint8_t(c));
    }

    if (m.lighter)
    {
        w.u8(1);
    }

    return w.take();
}

std::string Encode::operator()(const InputEvent& e) const
{
    Writer w(kInput);
    w.u8(std::uint8_t(e.kind));

    switch (e.kind)
    {
    case InputEvent::Kind::Move:
        w.u8(std::uint8_t(e.display)).u32(Writer::part(e.x)).u32(Writer::part(e.y));
        break;
    case InputEvent::Kind::Button:
        w.u8(std::uint8_t(e.button)).u8(e.down);
        break;
    case InputEvent::Kind::Scroll:
        w.u32(Writer::lines(e.dx)).u32(Writer::lines(e.dy));
        break;
    case InputEvent::Kind::Key:
        w.u16(e.usage).u8(e.down);
        break;
    case InputEvent::Kind::Text:
        w.text(e.text);
        break;
    }

    return w.take();
}

std::string Encode::operator()(const M::Welcome& m) const
{
    Writer w(kWelcome);
    w.u8(m.scope == Scope::Control)
        .u8(m.macros)
        .u32(m.seconds)
        .u8(std::uint8_t(m.display))
        .text(m.backend)
        .u8(std::uint8_t(m.displays.size()));

    for (const Display& d : m.displays)
    {
        w.text(d.name).u32(std::uint32_t(d.width)).u32(std::uint32_t(d.height)).u8(d.primary);
    }

    if (m.lighter)
    {
        w.u8(m.pointerApart ? 2 : 1);
    }

    return w.take();
}

std::string Encode::operator()(const M::Video& m) const
{
    return Writer(kVideo)
        .u32(m.frame)
        .u8(std::uint8_t(m.codec))
        .u8(m.key)
        .u32(std::uint32_t(m.width))
        .u32(std::uint32_t(m.height))
        .u64(m.captured)
        .u32(m.total)
        .u32(m.offset)
        .raw(m.data)
        .take();
}

std::string Encode::operator()(const M::Moves& m) const
{
    Writer w(kMoves);
    w.u8(std::uint8_t(m.display | (m.ack ? kWithAck : 0)));

    if (m.ack)
    {
        w.u32(m.ack);
    }

    w.u8(std::uint8_t(m.steps.size()));

    for (const auto& [x, y] : m.steps)
    {
        w.small(x).small(y);
    }

    return w.take();
}

std::string Encode::operator()(const M::PointerLook& m) const
{
    return Writer(kPointerLook)
        .u16(std::uint16_t(m.width))
        .u16(std::uint16_t(m.height))
        .u16(std::uint16_t(m.hotX))
        .u16(std::uint16_t(m.hotY))
        .raw(m.data)
        .take();
}

} // namespace updraft::desk
