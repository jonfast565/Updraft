#include "updraft/desk/Wire.h"

#include "updraft/sealed/Bytes.h"

#include <algorithm>
#include <cmath>

namespace updraft::desk
{

namespace
{

using M = Messages;

// Positions are 0 to 1 of a display, scrolling is in lines.
class Writer : public sealed::ByteWriter
{
public:
    using ByteWriter::ByteWriter;

    static std::uint32_t part(double v) { return std::uint32_t(std::clamp(v, 0.0, 1.0) * 4294967295.0 + 0.5); }

    // Small numbers in few bytes, either way from zero.
    Writer& small(int v)
    {
        auto n = (std::uint32_t(v) << 1) ^ std::uint32_t(v >> 31);

        for (; n >= 0x80; n >>= 7)
        {
            u8(std::uint8_t(n | 0x80));
        }

        u8(std::uint8_t(n));
        return *this;
    }

    static std::uint32_t lines(double v)
    {
        return std::uint32_t(std::int32_t(std::floor(std::clamp(v, -1000.0, 1000.0) * 256 + 0.5)));
    }
};

class Reader : public sealed::ByteReader
{
public:
    using ByteReader::ByteReader;

    int small()
    {
        std::uint32_t n = 0;
        for (int shift = 0; shift < 21; shift += 7)
        {
            const auto b = num<std::uint8_t>();
            n |= std::uint32_t(b & 0x7F) << shift;
            check(b != 0 || shift == 0); // one way to write each number

            if (!(b & 0x80))
            {
                return int(n >> 1) ^ -int(n & 1);
            }
        }

        check(false); // longer than any step
        return 0;
    }

    double part() { return num<std::uint32_t>() / 4294967295.0; }

    double lines()
    {
        const auto v = std::int32_t(num<std::uint32_t>());
        check(v >= -256000 && v <= 256000);
        return v / 256.0;
    }
};

enum Kind : std::uint8_t
{
    kReady = 1,
    kInput,
    kAck,
    kNeedKey,
    kSelect,
    kPing,
    kPlayMacro,
    kStopMacro,
    kWelcome,
    kVideo,
    kPong,
    kNotice,
    kMacroState,
    kBye,
    kMoves,
    kPace,
    kPointerLook,
    kPointerAt,
    kHold,
    kHeld
};

constexpr int kWithAck = 0x80; // in the display's byte of Moves

struct Encode
{
    std::string operator()(const M::Ready& m) const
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

    std::string operator()(const InputEvent& e) const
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

    std::string operator()(const M::Ack& m) const { return Writer(kAck).u32(m.frame).take(); }

    std::string operator()(const M::NeedKey&) const { return Writer(kNeedKey).take(); }

    std::string operator()(const M::Select& m) const { return Writer(kSelect).u8(std::uint8_t(m.display)).take(); }

    std::string operator()(const M::Ping& m) const { return Writer(kPing).u64(m.stamp).take(); }

    std::string operator()(const M::PlayMacro& m) const { return Writer(kPlayMacro).text(m.json).take(); }

    std::string operator()(const M::StopMacro&) const { return Writer(kStopMacro).take(); }

    std::string operator()(const M::Welcome& m) const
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

    std::string operator()(const M::Video& m) const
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

    std::string operator()(const M::Pong& m) const { return Writer(kPong).u64(m.stamp).take(); }

    std::string operator()(const M::Notice& m) const { return Writer(kNotice).text(m.code).take(); }

    std::string operator()(const M::MacroState& m) const
    {
        return Writer(kMacroState).u8(m.running).u8(m.paused).u32(m.steps).u32(m.of).text(m.reason).take();
    }

    std::string operator()(const M::Bye& m) const { return Writer(kBye).text(m.reason).take(); }

    std::string operator()(const M::Moves& m) const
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

    std::string operator()(const M::Pace& m) const { return Writer(kPace).u8(std::uint8_t(m.fps)).take(); }

    std::string operator()(const M::Hold& m) const { return Writer(kHold).u8(m.on).take(); }

    std::string operator()(const M::Held& m) const { return Writer(kHeld).u8(std::uint8_t(m.state)).take(); }

    std::string operator()(const M::PointerLook& m) const
    {
        return Writer(kPointerLook)
            .u16(std::uint16_t(m.width))
            .u16(std::uint16_t(m.height))
            .u16(std::uint16_t(m.hotX))
            .u16(std::uint16_t(m.hotY))
            .raw(m.data)
            .take();
    }

    std::string operator()(const M::PointerAt& m) const
    {
        return Writer(kPointerAt).u8(m.visible).u32(Writer::part(m.x)).u32(Writer::part(m.y)).take();
    }
};

class Decode
{
public:
    static Codec codec(Reader& r)
    {
        const int c = r.u8(int(Codec::KeptTiles));
        r.check(c >= 1);
        return Codec(c);
    }

    static M::Ready ready(Reader& r)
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

    static InputEvent input(Reader& r)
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

    static M::Welcome welcome(Reader& r)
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

    static M::Video video(Reader& r)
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

    static M::Moves moves(Reader& r)
    {
        M::Moves m;
        const int first = r.u8(kWithAck | 15);
        m.display = first & ~kWithAck;
        r.check(m.display <= 15);

        if (first & kWithAck)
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

    static M::Pace pace(Reader& r)
    {
        const M::Pace m
        {
            r.u8(60)
        };

        r.check(m.fps >= 1);
        return m;
    }

    static M::PointerLook pointerLook(Reader& r)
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

    static M::PointerAt pointerAt(Reader& r)
    {
        const bool visible = r.flag();
        const double x = r.part();
        return { visible, x, r.part() };
    }

    static M::MacroState macroState(Reader& r)
    {
        M::MacroState m;
        m.running = r.flag();
        m.paused = r.flag();
        m.steps = r.num<std::uint32_t>();
        m.of = r.num<std::uint32_t>();
        m.reason = r.text(80);
        return m;
    }

    static std::optional<Wire::Any> any(int kind, Reader& r)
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
};

} // namespace

std::pair<int, int> Trail::stepTo(double x, double y)
{
    const auto part = [](double v)
    {
        return int(std::clamp(v, 0.0, 1.0) * kMost + 0.5);
    };

    const int nx = part(x), ny = part(y);
    return { nx - std::exchange(m_x, nx), ny - std::exchange(m_y, ny) };
}

std::optional<InputEvent> Trail::follow(int display, std::pair<int, int> step)
{
    m_x += step.first;
    m_y += step.second;

    if (m_x < 0 || m_y < 0 || m_x > kMost || m_y > kMost)
    {
        return std::nullopt;
    }

    return InputEvent::move(display, double(m_x) / kMost, double(m_y) / kMost);
}

std::string Wire::encode(const Any& m)
{
    return std::visit(Encode{}, m);
}

std::optional<Wire::Any> Wire::decode(std::string_view bytes)
{
    if (bytes.empty() || bytes.size() > Messages::kMaxMessage)
    {
        return std::nullopt;
    }

    Reader r(bytes);
    const int kind = r.num<std::uint8_t>();
    auto m = Decode::any(kind, r);
    return m && r.done() ? std::move(m) : std::nullopt;
}

} // namespace updraft::desk
