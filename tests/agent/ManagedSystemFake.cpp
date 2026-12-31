#include "ManagedSystemFake.h"

#include "updraft/base/Text.h"
#include "updraft/machine_care/SystemTools.h"

#include <doctest/doctest.h>

#include <cmath>
#include <cstring>

using namespace updraft;
using namespace updraft::agent;

ManagedSystemFake::Outcome ManagedSystemFake::answer(const std::string& program, const std::vector<std::string>& args)
{
    const std::string line = program.substr(program.rfind('/') + 1) + ' ' + base::Text::join(args, " ");

    asked.push_back(line);

    for (auto& [begins, all] : answers)
    {
        if (!line.starts_with(begins))
        {
            continue;
        }

        const Outcome outcome = all.front();

        if (all.size() > 1)
        {
            all.pop_front();
        }

        return outcome;
    }

    return said("", 1);
}

SystemTools ManagedSystemFake::tools()
{
    SystemTools tools;

    tools.run = [this](const std::string& p, const std::vector<std::string>& a)
    {
        return answer(p, a);
    };

    tools.stream = [this](const std::string& p, const std::vector<std::string>& a, const SystemTools::Line& line,
                          const std::function<void()>& quiet, const std::function<bool()>& stop)
    {
        Outcome outcome = answer(p, a);

        for (const std::string& l : base::Text::split(outcome.output, '\n'))
        {
            if (stop())
            {
                outcome.cancelled = true;
                break;
            }

            if (!l.empty())
            {
                line(l);
            }
        }

        quiet();
        return outcome;
    };

    tools.pause = [](std::chrono::milliseconds) {};

    tools.processes = [this]
    {
        return processes;
    };

    tools.end = [](std::uint64_t, std::uint64_t, bool)
    {
        return std::string();
    };

    tools.self = 77;
    return tools;
}
