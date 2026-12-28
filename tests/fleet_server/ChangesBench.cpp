#include "ChangesBench.h"

#include "../../apps/updraft-fleet-server/FleetServer.h"
#include "../../apps/updraft-fleet-server/MachineChanges.h"
#include "Store.h"

using namespace updraft;

void ChangesBench::facts(const std::string& facts) const
{
    const auto parsed = base::Json::parse(facts);

    REQUIRE(parsed);
    send(base::Json()
             .set("type", "telemetry")
             .set("machine", test::Store::kMachine)
             .set("agent", "1.0.0")
             .set("check_interval_minutes", 60)
             .set("facts", *parsed));
}

std::vector<std::string> ChangesBench::changes(const std::string& machine) const
{
    bool more = false;
    std::vector<std::string> out;

    const base::Json list = MachineChanges(*s.db).list(machine, 0, 1000, &more);
    for (const base::Json& c : list.array())
    {
        out.insert(out.begin(), c["item"].asString() + ": " + c["before"].asString() + " > " + c["after"].asString());
    }

    return out;
}
