#include "updraft/machine_care/SystemTools.h"

#include "LineReader.h"
#include "updraft/manage/ProcessTable.h"

#include <algorithm>
#include <thread>

namespace updraft::agent
{

using base::Process;

Process::Options SystemTools::toolOptions()
{
    Process::Options options;
    options.timeoutMs = 60 * 1000;
    options.maxOutput = 32 * 1024 * 1024;
    options.workingDir = "/";
    options.processGroup = true;
    base::Environment env; // nothing of the agent's own; plain English output

    env.insert("PATH", "/usr/bin:/bin:/usr/sbin:/sbin");
    env.insert("LC_ALL", "C");
    env.insert("SYSTEMD_COLORS", "0");
    env.insert("SYSTEMD_PAGER", "");
    options.environment = env;
    return options;
}

SystemTools SystemTools::real(manage::Machine::Stopped stopped)
{
    SystemTools tools;

    tools.run = [stopped](const std::string& program, const std::vector<std::string>& args)
    {
        Process::Options options = toolOptions();
        options.cancelled = stopped;

        return Process::run(program, args, options);
    };

    tools.stream = [](const std::string& program, const std::vector<std::string>& args, const Line& line,
                      const std::function<void()>& quiet, const std::function<bool()>& stop)
    {
        Process::Options options = toolOptions();
        options.timeoutMs = 9 * 60 * 60 * 1000; // longer than any session: `stop` ends it
        options.maxOutput = 0;
        options.mergeStderr = false;
        options.discardStderr = true;
        options.cancelled = stop;
        LineReader reader(line);

        options.onOutput = [&](std::string_view piece)
        {
            if (stop())
            {
                return;
            }

            reader.add(piece);
            quiet();
        };

        return Process::run(program, args, options);
    };

    tools.pause = [stopped](std::chrono::milliseconds ms)
    {
        for (; ms.count() > 0 && !stopped(); ms -= std::chrono::milliseconds(50))
        {
            std::this_thread::sleep_for(std::min(ms, std::chrono::milliseconds(50)));
        }
    };

    tools.processes = &manage::ProcessTable::list;
    tools.end = &manage::ProcessTable::end;
    tools.self = std::uint64_t(Process::currentPid());
    return tools;
}

} // namespace updraft::agent
