#include "TrustFileServer.h"

#include "support/Fetch.h"
#include "support/FleetServerTest.h"

#include <memory>

TrustFileServer::TrustFileServer()
{
    FleetServer::Options o;
    o.adminToken = "admin";
    o.updates.folder = updates.path();
    server = std::make_unique<FleetServer>(o);
    std::string err;
    REQUIRE_MESSAGE(FleetServerTest::start(*server, &err), err);
}

base::Json TrustFileServer::trustOf(const std::string& machine) const
{
    const base::Json all =
        base::Json::parse(test::Fetch::run("GET", url() + "/admin/machines", "admin", {}).body).value_or(base::Json());
    for (const base::Json& one : all["machines"].array())
    {
        if (one["id"].asString() == machine)
        {
            return one["trust"];
        }
    }

    return base::Json();
}
