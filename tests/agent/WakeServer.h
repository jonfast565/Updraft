// +--------------------------------------------------------------------------------------------------+
// | File:        WakeServer.h                                                                        |
// | Description: A running fleet server for long-poll tests: requests that wait on a thread of their |
// |              own, and approved commands to push.                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/Fetch.h"
#include "support/FleetServerTest.h"
#include "support/Operator.h"
#include "support/Operators.h"
#include "support/TestAdmin.h"

#include <future>

using namespace updraft;

struct WakeServer
{
    FleetServer server;
    test::Operator key = test::Operator::everything();

    static FleetServer::Options options(const std::string& updates)
    {
        FleetServer::Options currentOptions;
        currentOptions.http.maxRequest = 256 * 1024;
        currentOptions.updates.folder = updates;

        return currentOptions;
    }

    explicit WakeServer(const std::string& updates = {})
        : server(options(updates))
    {
        std::string err;

        REQUIRE_MESSAGE(FleetServerTest::start(server, &err), err);
    }

    std::string url() const { return "http://127.0.0.1:" + std::to_string(server.port()); }

    // A request on a thread of its own, which has reached the server when this returns.
    std::future<test::Fetch::Answer> wait(const base::Json& body, int ms = 15000) const;

    static base::Json asks(const std::string& machine, const base::Json& after = base::Json(base::Json::Object{}))
    {
        return base::Json().set("machine", machine).set("after", after).set("topics", base::Json().set("commands", ""));
    }

    static fleet::Command command(std::int64_t serial, const std::string& machine);

    std::string push(const fleet::Command& c, const test::Operator& by) const
    {
        const std::string signature = test::Operators::sign(c, by);
        const auto result =
            test::Fetch::run("POST", url() + "/admin/commands", ::updraft::test::TestAdmin::kToken, signature);

        REQUIRE_MESSAGE(result.status == 200, result.body);
        return signature;
    }

    std::string push(const fleet::Command& c) const { return push(c, key); }
};
