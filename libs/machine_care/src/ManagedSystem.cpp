#include "updraft/machine_care/ManagedSystem.h"

#include "updraft/base/Text.h"
#include "updraft/machine_care/LaunchdMachine.h"
#include "updraft/machine_care/SystemdMachine.h"
#include "updraft/machine_care/SystemTools.h"
#include "updraft/manage/Limits.h"
#include "updraft/manage/ProcessTable.h"

namespace updraft::agent
{

using base::Process;
using base::Text;

manage::Machine::Found<manage::Process> ManagedSystem::processes()
{
    auto all = m_tools.processes();

    return { all.empty() ? "failed" : "", std::move(all) };
}

std::string ManagedSystem::reason(const Process::Outcome& o)
{
    if (o.ok())
    {
        return {};
    }

    if (o.timedOut)
    {
        return "timeout";
    }

    const std::string said = Text::lowerUnicode(Text::sanitizeUtf8(o.output));
    for (const char* no : { "access denied", "authentication", "not permitted", "permission denied", "not privileged" })
    {
        if (Text::contains(said, no))
        {
            return "permission";
        }
    }

    return "failed";
}

std::string ManagedSystem::act(ServiceOp op, const std::string& name)
{
    const Seen before = look(name);
    const std::string& id = before.service.name;

    if (id.empty())
    {
        return "no-service";
    }

    if (!before.service.fixed.empty())
    {
        return before.service.fixed;
    }

    const bool atStart = op == ServiceOp::Enable || op == ServiceOp::Disable;
    if (atStart && before.service.atStart == AtStart::Fixed)
    {
        return "start-fixed";
    }

    if (const std::string why = reason(tell(op, id)); !why.empty())
    {
        return why;
    }

    return settle(op, before);
}

bool ManagedSystem::done(ServiceOp op, const Seen& before, const Seen& now)
{
    const ServiceState state = now.service.state;
    const bool up = state == ServiceState::Running || state == ServiceState::Finished;
    switch (op)
    {
    case ServiceOp::Start:
        return up;
    case ServiceOp::Stop:
        return state == ServiceState::Stopped || state == ServiceState::Failed || (up && now.run != before.run);
    case ServiceOp::Restart:
        return up && now.run != before.run;
    case ServiceOp::Enable:
        return now.service.atStart == AtStart::On;
    case ServiceOp::Disable:
        return now.service.atStart == AtStart::Off;
    }

    return false;
}

// What became of it, not what the tool promised: a service may take its time, fail, or be started again by the system.
std::string ManagedSystem::settle(ServiceOp op, const Seen& before)
{
    constexpr auto kStep = std::chrono::milliseconds(500);
    for (std::chrono::milliseconds waited{ 0 };; waited += kStep)
    {
        const Seen now = look(before.service.name);

        if (done(op, before, now))
        {
            return stayed(op, before.service.name);
        }

        if (op != ServiceOp::Stop && now.service.state == ServiceState::Failed && now.run != before.run)
        {
            return "did-not-stay";
        }

        if (waited >= kSettles)
        {
            return op == ServiceOp::Enable || op == ServiceOp::Disable ? "not-changed" : "busy";
        }

        m_tools.pause(kStep);
    }
}

std::string ManagedSystem::stayed(ServiceOp op, const std::string& name)
{
    if (op == ServiceOp::Enable || op == ServiceOp::Disable)
    {
        return {};
    }

    m_tools.pause(std::chrono::milliseconds(1500));

    const ServiceState state = look(name).service.state;

    if (op == ServiceOp::Stop)
    {
        return state == ServiceState::Running || state == ServiceState::Busy ? "comes-back" : "";
    }

    return state == ServiceState::Failed || state == ServiceState::Stopped ? "did-not-stay" : "";
}

void ManagedSystem::Past::add(manage::LogLine l)
{
    lines.push_back(manage::Limits::tidy(std::move(l)));

    if (lines.size() <= most)
    {
        return;
    }

    lines.pop_front();
    cut = true;
}

void ManagedSystem::Past::before(Past older)
{
    cut = cut || older.cut;

    while (!older.lines.empty() && lines.size() < most)
    {
        lines.push_front(std::move(older.lines.back()));
        older.lines.pop_back();
    }

    cut = cut || !older.lines.empty();
}

void ManagedSystem::Past::tellTo(const Sink& sink)
{
    for (manage::LogLine& l : lines)
    {
        sink.line(std::move(l));
    }

    lines.clear();
    sink.flush();
    sink.past(cut ? kCut : early ? kEarly : "");
}

#if defined(__linux__) || defined(__APPLE__)
manage::Machine::Make ManagedSystem::here()
{
    return [](Stopped stopped) -> std::unique_ptr<Machine>
    {
#ifdef __APPLE__
        return std::make_unique<LaunchdMachine>(SystemTools::real(std::move(stopped)));
#else
        return std::make_unique<SystemdMachine>(SystemTools::real(std::move(stopped)));
#endif
    };
}

#endif
#if !(defined(__linux__) || defined(__APPLE__)) && (!defined(_WIN32))
manage::Machine::Make ManagedSystem::here()
{
    return {};
}

#endif

} // namespace updraft::agent
