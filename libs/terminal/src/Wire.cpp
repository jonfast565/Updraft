#include "updraft/terminal/Wire.h"

#include "updraft/sealed/Bytes.h"

namespace updraft::terminal
{

namespace
{

using M = Messages;
using sealed::ByteReader;
using sealed::ByteWriter;

enum Kind : std::uint8_t
{
    kReady = 1,
    kResize,
    kInput,
    kPing,
    kWelcome,
    kOutput,
    kPong,
    kExit,
    kAck,
    kBye
};

struct Encode
{
    static std::string size(Kind k, int cols, int rows)
    {
        return ByteWriter(k).u16(std::uint16_t(cols)).u16(std::uint16_t(rows)).take();
    }

    std::string operator()(const M::Ready& m) const { return size(kReady, m.cols, m.rows); }

    std::string operator()(const M::Resize& m) const { return size(kResize, m.cols, m.rows); }

    std::string operator()(const M::Input& m) const { return ByteWriter(kInput).raw(m.data).take(); }

    std::string operator()(const M::Ping& m) const { return ByteWriter(kPing).u64(m.stamp).take(); }

    std::string operator()(const M::Welcome& m) const
    {
        return ByteWriter(kWelcome).u32(m.seconds).text(m.account).text(m.shell).take();
    }

    std::string operator()(const M::Output& m) const { return ByteWriter(kOutput).raw(m.data).take(); }

    std::string operator()(const M::Pong& m) const { return ByteWriter(kPong).u64(m.stamp).take(); }

    std::string operator()(const M::Exit& m) const { return ByteWriter(kExit).u32(std::uint32_t(m.code)).take(); }

    std::string operator()(const M::Ack& m) const { return ByteWriter(kAck).u64(m.total).take(); }

    std::string operator()(const M::Bye& m) const { return ByteWriter(kBye).text(m.reason).take(); }
};

class Decode
{
public:
    explicit Decode(std::string_view bytes)
        : m_r(bytes)
    {}

    std::optional<Wire::Any> message()
    {
        Wire::Any m = body(m_r.num<std::uint8_t>());
        return m_r.done() ? std::optional(std::move(m)) : std::nullopt;
    }

private:
    template <class T>
    T sized()
    {
        T m;
        m.cols = m_r.num<std::uint16_t>();
        m.rows = m_r.num<std::uint16_t>();
        m_r.check(Wire::validSize(m.cols, m.rows));
        return m;
    }

    std::string data()
    {
        std::string d(m_r.rest());
        m_r.check(!d.empty() && d.size() <= M::kChunk);
        return d;
    }

    Wire::Any body(std::uint8_t kind)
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

    M::Welcome welcome()
    {
        M::Welcome w;
        w.seconds = m_r.num<std::uint32_t>();
        w.account = m_r.text(256);
        w.shell = m_r.text(1024);
        return w;
    }

    ByteReader m_r;
};

} // namespace

std::string Wire::encode(const Any& m)
{
    return std::visit(Encode{}, m);
}

std::optional<Wire::Any> Wire::decode(std::string_view bytes)
{
    return Decode(bytes).message();
}

} // namespace updraft::terminal
