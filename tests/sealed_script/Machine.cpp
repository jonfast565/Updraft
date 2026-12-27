#include "Machine.h"

#include "support/RootText.h"
#include "support/TestLoop.h"
#include "updraft/base/Fs.h"
#include "updraft/base/ScratchDir.h"
#include "updraft/certs/EnrolledMachine.h"

#include <cstdio>

using namespace updraft;

base::Json Machine::entry(std::vector<std::string> groups) const
{
    base::Json array = base::Json::Array{};

    for (const std::string& x : groups)
    {
        array.push(x);
    }

    return base::Json().set("id", id).set("label", "pc-" + id).set("host_groups", array);
}

certs::EnrolledMachine Machine::joined(Standing s) const
{
    certs::EnrolledMachine machine;
    machine.machine = id;
    machine.key = key.publicKey;
    machine.access = "open";
    machine.standing = s;

    if (machine.believed())
    {
        machine.keys = { key.publicKey };
    }

    if (s == Standing::Vouched)
    {
        machine.name = "pc-" + id;
    }

    return machine;
}
