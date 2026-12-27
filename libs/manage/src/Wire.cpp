#include "updraft/manage/Wire.h"

#include "updraft/sealed/Bytes.h"

#include <array>
#include <utility>

namespace updraft::manage
{

namespace
{

using M = Messages;
using sealed::ByteReader;
using sealed::ByteWriter;

enum Kind : std::uint8_t
{
    kReady = 1,
    kPing,
    kList,
    kAct,
    kEnd,
    kReadLog,
    kStopLog,
    kAck,
    kWelcome,
    kServices,
    kProcesses,
    kSources,
    kLines,
    kDone,
    kPong,
    kBye,
    kProgress,
    kFinishLog
};

struct Encode
{
    template <class T>
    static std::uint8_t of(T e)
    {
        return std::uint8_t(e);
    }

    static void put(ByteWriter& w, const Service& s)
    {
        w.text(s.name).text(s.title).u8(of(s.state)).u8(of(s.atStart)).u64(s.pid).text(s.fixed);
    }

    static void put(ByteWriter& w, const Process& p)
    {
        w.u64(p.pid)
            .u64(p.parent)
            .u64(p.started)
            .u64(p.cpuMs)
            .u64(p.memory)
            .text(p.user)
            .text(p.name)
            .text(p.command)
            .text(p.fixed);
    }

    static void put(ByteWriter& w, const LogLine& l)
    {
        w.u64(std::uint64_t(l.ms)).u8(of(l.level)).text(l.source).text(l.text);
    }

    static void put(ByteWriter& w, const std::string& s) { w.text(s); }

    template <class T>
    static std::string rows(ByteWriter w, const std::vector<T>& items)
    {
        w.u16(std::uint16_t(items.size()));

        for (const T& i : items)
        {
            put(w, i);
        }

        return w.take();
    }

    static std::string plain(Kind k) { return ByteWriter(k).take(); }

    std::string operator()(const M::Ready&) const { return plain(kReady); }

    std::string operator()(const M::Ping& m) const { return ByteWriter(kPing).u64(m.stamp).take(); }

    std::string operator()(const M::List& m) const { return ByteWriter(kList).u32(m.id).u8(of(m.what)).take(); }

    std::string operator()(const M::Act& m) const
    {
        return ByteWriter(kAct).u32(m.id).u8(of(m.op)).text(m.name).take();
    }

    std::string operator()(const M::End& m) const
    {
        return ByteWriter(kEnd).u32(m.id).u64(m.pid).u64(m.started).u8(m.force).take();
    }

    std::string operator()(const M::ReadLog& m) const
    {
        const LogFilter& f = m.filter;
        return ByteWriter(kReadLog)
            .u32(m.id)
            .u32(f.minutes)
            .u8(of(f.level))
            .text(f.source)
            .text(f.text)
            .u32(f.most)
            .u8(f.follow)
            .take();
    }

    std::string operator()(const M::StopLog&) const { return plain(kStopLog); }

    std::string operator()(const M::Ack& m) const { return ByteWriter(kAck).u64(m.total).take(); }

    std::string operator()(const M::Welcome& m) const
    {
        return ByteWriter(kWelcome).u32(m.seconds).u8(m.control).text(m.system).take();
    }

    std::string operator()(const M::Services& m) const { return rows(ByteWriter(kServices).u32(m.id), m.items); }

    std::string operator()(const M::Processes& m) const
    {
        return rows(ByteWriter(kProcesses).u32(m.id).u64(m.ms).u32(m.cores), m.items);
    }

    std::string operator()(const M::Sources& m) const { return rows(ByteWriter(kSources).u32(m.id), m.items); }

    std::string operator()(const M::Lines& m) const { return rows(ByteWriter(kLines).u32(m.id).u32(m.left), m.items); }

    std::string operator()(const M::Done& m) const { return ByteWriter(kDone).u32(m.id).text(m.code).take(); }

    std::string operator()(const M::Pong& m) const { return ByteWriter(kPong).u64(m.stamp).take(); }

    std::string operator()(const M::Bye& m) const { return ByteWriter(kBye).text(m.reason).take(); }

    std::string operator()(const M::Progress& m) const
    {
        return ByteWriter(kProgress).u32(m.id).u64(m.ms).u16(m.share).take();
    }

    std::string operator()(const M::FinishLog& m) const { return ByteWriter(kFinishLog).u32(m.id).take(); }
};

class Decode
{
public:
    explicit Decode(std::string_view bytes)
        : m_r(bytes)
    {}

    std::optional<Wire::Any> message()
    {
        using Read = Wire::Any (Decode::*)();

        static constexpr std::array<Read, 18> kReaders
        {
            &Decode::ready, &Decode::ping, &Decode::list, &Decode::act, &Decode::end, &Decode::readLog,
            &Decode::stopLog, &Decode::ack, &Decode::welcome, &Decode::services, &Decode::processes, &Decode::sources,
            &Decode::lines, &Decode::done, &Decode::pong, &Decode::bye, &Decode::progress, &Decode::finishLog
        };

        const std::uint8_t kind = m_r.num<std::uint8_t>();

        if (kind < 1 || kind > kReaders.size())
        {
            return std::nullopt;
        }

        Wire::Any m = (this->*kReaders[kind - 1])();
        return m_r.done() ? std::optional(std::move(m)) : std::nullopt;
    }

private:
    std::uint32_t id() { return m_r.num<std::uint32_t>(); }

