// +--------------------------------------------------------------------------------------------------+
// | File:        MovingAgent.h                                                                       |
// | Description: An agent, and a fleet server that gets another address.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../agent/TestEngine.h"
#include "FindBench.h"
#include "updraft/agent/Enrollment.h"
#include "updraft/agent/FleetByCode.h"
#include "updraft/io/ScopedHttpClient.h"

using namespace updraft;

// An agent, and a fleet server that gets another address.
struct MovingAgent : test::FindBench
{
    test::TempDir folder;
    std::string file = folder.path() + "/agent.json";
    std::string why;
    std::atomic<int> searches = 0;

    MovingAgent()
    {
        REQUIRE(base::Fs::writeFileAtomic(file,
                                          base::Json()
                                              .set("scope", "user")
                                              .set("state_dir", folder.path() + "/state")
                                              .set("machine_id", "one")
                                              .set("ipc_name", folder.path() + "/s")
                                              .set("products", base::Json::Array{})
                                              .dump(),
                                          base::Fs::Access::Private));
    }

    discover::Seeker::Ask seek()
    {
        return [this](const discover::Question& question, const discover::Seeker::Enough& enough,
                      const discover::Seeker::Stop& stop)
        {
            ++searches;

            discover::Seeker::Options options;
            options.port = std::uint16_t(s->server().findPort());
            options.onlySelf = true;

            return discover::Seeker(options).ask(question, enough, stop);
        };
    }

    std::optional<agent::FleetByCode::Found> find(const std::string& code)
    {
        test::TestNetwork network({});
        agent::FleetByCode finder(network.scheduler(), std::make_unique<io::ScopedHttpClient>(network.http()), seek());
        std::optional<agent::FleetByCode::Found> result;
        bool over = false;

        const auto onFound = [&](const std::optional<agent::FleetByCode::Found>& found, const std::string& w)
        {
            result = found;
            why = w;
            over = true;
        };

        finder.find(code, "one", onFound);
        UPDRAFT_TRY_COMPARE(over, true, 8000);
        return result;
    }

    agent::AgentConfig join()
    {
        agent::Enrollment::Request request;
        request.config = file;
        request.code = codeFor(fleet.root.front().der()).text();

        REQUIRE(agent::Enrollment::onlyCode(request));
        UPDRAFT_COMPARE(agent::Enrollment::machineIdOf(request), std::string("one"));

        const auto found = find(request.code);

        REQUIRE_MESSAGE(found, why);
        agent::Enrollment::take(*found, &request);
        REQUIRE(!agent::Enrollment::onlyCode(request));

        auto config = agent::Enrollment::prepare(request, &why);

        REQUIRE_MESSAGE(config, why);
        UPDRAFT_COMPARE(config->report.url, s->base() + "/v1/report");
        UPDRAFT_COMPARE(agent::Enrollment::keep(*found, *config), std::string());

        test::TestNetwork network(*config);
        std::optional<std::string> result;

        const auto joined = [&](const std::string& w)
        {
            result = w;
        };

        agent::Enrollment::join(*config, request.code, std::make_unique<io::ScopedHttpClient>(network.http()), joined);
        UPDRAFT_TRY_COMPARE(result.has_value(), true, 8000);
        UPDRAFT_COMPARE(*result, std::string());
        return *config;
    }

    void move()
    {
        const int before = s->server().port();

        s->stop();
        open();
        REQUIRE(s->server().port() != before);
    }

    std::string kept() const
    {
        return base::Fs::readFile(folder.path() + "/state/server-found.json", 1 << 20).value_or("");
    }
};
