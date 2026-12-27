#include "Decode.h"

#include "updraft/manage/Limits.h"
#include "updraft/manage/Wire.h"

#include <array>

namespace updraft::manage
{

std::optional<Wire::Any> Decode::message()
{
    using Read = Wire::Any (Decode::*)();

    static constexpr std::array<Read, 18> kReaders
    {
        &Decode::ready, &Decode::ping, &Decode::list, &Decode::act, &Decode::end, &Decode::readLog, &Decode::stopLog,
        &Decode::ack, &Decode::welcome, &Decode::services, &Decode::processes, &Decode::sources, &Decode::lines,
        &Decode::done, &Decode::pong, &Decode::bye, &Decode::progress, &Decode::finishLog
    };

    const std::uint8_t kind = m_r.num<std::uint8_t>();

    if (kind < 1 || kind > kReaders.size())
    {
        return std::nullopt;
    }

    Wire::Any m = (this->*kReaders[kind - 1])();
    return m_r.done() ? std::optional(std::move(m)) : std::nullopt;
}

void Decode::read(Service* s)
{
    s->name = text(Limits::kName);
    s->title = text(Limits::kTitle);
    s->state = pick<ServiceState>(int(ServiceState::Finished));
    s->atStart = pick<AtStart>(int(AtStart::Fixed));
    s->pid = big();
    s->fixed = text(Limits::kCode);
    m_r.check(!s->name.empty());
}

void Decode::read(Process* p)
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

Wire::Any Decode::list()
{
    const auto n = id();
    return M::List
    {
        n,
        pick<M::What>(int(M::What::Sources))
    };
}

Wire::Any Decode::act()
{
    M::Act a;
    a.id = id();
    a.op = pick<ServiceOp>(int(ServiceOp::Disable));
    a.name = text(Limits::kName);
    m_r.check(!a.name.empty());
    return a;
}

Wire::Any Decode::end()
{
    M::End e;
    e.id = id();
    e.pid = big();
    e.started = big();
    e.force = m_r.flag();
    return e;
}

Wire::Any Decode::readLog()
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

Wire::Any Decode::services()
{
    const auto n = id();
    return M::Services
    {
        n,
        rows<Service>()
    };
}

Wire::Any Decode::processes()
{
    M::Processes p;
    p.id = id();
    p.ms = big();
    p.cores = id();
    m_r.check(p.cores >= 1 && p.cores <= 65536);
    p.items = rows<Process>();
    return p;
}

Wire::Any Decode::sources()
{
    const auto n = id();
    return M::Sources
    {
        n,
        rows<std::string>()
    };
}

Wire::Any Decode::done()
{
    const auto n = id();
    return M::Done
    {
        n,
        text(Limits::kCode)
    };
}

Wire::Any Decode::progress()
{
    M::Progress p;
    p.id = id();
    p.ms = big();
    p.share = m_r.num<std::uint16_t>();
    m_r.check(p.share <= 1000);
    return p;
}

} // namespace updraft::manage
