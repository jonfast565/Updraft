// +--------------------------------------------------------------------------------------------------+
// | File:        Qemu.h                                                                              |
// | Description: QEMU, its package and its socket: a VM runs from its launch until "quit".           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/TempDir.h"
#include "updraft/base/Json.h"
#include "updraft/vm_hosts/QemuHost.h"
#include "updraft/vm_hosts/VmFolder.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::vm_hosts;

// QEMU, its package and its socket: a VM runs from its launch until "quit".
struct Qemu
{
    using State = QmpClient::Answer::State;

    test::TempDir dir;
    std::vector<std::vector<std::string>> copies;
    std::vector<std::string> launched;
    std::vector<std::string> asked;
    std::string program;
    std::string failing;
    std::string says;
    State off = State::Gone;
    std::vector<bool> stays; // whether it still runs, for each time it is asked after a launch; the last stays
    bool running = false;
    QemuHost host
    {
        dir.path() + "/brew/bin",
        "/q/qemu-img",
        [this](const std::string&, const std::vector<std::string>& a)
        {
            return copy(a);
        },
        [this](const std::string& p, const std::vector<std::string>& a, const std::string& log)
        {
            return launch(p, a, log);
        },
        [this](const std::string&, const std::string& command, const base::Json&)
        {
            return ask(command);
        },
        [](int) {}
    };

    Qemu();

    VmCreate request(const std::string& name = "lab01") const;

    std::string folder(const std::string& name) const { return VmFolder::path(dir.path(), name); }

    base::Process::Outcome copy(const std::vector<std::string>& a);

    std::string launch(const std::string& p, const std::vector<std::string>& a, const std::string& log);

    QmpClient::Answer ask(const std::string& command);

    bool launchedWith(const std::string& option) const { return std::ranges::find(launched, option) != launched.end(); }
};