    std::uint64_t big() { return m_r.num<std::uint64_t>(); }

    template <class T>
    T pick(int most)
    {
        return T(m_r.u8(most));
    }

    LogLevel level() { return pick<LogLevel>(int(LogLevel::Debug)); }

    // Nothing one side sends holds a line break or a control character: it is shown as it is.
    std::string text(std::size_t most)
    {
        std::string s = m_r.text(most);
        m_r.check(Limits::cut(s, most) == s);
        return s;
    }

    void read(Service* s)
    {
        s->name = text(Limits::kName);
        s->title = text(Limits::kTitle);
        s->state = pick<ServiceState>(int(ServiceState::Finished));
        s->atStart = pick<AtStart>(int(AtStart::Fixed));
        s->pid = big();
        s->fixed = text(Limits::kCode);
        m_r.check(!s->name.empty());
    }

    void read(Process* p)
    {
        for (std::uint64_t* n : { &p->pid, &p->parent, &p->started, &p->cpuMs, &p->memory })
        {
            *n = big();
        }

        p->user = text(Limits::kName);
        p->name = text(Limits::kName);
        p->command = text(Limits::kCommand);
        p->fixed = text(Limits::kCode);
    }

    void read(LogLine* l)
    {
        l->ms = std::int64_t(big());
        l->level = level();
        l->source = text(Limits::kName);
        l->text = text(Limits::kText);
    }

    void read(std::string* s) { *s = text(Limits::kName); }

    template <class T>
    std::vector<T> rows()
    {
        const std::size_t n = m_r.num<std::uint16_t>();
        m_r.check(n <= M::kRows);
        std::vector<T> out;

        for (std::size_t i = 0; i < n && m_r.more(); ++i)
        {
            read(&out.emplace_back());
        }

        m_r.check(out.size() == n);
        return out;
    }

    Wire::Any ready() { return M::Ready{}; }

    Wire::Any ping()
    {
        return M::Ping
        {
            big()
        };
    }

    Wire::Any list()
    {
        const auto n = id();
        return M::List
        {
            n,
            pick<M::What>(int(M::What::Sources))
        };
    }

    Wire::Any act()
    {
        M::Act a;
        a.id = id();
        a.op = pick<ServiceOp>(int(ServiceOp::Disable));
        a.name = text(Limits::kName);
        m_r.check(!a.name.empty());
        return a;
    }

    Wire::Any end()
    {
        M::End e;
        e.id = id();
        e.pid = big();
        e.started = big();
        e.force = m_r.flag();
        return e;
    }

    Wire::Any readLog()
    {
        M::ReadLog m;
        m.id = id();
        m.filter.minutes = m_r.num<std::uint32_t>();
        m.filter.level = level();
        m.filter.source = text(Limits::kName);
        m.filter.text = text(Limits::kName);
        m.filter.most = m_r.num<std::uint32_t>();
        m.filter.follow = m_r.flag();
        m_r.check(m.filter.valid());
        return m;
    }

    Wire::Any stopLog() { return M::StopLog{}; }

    Wire::Any ack()
    {
        return M::Ack
        {
            big()
        };
    }

    Wire::Any welcome()
    {
        M::Welcome w;
        w.seconds = id();
        w.control = m_r.flag();
        w.system = text(Limits::kCode);
        return w;
    }

    Wire::Any services()
    {
        const auto n = id();
        return M::Services
        {
            n,
            rows<Service>()
        };
    }

    Wire::Any processes()
    {
        M::Processes p;
        p.id = id();
        p.ms = big();
        p.cores = id();
        m_r.check(p.cores >= 1 && p.cores <= 65536);
        p.items = rows<Process>();
        return p;
    }

    Wire::Any sources()
    {
        const auto n = id();
        return M::Sources
        {
            n,
            rows<std::string>()
        };
    }

    Wire::Any lines()
    {
        M::Lines l;
        l.id = id();
        l.left = id();
        l.items = rows<LogLine>();
        return l;
    }

    Wire::Any done()
    {
        const auto n = id();
        return M::Done
        {
            n,
            text(Limits::kCode)
        };
    }

    Wire::Any pong()
    {
        return M::Pong
        {
            big()
        };
    }

    Wire::Any bye()
    {
        return M::Bye
        {
            text(64)
        };
    }

    Wire::Any progress()
    {
        M::Progress p;
        p.id = id();
        p.ms = big();
        p.share = m_r.num<std::uint16_t>();
        m_r.check(p.share <= 1000);
        return p;
    }

    Wire::Any finishLog()
    {
        return M::FinishLog
        {
            id()
        };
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

} // namespace updraft::manage
