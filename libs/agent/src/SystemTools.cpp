#include "updraft/agent/SystemTools.h"

#include "LineReader.h"
#include "updraft/manage/ProcessTable.h"

#include <algorithm>
#include <thread>

namespace updraft::agent
{

using base::Process;

Process::Options SystemTools::toolOptions()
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

} // namespace updraft::agent
