#include "Tart.h"

#include "Libvirt.h"
#include "support/Test.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"

#include <cstdlib>
#include <string>
#include <vector>

using namespace updraft;

std::string Tart::launch(const std::vector<std::string>& a, const std::string& log)
{
    launched = a;

    if (failing == "run")
    {
        return "no such file";
    }

    REQUIRE(base::Fs::writeFileAtomic(log, says));
    pending = states;

    if (!macAfterRun.empty())
    {
        vms[a[1]].mac = macAfterRun;
    }

    return {};
}

base::Process::Outcome Tart::run(const std::string& program, const std::vector<std::string>& a)
{
    UPDRAFT_COMPARE(program, std::string("/t/tart"));
    calls.push_back(base::Text::join(a, " "));

    if (a[0] == failing)
    {
        return Libvirt::answer({}, 1, "Error: " + home.path() + "/vms broke\n");
    }

    if (a[0] == "list")
    {
        base::Json list = base::Json::Array{};

        for (const auto& [name, vm] : vms)
        {
            list.push(base::Json().set("Name", name).set("State", vm.state).set("Source", "local"));
        }

        return Libvirt::answer(list.dump());
    }

    const std::string name = a[0] == "clone" ? a[2] : a[1];

    if (a[0] == "create" || a[0] == "clone")
    {
        vms[name] = {};
        REQUIRE(base::Fs::makeDirs(folder(name)));
    }

    if (!vms.contains(name))
    {
        return Libvirt::answer({}, 2, "the specified VM \"" + name + "\" does not exist\n");
    }

    Vm& vm = vms[name];

    if (a[0] == "set")
    {
        vm.mac = a[3];
    }

    if (a[0] == "stop")
    {
        vm.state = "stopped";
    }

    if (a[0] == "delete")
    {
        base::Fs::removeTree(folder(name));
        vms.erase(name);
    }

    if (a[0] != "get")
    {
        return Libvirt::answer({});
    }

    if (!pending.empty())
    {
        vm.state = pending.front();
        pending.erase(pending.begin());
    }

    return Libvirt::answer(base::Json().set("State", vm.state).set("MACAddress", vm.mac).dump());
}
