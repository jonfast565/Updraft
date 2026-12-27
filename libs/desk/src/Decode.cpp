#include "Decode.h"

#include "Encode.h"
#include "Kind.h"
#include "Reader.h"
#include "updraft/desk/Codecs.h"
#include "updraft/desk/Wire.h"

#include <cmath>

namespace updraft::desk
{

Decode::M::Ready Decode::ready(Reader& r)
{
    M::Ready m;
    m.fps = r.u8(60);
    r.check(m.fps >= 1);
    const int n = r.u8(8);
    r.check(n >= 1);

    for (int i = 0; i < n; ++i)
    {
        m.codecs.push_back(codec(r));
    }

    if (r.more())
    {
        m.lighter = r.u8(1) == 1;
    }

    return m;
}

InputEvent Decode::input(Reader& r)
{
    const int kind = r.u8(5);
    const auto button = [&r]
    {
        const int b = r.u8(4);
        return MouseButton(b);
    };

    switch (InputEvent::Kind(kind))
    {
    case InputEvent::Kind::Move:
    {
        const int d = r.u8(15);
        const double x = r.part();
        return InputEvent::move(d, x, r.part());
    }
    case InputEvent::Kind::Button:
    {
        const MouseButton b = button();
        return InputEvent::press(b, r.flag());
    }
    case InputEvent::Kind::Scroll:
    {
        const double dx = r.lines();
        return InputEvent::scroll(dx, r.lines());
    }
    case InputEvent::Kind::Key:
    {
        const auto k = r.num<std::uint16_t>();
        r.check(k >= 4 && k <= 0xE7);
        return InputEvent::key(k, r.flag());
    }
    case InputEvent::Kind::Text:
        return InputEvent::type(r.text(8000));
    }

    r.check(false);
    return {};
}

Decode::M::Welcome Decode::welcome(Reader& r)
{
    M::Welcome m;
    m.scope = r.flag() ? Scope::Control : Scope::View;
    m.macros = r.flag();
    m.seconds = r.num<std::uint32_t>();
    m.display = r.u8(15);
    m.backend = r.text(40);

    const int n = r.u8(16);
    for (int i = 0; i < n; ++i)
    {
        Display d;
        d.name = r.text(200);
        const auto width = r.num<std::uint32_t>(), height = r.num<std::uint32_t>();
        r.check(width <= 100000 && height <= 100000);
        d.width = int(width);
        d.height = int(height);
        d.primary = r.flag();
        m.displays.push_back(std::move(d));
    }

    if (r.more())
    {
        const int how = r.u8(2);
        r.check(how >= 1);
        m.lighter = true;
        m.pointerApart = how == 2;
    }

    return m;
}

Decode::M::Video Decode::video(Reader& r)
{
    M::Video m;
    m.frame = r.num<std::uint32_t>();
    m.codec = codec(r);
    m.key = r.flag();
    const auto w = r.num<std::uint32_t>(), h = r.num<std::uint32_t>();
    r.check(w <= Codecs::kMaxSide && h <= Codecs::kMaxSide && Codecs::validSize(int(w), int(h)));
    m.width = int(w);
    m.height = int(h);
    m.captured = r.num<std::uint64_t>();
    m.total = r.num<std::uint32_t>();
    m.offset = r.num<std::uint32_t>();
    m.data = r.rest();
    r.check(!m.data.empty() && m.data.size() <= M::kChunk && m.total <= M::kMaxVideo);
    r.check(m.offset <= m.total && m.data.size() <= m.total - m.offset);
    return m;
}

Decode::M::Moves Decode::moves(Reader& r)
{
    M::Moves m;
    const int first = r.u8(Encode::kWithAck | 15);
    m.display = first & ~Encode::kWithAck;
    r.check(m.display <= 15);

    if (first & Encode::kWithAck)
    {
        m.ack = r.num<std::uint32_t>();
        r.check(m.ack != 0);
    }

    const int n = r.u8(int(M::kMaxSteps));
    r.check(n >= 1);

    for (int i = 0; i < n; ++i)
    {
        const int x = r.small();
        m.steps.emplace_back(x, r.small());
    }

    return m;
}

Decode::M::Pace Decode::pace(Reader& r)
{
    const M::Pace m
    {
        r.u8(60)
    };

    r.check(m.fps >= 1);
    return m;
}

Decode::M::PointerLook Decode::pointerLook(Reader& r)
{
    M::PointerLook m;
    m.width = r.num<std::uint16_t>();
    m.height = r.num<std::uint16_t>();
    m.hotX = r.num<std::uint16_t>();
    m.hotY = r.num<std::uint16_t>();
    m.data = r.rest();
    r.check(m.width >= 1 && m.width <= M::kPointerSide && m.height >= 1 && m.height <= M::kPointerSide &&
            m.hotX < m.width && m.hotY < m.height && !m.data.empty());
    return m;
}

Decode::M::MacroState Decode::macroState(Reader& r)
{
    M::MacroState m;
    m.running = r.flag();
    m.paused = r.flag();
    m.steps = r.num<std::uint32_t>();
    m.of = r.num<std::uint32_t>();
    m.reason = r.text(80);
    return m;
}

std::optional<Wire::Any> Decode::any(int kind, Reader& r)
{
    switch (kind)
    {
    case kReady:
        return ready(r);
    case kInput:
        return input(r);
    case kAck:
        return M::Ack
        {
            r.num<std::uint32_t>()
        };
    case kNeedKey:
        return M::NeedKey{};
    case kSelect:
        return M::Select
        {
            r.u8(15)
        };
    case kPing:
        return M::Ping
        {
            r.num<std::uint64_t>()
        };
    case kPlayMacro:
        return M::PlayMacro
        {
            r.text(65536)
        };
    case kStopMacro:
        return M::StopMacro{};
    case kWelcome:
        return welcome(r);
    case kVideo:
        return video(r);
    case kPong:
        return M::Pong
        {
            r.num<std::uint64_t>()
        };
    case kNotice:
        return M::Notice
        {
            r.text(80)
        };
    case kMacroState:
        return macroState(r);
    case kBye:
        return M::Bye
        {
            r.text(80)
        };
    case kMoves:
        return moves(r);
    case kPace:
        return pace(r);
    case kPointerLook:
        return pointerLook(r);
    case kPointerAt:
        return pointerAt(r);
    case kHold:
        return M::Hold
        {
            r.flag()
        };
    case kHeld:
        return M::Held
        {
            LocalInput(r.u8(int(LocalInput::Cannot)))
        };
    default:
        return std::nullopt;
    }
}

} // namespace updraft::desk
