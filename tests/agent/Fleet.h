// +--------------------------------------------------------------------------------------------------+
// | File:        Fleet.h                                                                             |
// | Description: A fleet server and an agent engine for the Wake-on-LAN tests.                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../../apps/updraft-fleet-server/FleetServer.h"
#include "Fixture.h"
#include "support/Fetch.h"
#include "support/TestAdmin.h"
#include "TestEngine.h"
#include "updraft/agent/WakeSender.h"

using namespace updraft;
using namespace updraft::agent;

struct Fleet
{
    static inline const std::string kMac = "a4:83:e7:01:02:03";
    static inline const std::string kOther = "00:1b:63:aa:bb:cc";

    FleetServer server
    {
        []
        {
            FleetServer::Options options;

            return options;
        }()
    };
    Fixture f;
    AgentConfig cfg;
    std::string me;
    std::unique_ptr<TestEngine> engine;

    void init();

    void start(const WakeSender::Destinations& to)
    {
        std::string err;

        engine.reset();
        engine = std::make_unique<TestEngine>(cfg);
        engine->setWakeDestinations(to);
        REQUIRE_MESSAGE(engine->start(&err), err);
    }

    std::string url() const { return "http://127.0.0.1:" + std::to_string(server.port()); }

    base::Json get(const std::string& path) const
    {
        return base::Json::parse(test::Fetch::run("GET", url() + path, ::updraft::test::TestAdmin::kToken, {}).body)
            .value_or(base::Json());
    }

    base::Json mine() const { return get("/admin/wake?machines=" + me)["machines"][0]; }

    void push(const std::string& id, std::int64_t serial) const;

    base::Json result(const std::string& id) const { return get("/admin/commands/" + id + "/machines")["machines"][0]; }

    bool until(const std::function<bool()>& done);
};
