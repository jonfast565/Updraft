// +--------------------------------------------------------------------------------------------------+
// | File:        Tart.h                                                                              |
// | Description: Tart: a folder for each VM, as Tart keeps them, and what it says about each.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/TempDir.h"
#include "updraft/vm_hosts/TartHost.h"

#include <algorithm>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::vm_hosts;

// Tart: a folder for each VM, as Tart keeps them, and what it says about each.
struct Tart
{
    struct Vm
    {
        std::string state = "stopped";
        std::string mac = "aa:aa:aa:aa:aa:aa";
    };

    test::TempDir home;
    std::map<std::string, Vm> vms;
    std::vector<std::string> calls;
    std::vector<std::string> launched;
    // the command that fails; what `tart run` prints
    std::string failing;
    std::string says;
    std::vector<std::string> states{ "running" }; // after `tart run`, one for each time it is asked; the last stays
    std::string macAfterRun;
    TartHost host
    {
        "/t/tart",
        home.path(),
        [this](const std::string& program, const std::vector<std::string>& a)
        {
            return run(program, a);
        },
        [this](const std::string&, const std::vector<std::string>& a, const std::string& log)
        {
            return launch(a, log);
        },
        [this](int)
        {
            ++pauses;
        }
    };
    int pauses = 0;
    std::vector<std::string> pending;

    std::string folder(const std::string& name) const { return home.path() + "/vms/" + name; }

    std::string launch(const std::vector<std::string>& a, const std::string& log);

    base::Process::Outcome run(const std::string& program, const std::vector<std::string>& a);

    bool called(const std::string& start) const
    {
        const auto matches = [&](const std::string& c)
        {
            return c.starts_with(start);
        };

        return std::ranges::any_of(calls, matches);
    }
};
