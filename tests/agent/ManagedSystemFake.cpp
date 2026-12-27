#include "ManagedSystemFake.h"

#include "updraft/agent/SystemTools.h"
#include "updraft/base/Text.h"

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

        const Outcome o = all.front();

        if (all.size() > 1)
        {
            all.pop_front();
        }

        return o;
    }

    return said("", 1);
}

SystemTools ManagedSystemFake::tools()
{
    SystemTools t;
    t.run = [this](const std::string& p, const std::vector<std::string>& a)
    {
        return answer(p, a);
    };

    t.stream = [this](const std::string& p, const std::vector<std::string>& a, const SystemTools::Line& line,
                      const std::function<void()>& quiet, const std::function<bool()>& stop)
    {
        Outcome o = answer(p, a);

        for (const std::string& l : base::Text::split(o.output, '\n'))
        {
            if (stop())
            {
                o.cancelled = true;
                break;
            }

            if (!l.empty())
            {
                line(l);
            }
        }

        quiet();
        return o;
    };

    t.pause = [](std::chrono::milliseconds) {};
    t.processes = [this]
    {
        return processes;
    };

    t.end = [](std::uint64_t, std::uint64_t, bool)
    {
        return std::string();
    };

    t.self = 77;
    return t;
}
