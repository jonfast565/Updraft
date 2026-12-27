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
    base::Json g = base::Json::Array{};

    for (const std::string& x : groups)
    {
        g.push(x);
    }

    return base::Json().set("id", id).set("label", "pc-" + id).set("host_groups", g);
}

certs::EnrolledMachine Machine::joined(Standing s) const
{
    certs::EnrolledMachine e;
    e.machine = id;
    e.key = key.publicKey;
    e.access = "open";
    e.standing = s;

    if (e.believed())
    {
        e.keys = { key.publicKey };
    }

    if (s == Standing::Vouched)
    {
        e.name = "pc-" + id;
    }

    return e;
}
