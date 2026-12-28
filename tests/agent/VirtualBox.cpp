#include "VirtualBox.h"

#include "Libvirt.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

#include <doctest/doctest.h>

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

using namespace updraft;

base::Process::Outcome VirtualBox::run(const std::vector<std::string>& a)
{
    calls.push_back(a);

    if (a[0] == failing)
    {
        return Libvirt::answer({}, 1, "VBoxManage: error: it broke\n");
    }

    if (a[0] == "createvm" || a[0] == "clonevm")
    {
        const std::string folder = after(a, "--basefolder") + "/" + after(a, "--name");

        REQUIRE(base::Fs::makeDirs(folder));

        vms[after(a, "--uuid")] =
        {
            {
                "name",
                after(a, "--name")
            },
            {
                "VMState",
                "poweroff"
            },
            {
                "CfgFile",
                folder + "/x.vbox"
            },
            {
                "macaddress1",
                "080027AAAAAA"
            }
        };
    }

    if (a[0] == "clonevm" && !copied.first.empty())
    {
        vms[after(a, "--uuid")].insert(copied);
    }

    if (a[0] == "createmedium" || a[0] == "convertfromraw" || a[0] == "closemedium")
    {
        return Libvirt::answer({});
    }

    if (a[0] == "startvm")
    {
        return locked-- > 0
                   ? Libvirt::answer(
                         {}, 1,
                         "VBoxManage: error: The machine 'lab01' is already locked by a session (or being locked or unlocked)\n")
                   : Libvirt::answer({});
    }

    if (a[0] == "sharedfolder")
    {
        return Libvirt::answer({});
    }

    if (!vms.contains(a[1]) && a[0] != "createvm" && a[0] != "clonevm")
    {
        return Libvirt::answer({}, 1, "VBoxManage: error: Could not find a registered machine\n");
    }

    if (a[0] == "modifyvm")
    {
        vms[a[1]]["macaddress1"] = base::Text::upperUnicode(after(a, "--mac-address1"));
    }

    if (a[0] == "storageattach")
    {
        vms[a[1]]["\"SATA-" + after(a, "--port") + "-0\""] = after(a, "--medium");
    }

    if (a[0] == "controlvm" && a[2] == "poweroff")
    {
        vms[a[1]]["VMState"] = "poweroff";
    }

    if (a[0] == "unregistervm")
    {
        if (locked-- > 0)
        {
            return Libvirt::answer({}, 1,
                                   "VBoxManage: error: Cannot unregister the machine 'lab01' while it is locked\n");
        }

        vms.erase(a[1]);
    }

    if (a[0] != "showvminfo")
    {
        return Libvirt::answer({});
    }

    std::string out;

    for (const auto& [key, value] : vms[a[1]])
    {
        out += key + "=\"" + value + "\"\n";
    }

    return Libvirt::answer(out);
}

std::string VirtualBox::line(const std::string& command) const
{
    for (const auto& c : calls)
    {
        if (c[0] == command)
        {
            return base::Text::join(c, " ");
        }
    }

    return {};
}
