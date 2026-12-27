#include "Eligible.h"

#include "updraft/uds/Function.h"
#include "updraft/uds/Program.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <vector>

using namespace updraft;

bool Eligible::program(const uds::Program& p)
{
    for (const uds::RequirementIR& r : p.requirements)
    {
        if (r.kind != "check")
        {
            return false; // os, disk space, runtimes and commands read the machine
        }
    }

    for (const uds::SectionIR& s : p.sections)
    {
        if (!code(s.code))
        {
            return false;
        }
    }

    for (const uds::Function& f : p.functions)
    {
        if (!code(f.code))
        {
            return false;
        }
    }

    return true;
}

bool Eligible::insideTexts(const std::vector<std::string>& texts)
{
    return std::ranges::all_of(texts, &Eligible::insideText);
}

bool Eligible::code(const std::vector<uds::Instr>& instructions)
{
    // processes, services, the firewall, scheduled tasks, the clock and facts about this machine
    static const std::set<std::string> outside =
    {
        "Exec", "ExecWait", "ExecCapture", "ServiceInstall", "ServiceRemove", "ServiceStart", "ServiceStop",
        "FirewallAllow", "FirewallRemove", "ScheduledTask", "ScheduledTaskRemove", "Sleep", "ReadEnvStr",
        "CheckDiskSpace", "OSVersion", "IsUserAdmin"
    };

    for (const uds::Instr& instruction : instructions)
    {
        if (outside.count(instruction.op) || !insideTexts(instruction.args))
        {
            return false;
        }

        for (const auto& [flag, values] : instruction.flags)
        {
            if (!insideTexts(values))
            {
                return false;
            }
        }

        if (!insideText(instruction.data.dump()))
        {
            return false;
        }
    }

    return true;
}

bool Eligible::insideText(const std::string& s)
{
    if (s.starts_with('/') || s.starts_with('~') || s.starts_with('\\'))
    {
        return false;
    }

    for (const char* bad : { "..", ":\\", ":/", "\"/", "|/", " /", "=/" })
    {
        if (s.find(bad) != std::string::npos)
        {
            return false;
        }
    }

    return true;
}
