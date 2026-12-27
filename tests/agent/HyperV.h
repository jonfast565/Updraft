// +--------------------------------------------------------------------------------------------------+
// | File:        HyperV.h                                                                            |
// | Description: A Hyper-V host driver whose PowerShell calls a test records and answers.            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Libvirt.h"
#include "updraft/agent/HyperVHost.h"

#include <cstdlib>
#include <string>

using namespace updraft;
using namespace updraft::agent;

struct HyperV
{
    std::string script;
    std::string out;
    HyperVHost::Values values;
    int code = 0;
    HyperVHost host
    {
        [this](const std::string& s, const HyperVHost::Values& v)
        {
            script = s;
            values = v;
            return Libvirt::answer(out, code, code ? "New-VM : no switch\n" : "");
        }
    };

    std::string value(const std::string& name) const;
};
