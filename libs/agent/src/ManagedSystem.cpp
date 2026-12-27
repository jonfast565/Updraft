#include "updraft/agent/ManagedSystem.h"

#include "updraft/agent/LaunchdMachine.h"
#include "updraft/manage/ProcessTable.h"
#include "updraft/agent/SystemdMachine.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <iterator>
#include <thread>
#include <utility>

namespace updraft::agent
{

using base::Process;
using base::Text;

namespace
{

// Lines out of pieces; one that never ends is dropped, not kept.
class LineReader
{
public:
    static constexpr std::size_t kLongest = 1024 * 1024;

    explicit LineReader(const SystemTools::Line& line)
        : m_line(line)
    {}

    void add(std::string_view piece)
    {
        for (std::size_t end; (end = piece.find('\n')) != std::string_view::npos; piece.remove_prefix(end + 1))
        {
            m_held.append(piece.substr(0, end));

            if (!m_tooLong && !m_held.empty())
            {
                m_line(m_held);
            }

            m_held.clear();
            m_tooLong = false;
        }

        if (m_held.size() + piece.size() > kLongest)
        {
            m_tooLong = true;
        }

        if (m_tooLong)
        {
            m_held.clear();
        }
        else
        {
            m_held.append(piece);
        }
    }

private:
    const SystemTools::Line& m_line;
    std::string m_held;
    bool m_tooLong = false;
};

Process::Options toolOptions()
{
    Process::Options o;
    o.timeoutMs = 60 * 1000;
    o.maxOutput = 32 * 1024 * 1024;
    o.workingDir = "/";
    o.processGroup = true;
    base::Environment env; // nothing of the agent's own; plain English output
    env.insert("PATH", "/usr/bin:/bin:/usr/sbin:/sbin");
    env.insert("LC_ALL", "C");
    env.insert("SYSTEMD_COLORS", "0");
    env.insert("SYSTEMD_PAGER", "");
    o.environment = env;
    return o;
}

} // namespace

SystemTools SystemTools::real(manage::Machine::Stopped stopped)
{
    SystemTools t;
    t.run = [stopped](const std::string& program, const std::vector<std::string>& args)
    {
        Process::Options o = toolOptions();
        o.cancelled = stopped;
        return Process::run(program, args, o);
    };

    t.stream = [](const std::string& program, const std::vector<std::string>& args, const Line& line,
                  const std::function<void()>& quiet, const std::function<bool()>& stop)
    {
        Process::Options o = toolOptions();
        o.timeoutMs = 9 * 60 * 60 * 1000; // longer than any session: `stop` ends it
        o.maxOutput = 0;
        o.mergeStderr = false;
        o.discardStderr = true;
        o.cancelled = stop;
        LineReader reader(line);
        o.onOutput = [&](std::string_view piece)
        {
            if (stop())
            {
                return;
            }

            reader.add(piece);
            quiet();
        };

        return Process::run(program, args, o);
    };

    t.pause = [stopped](std::chrono::milliseconds ms)
    {
        for (; ms.count() > 0 && !stopped(); ms -= std::chrono::milliseconds(50))
        {
            std::this_thread::sleep_for(std::min(ms, std::chrono::milliseconds(50)));
        }
    };

    t.processes = &manage::ProcessTable::list;
    t.end = &manage::ProcessTable::end;
    t.self = std::uint64_t(Process::currentPid());
    return t;
}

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
    const ServiceState s = now.service.state;
    const bool up = s == ServiceState::Running || s == ServiceState::Finished;
    switch (op)
    {
    case ServiceOp::Start:
        return up;
    case ServiceOp::Stop:
        return s == ServiceState::Stopped || s == ServiceState::Failed || (up && now.run != before.run);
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
        Seen now = look(before.service.name);

        if (done(op, before, now))
        {
            if (op == ServiceOp::Enable || op == ServiceOp::Disable)
            {
                return {};
            }

            m_tools.pause(std::chrono::milliseconds(1500)); // the second look
            now = look(before.service.name);
            const ServiceState s = now.service.state;

            if (op == ServiceOp::Stop)
            {
                return s == ServiceState::Running || s == ServiceState::Busy ? "comes-back" : "";
            }

            return s == ServiceState::Failed || s == ServiceState::Stopped ? "did-not-stay" : "";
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
#elif !defined(_WIN32)
manage::Machine::Make ManagedSystem::here()
{
    return {};
}
#endif

} // namespace updraft::agent
