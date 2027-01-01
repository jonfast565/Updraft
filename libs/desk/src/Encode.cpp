#include "Encode.h"

#include "Kind.h"
#include "updraft/desk/InputEvent.h"
#include "Writer.h"

#include <cmath>

namespace updraft::desk
{

std::string Encode::operator()(const M::Ready& m) const
{
    Writer writer(kReady);

    writer.u8(std::uint8_t(m.fps)).u8(std::uint8_t(m.codecs.size()));

    for (const Codec c : m.codecs)
    {
        writer.u8(std::uint8_t(c));
    }

    if (m.lighter)
    {
        writer.u8(1);
    }

    return writer.take();
}

std::string Encode::operator()(const InputEvent& e) const
{
    Writer writer(kInput);

    writer.u8(std::uint8_t(e.kind));

    switch (e.kind)
    {
    case InputEvent::Kind::Move:
        writer.u8(std::uint8_t(e.display)).u32(Writer::part(e.x)).u32(Writer::part(e.y));
        break;
    case InputEvent::Kind::Button:
        writer.u8(std::uint8_t(e.button)).u8(e.down);
        break;
    case InputEvent::Kind::Scroll:
        writer.u32(Writer::lines(e.dx)).u32(Writer::lines(e.dy));
        break;
    case InputEvent::Kind::Key:
        writer.u16(e.usage).u8(e.down);
        break;
    case InputEvent::Kind::Text:
        writer.text(e.text);
        break;
    }

    return writer.take();
}

std::string Encode::operator()(const M::Welcome& m) const
{
    Writer writer(kWelcome);

    writer.u8(m.scope == Scope::Control)
        .u8(m.macros)
        .text(m.whyNot)
        .u32(m.seconds)
        .u8(std::uint8_t(m.display))
        .text(m.backend)
        .u8(std::uint8_t(m.displays.size()));

    for (const Display& d : m.displays)
    {
        writer.text(d.name).u32(std::uint32_t(d.width)).u32(std::uint32_t(d.height)).u8(d.primary);
    }

    if (m.lighter)
    {
        writer.u8(m.pointerApart ? 2 : 1);
    }

    return writer.take();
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

std::string Encode::operator()(const M::SoundOffer& m) const
{
    Writer writer(kSoundOffer);

    for (const std::string& why : m.whyNot)
    {
        writer.text(why);
    }

    for (const auto* list : { &m.speakers, &m.microphones })
    {
        writer.u8(std::uint8_t(list->size()));

        for (const sound::SoundDevice& d : *list)
        {
            writer.text(d.id).text(d.name).u8(d.primary);
        }
    }

    return writer.take();
}

std::string Encode::operator()(const M::Moves& m) const
{
    Writer writer(kMoves);

    writer.u8(std::uint8_t(m.display | (m.ack ? kWithAck : 0)));

    if (m.ack)
    {
        writer.u32(m.ack);
    }

    writer.u8(std::uint8_t(m.steps.size()));

    for (const auto& [x, y] : m.steps)
    {
        writer.small(x).small(y);
    }

    return writer.take();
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
