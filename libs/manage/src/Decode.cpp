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

    Wire::Any any = (this->*kReaders[kind - 1])();

    return m_r.done() ? std::optional(std::move(any)) : std::nullopt;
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
    M::Act act;
    act.id = id();
    act.op = pick<ServiceOp>(int(ServiceOp::Disable));
    act.name = text(Limits::kName);

    m_r.check(!act.name.empty());
    return act;
}

Wire::Any Decode::end()
{
    M::End end;
    end.id = id();
    end.pid = big();
    end.started = big();
    end.force = m_r.flag();

    return end;
}

Wire::Any Decode::readLog()
{
    M::ReadLog log;
    log.id = id();
    log.filter.minutes = m_r.num<std::uint32_t>();
    log.filter.level = level();
    log.filter.source = text(Limits::kName);
    log.filter.text = text(Limits::kName);
    log.filter.most = m_r.num<std::uint32_t>();
    log.filter.follow = m_r.flag();

    m_r.check(log.filter.valid());
    return log;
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
    M::Processes processes;
    processes.id = id();
    processes.ms = big();
    processes.cores = id();

    m_r.check(processes.cores >= 1 && processes.cores <= 65536);
    processes.items = rows<Process>();
    return processes;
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
    M::Progress progress;
    progress.id = id();
    progress.ms = big();
    progress.share = m_r.num<std::uint16_t>();

    m_r.check(progress.share <= 1000);
    return progress;
}

} // namespace updraft::manage
