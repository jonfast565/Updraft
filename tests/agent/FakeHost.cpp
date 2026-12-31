#include "FakeHost.h"

#include "updraft/vm_hosts/VmCreate.h"
#include "updraft/vm_hosts/VmCreated.h"

using namespace updraft;
using namespace updraft::vm_hosts;

VmCreated FakeHost::create(const VmCreate& c)
{
    calls.push_back("create " + c.entry.name + (c.bootDisk.empty() ? "" : " +boot"));
    made.push_back(c);

    if (!createCode.empty())
    {
        return { {}, {}, createCode, "it broke" };
    }

    return { "id-" + c.entry.name, mac.empty() ? c.entry.mac : mac, {}, {}, unfinished };
}
