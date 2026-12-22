#include "updraft/desk/Wire.h"

#include "updraft/base/Text.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace updraft::desk {

namespace {

using M = Messages;

class Writer {
public:
    explicit Writer(std::uint8_t kind) { u8(kind); }
    template <class T> Writer &num(T v)
    {
        for (std::size_t i = 0; i < sizeof(T); ++i) m_out += char(std::uint64_t(v) >> (8 * i));
        return *this;
    }
    Writer &u8(std::uint8_t v) { return num(v); }
    Writer &u16(std::uint16_t v) { return num(v); }
    Writer &u32(std::uint32_t v) { return num(v); }
    Writer &u64(std::uint64_t v) { return num(v); }
    Writer &part(double v) { return u32(std::uint32_t(std::llround(std::clamp(v, 0.0, 1.0) * 4294967295.0))); }   // 0..1
    Writer &lines(double v) { return u32(std::uint32_t(std::int32_t(std::lround(std::clamp(v, -1000.0, 1000.0) * 256)))); }
    Writer &text(std::string_view s) { return u32(std::uint32_t(s.size())).raw(s); }
    Writer &raw(std::string_view s) { m_out.append(s); return *this; }
    std::string take() { return std::move(m_out); }

private:
    std::string m_out;
};

// Reads in order; the first failure sticks, and done() is true only when every byte was used.
class Reader {
public:
    explicit Reader(std::string_view s) : m_s(s) {}
    template <class T> T num()
    {
        if (m_s.size() < sizeof(T)) { m_ok = false; return 0; }
        std::uint64_t v = 0;
        for (std::size_t i = 0; i < sizeof(T); ++i) v |= std::uint64_t(static_cast<unsigned char>(m_s[i])) << (8 * i);
        m_s.remove_prefix(sizeof(T));
        return T(v);
    }
    int u8(int max)
    {
        const int v = num<std::uint8_t>();
        check(v <= max);
        return v;
    }
    bool flag() { return u8(1) == 1; }
    double part() { return num<std::uint32_t>() / 4294967295.0; }
    double lines()
    {
        const auto v = std::int32_t(num<std::uint32_t>());
        check(v >= -256000 && v <= 256000);
        return v / 256.0;
    }
    std::string text(std::size_t max)
    {
        const std::uint32_t n = num<std::uint32_t>();
        check(n <= max && n <= m_s.size());
        if (!m_ok) return {};
        std::string out(m_s.substr(0, n));
        m_s.remove_prefix(n);
        check(base::Text::sanitizeUtf8(out) == out);
        return out;
    }
    std::string_view rest()
    {
        const std::string_view r = m_s;
        m_s = {};
        return r;
    }
    void check(bool ok) { m_ok = m_ok && ok; }
    bool done() const { return m_ok && m_s.empty(); }

private:
    std::string_view m_s;
    bool m_ok = true;
};

enum Kind : std::uint8_t { kReady = 1, kInput, kAck, kNeedKey, kSelect, kPing, kPlayMacro, kStopMacro, kWelcome, kVideo, kPong, kNotice, kMacroState, kBye };

struct Encode {
    std::string operator()(const M::Ready &m) const
    {
        Writer w(kReady);
        w.u8(std::uint8_t(m.fps)).u8(std::uint8_t(m.codecs.size()));
        for (const Codec c : m.codecs) w.u8(std::uint8_t(c));
        return w.take();
    }
    std::string operator()(const InputEvent &e) const
    {
        Writer w(kInput);
        w.u8(std::uint8_t(e.kind));
        switch (e.kind) {
        case InputEvent::Kind::Move: w.u8(std::uint8_t(e.display)).part(e.x).part(e.y); break;
        case InputEvent::Kind::Button: w.u8(std::uint8_t(e.button)).u8(e.down); break;
        case InputEvent::Kind::Scroll: w.lines(e.dx).lines(e.dy); break;
        case InputEvent::Kind::Key: w.u16(e.usage).u8(e.down); break;
        case InputEvent::Kind::Text: w.text(e.text); break;
        }
        return w.take();
    }
    std::string operator()(const M::Ack &m) const { return Writer(kAck).u32(m.frame).take(); }
    std::string operator()(const M::NeedKey &) const { return Writer(kNeedKey).take(); }
    std::string operator()(const M::Select &m) const { return Writer(kSelect).u8(std::uint8_t(m.display)).take(); }
    std::string operator()(const M::Ping &m) const { return Writer(kPing).u64(m.stamp).take(); }
    std::string operator()(const M::PlayMacro &m) const { return Writer(kPlayMacro).text(m.json).take(); }
    std::string operator()(const M::StopMacro &) const { return Writer(kStopMacro).take(); }
    std::string operator()(const M::Welcome &m) const
    {
        Writer w(kWelcome);
        w.u8(m.scope == Scope::Control).u8(m.macros).u32(m.seconds).u8(std::uint8_t(m.display)).text(m.backend).u8(std::uint8_t(m.displays.size()));
        for (const Display &d : m.displays) w.text(d.name).u32(std::uint32_t(d.width)).u32(std::uint32_t(d.height)).u8(d.primary);
        return w.take();
    }
    std::string operator()(const M::Video &m) const
    {
        return Writer(kVideo).u32(m.frame).u8(std::uint8_t(m.codec)).u8(m.key).u32(std::uint32_t(m.width)).u32(std::uint32_t(m.height))
            .u64(m.captured).u32(m.total).u32(m.offset).raw(m.data).take();
    }
    std::string operator()(const M::Pong &m) const { return Writer(kPong).u64(m.stamp).take(); }
    std::string operator()(const M::Notice &m) const { return Writer(kNotice).text(m.code).take(); }
    std::string operator()(const M::MacroState &m) const
    {
        return Writer(kMacroState).u8(m.running).u8(m.paused).u32(m.steps).u32(m.of).text(m.reason).take();
    }
    std::string operator()(const M::Bye &m) const { return Writer(kBye).text(m.reason).take(); }
};

class Decode {
public:
    static Codec codec(Reader &r)
    {
        const int c = r.u8(2);
        r.check(c >= 1);
        return Codec(c);
    }
    static M::Ready ready(Reader &r)
    {
        M::Ready m;
        m.fps = r.u8(60);
        r.check(m.fps >= 1);
        const int n = r.u8(8);
        r.check(n >= 1);
        for (int i = 0; i < n; ++i) m.codecs.push_back(codec(r));
        return m;
    }
    static InputEvent input(Reader &r)
    {
        const int kind = r.u8(5);
        const auto button = [&r] { const int b = r.u8(4); return MouseButton(b); };
        switch (InputEvent::Kind(kind)) {
        case InputEvent::Kind::Move: { const int d = r.u8(15); const double x = r.part(); return InputEvent::move(d, x, r.part()); }
        case InputEvent::Kind::Button: { const MouseButton b = button(); return InputEvent::press(b, r.flag()); }
        case InputEvent::Kind::Scroll: { const double dx = r.lines(); return InputEvent::scroll(dx, r.lines()); }
        case InputEvent::Kind::Key: { const auto k = r.num<std::uint16_t>(); r.check(k >= 4 && k <= 0xE7); return InputEvent::key(k, r.flag()); }
        case InputEvent::Kind::Text: return InputEvent::type(r.text(8000));
        }
        r.check(false);
        return {};
    }
    static M::Welcome welcome(Reader &r)
    {
        M::Welcome m;
        m.scope = r.flag() ? Scope::Control : Scope::View;
        m.macros = r.flag();
        m.seconds = r.num<std::uint32_t>();
        m.display = r.u8(15);
        m.backend = r.text(40);
        const int n = r.u8(16);
        for (int i = 0; i < n; ++i) {
            Display d;
            d.name = r.text(200);
            const auto width = r.num<std::uint32_t>(), height = r.num<std::uint32_t>();
            r.check(width <= 100000 && height <= 100000);
            d.width = int(width);
            d.height = int(height);
            d.primary = r.flag();
            m.displays.push_back(std::move(d));
        }
        return m;
    }
    static M::Video video(Reader &r)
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
    static M::MacroState macroState(Reader &r)
    {
        M::MacroState m;
        m.running = r.flag();
        m.paused = r.flag();
        m.steps = r.num<std::uint32_t>();
        m.of = r.num<std::uint32_t>();
        m.reason = r.text(80);
        return m;
    }
    static std::optional<Wire::Any> any(int kind, Reader &r)
    {
        switch (kind) {
        case kReady: return ready(r);
        case kInput: return input(r);
        case kAck: return M::Ack{r.num<std::uint32_t>()};
        case kNeedKey: return M::NeedKey{};
        case kSelect: return M::Select{r.u8(15)};
        case kPing: return M::Ping{r.num<std::uint64_t>()};
        case kPlayMacro: return M::PlayMacro{r.text(65536)};
        case kStopMacro: return M::StopMacro{};
        case kWelcome: return welcome(r);
        case kVideo: return video(r);
        case kPong: return M::Pong{r.num<std::uint64_t>()};
        case kNotice: return M::Notice{r.text(80)};
        case kMacroState: return macroState(r);
        case kBye: return M::Bye{r.text(80)};
        default: return std::nullopt;
        }
    }
};

} // namespace

std::string Wire::encode(const Any &m) { return std::visit(Encode{}, m); }

std::optional<Wire::Any> Wire::decode(std::string_view bytes)
{
    if (bytes.empty() || bytes.size() > Messages::kMaxMessage) return std::nullopt;
    Reader r(bytes);
    const int kind = r.num<std::uint8_t>();
    auto m = Decode::any(kind, r);
    return m && r.done() ? std::move(m) : std::nullopt;
}

} // namespace updraft::desk
