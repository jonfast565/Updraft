// +--------------------------------------------------------------------------------------------------+
// | File:        Api.h                                                                               |
// | Description: A running server with an admin signed in, and updraftctl to talk to it.             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../../apps/updraft-fleet-server/FleetServer.h"
#include "support/Fetch.h"
#include "support/TestAdmin.h"

#include <doctest/doctest.h>

#include <cmath>
#include <cstring>

using namespace updraft;

// A running server with an admin signed in, and updraftctl to talk to it.
struct Api
{
    std::unique_ptr<FleetServer> server;
    std::string base;

    explicit Api(FleetServer::Options o = {});

    test::Fetch::Answer call(const std::string& method, const std::string& path, const std::string& body = {},
                             const std::string& token = ::updraft::test::TestAdmin::kToken) const
    {
        return test::Fetch::run(method, base + path, token, body);
    }

    base::Json get(const std::string& path) const
    {
        return base::Json::parse(call("GET", path).body).value_or(base::Json());
    }

    void report(const base::Json& entry) const
    {
        const auto answer = call("POST", "/v1/report", base::Json().set("reports", base::Json::Array{ entry }).dump());

        REQUIRE_MESSAGE(answer.status == 200, answer.body.c_str());
    }

    struct Ran
    {
        int code = -1;
        std::string out;
        std::string err;
    };

    Ran ctl(std::vector<std::string> args, bool yes = false) const;
};
