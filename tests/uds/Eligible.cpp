#include "Eligible.h"

#include "updraft/uds/Function.h"
#include "updraft/uds/Program.h"

#include <doctest/doctest.h>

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

bool Eligible::code(const std::vector<uds::Instr>& c)
{
    // processes, services, the firewall, scheduled tasks, the clock and facts about this machine
    static const std::set<std::string> outside =
    {
        "Exec", "ExecWait", "ExecCapture", "ServiceInstall", "ServiceRemove", "ServiceStart", "ServiceStop",
        "FirewallAllow", "FirewallRemove", "ScheduledTask", "ScheduledTaskRemove", "Sleep", "ReadEnvStr",
        "CheckDiskSpace", "OSVersion", "IsUserAdmin"
    };

    for (const uds::Instr& in : c)
    {
        if (outside.count(in.op))
        {
            return false;
        }

        for (const std::string& a : in.args)
        {
            if (!insideText(a))
            {
                return false;
            }
        }

        for (const auto& [k, vs] : in.flags)
        {
            for (const std::string& v : vs)
            {
                if (!insideText(v))
                {
                    return false;
                }
            }
        }

        if (!insideText(in.data.dump()))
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
