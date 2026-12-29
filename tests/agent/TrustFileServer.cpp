#include "TrustFileServer.h"

#include "support/TestAdmin.h"

#include "support/Fetch.h"
#include "support/FleetServerTest.h"

#include <memory>

TrustFileServer::TrustFileServer()
{
    FleetServer::Options options;
    options.updates.folder = updates.path();

    server = std::make_unique<FleetServer>(options);

    std::string err;

    REQUIRE_MESSAGE(FleetServerTest::start(*server, &err), err);
}

base::Json TrustFileServer::trustOf(const std::string& machine) const
{
    const base::Json all =
        base::Json::parse(
            test::Fetch::run("GET", url() + "/admin/machines", ::updraft::test::TestAdmin::kToken, {}).body)
            .value_or(base::Json());
    for (const base::Json& one : all["machines"].array())
    {
        if (one["id"].asString() == machine)
        {
            return one["trust"];
        }
    }

    return base::Json();
}
