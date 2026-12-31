#include "Qemu.h"

#include "updraft/base/Arch.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Os.h"
#include "updraft/base/Platform.h"

#include <doctest/doctest.h>

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#ifndef _WIN32
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

using namespace updraft;
using namespace updraft::vm_hosts;

Qemu::Qemu()
{
    for (const char* f :
         {
             "/brew/bin/qemu-system-aarch64", "/brew/bin/qemu-system-x86_64", "/brew/share/qemu/edk2-aarch64-code.fd",
             "/brew/share/qemu/edk2-aarch64-vars.fd", "/brew/share/qemu/edk2-x86_64-code.fd"
         })
    {
        REQUIRE(base::Fs::makeDirs(base::Fs::utf8(base::Fs::path(dir.path() + f).parent_path())));
        REQUIRE(base::Fs::writeFileAtomic(dir.path() + f, "x"));
    }
}

VmCreate Qemu::request(const std::string& name) const
{
    VmCreate order;
    order.entry.name = name;
    order.entry.hypervisor = "qemu";
    order.entry.mac = "52:54:00:12:34:56";
    order.entry.spec = fleet::VmSpec{};
    order.dir = dir.path();
    order.network.places["qemu"] = "user";

    return order;
}

base::Process::Outcome Qemu::copy(const std::vector<std::string>& a)
{
    copies.push_back(a);

    base::Process::Outcome outcome;
    outcome.started = true;
    outcome.exitCode = failing == a[0] ? 1 : 0;

    if (failing == a[0])
    {
        outcome.errorOutput = dir.path() + "/lab01/disk.qcow2: broke\n";
    }
    else
    {
        REQUIRE(base::Fs::writeFileAtomic(a[0] == "create" ? a[4] : a.back(), "disk"));
    }

    return outcome;
}

std::string Qemu::launch(const std::string& p, const std::vector<std::string>& a, const std::string& log)
{
    program = p;
    launched = a;

    if (failing == "launch")
    {
        return "no such file";
    }

    REQUIRE(base::Fs::writeFileAtomic(log, says));
    running = true;
    return {};
}

QmpClient::Answer Qemu::ask(const std::string& command)
{
    asked.push_back(command);

    if (running && !stays.empty())
    {
        running = stays.front();

        if (stays.size() > 1)
        {
            stays.erase(stays.begin());
        }
    }

    if (!running)
    {
        return { off, {}, "nobody there" };
    }

    if (command == "quit")
    {
        running = false;
    }

    return { State::Said, base::Json().set("status", "running"), {} };
}
