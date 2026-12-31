#include "SystemKeeperBench.h"

#include "support/File.h"
#include "TablePart.h"
#include "updraft/machine_facts/SystemRecordFile.h"
#include "updraft/model/SystemItems.h"
#include "updraft/model/SystemKeeper.h"

#include <doctest/doctest.h>

#include <cmath>
#include <map>

using namespace updraft;
using namespace updraft::agent;

SystemKeeper SystemKeeperBench::keeper()
{
    const auto part = std::make_shared<TablePart>(c);
    SystemKeeper::Parts parts;

    for (const Kind k : { Kind::Firewall, Kind::ScreenLock, Kind::Service, Kind::File })
    {
        parts[k] = part;
    }

    return { SystemRecordFile::at(file()), parts, "linux" };
}

std::map<std::string, SystemState> SystemKeeperBench::pass(const std::string& system, bool onTrial)
{
    std::string why;
    const auto items = SystemItems::parse(json(system), &why);

    REQUIRE_MESSAGE(items, why);

    const auto out = keeper().pass({ *items, locked, onTrial }, now += 1800);

    said.clear();

    for (const auto& x : out.changes)
    {
        said.push_back(x.id + " " + x.what + (x.why.empty() ? "" : " " + x.why));
    }

    return out.states;
}
