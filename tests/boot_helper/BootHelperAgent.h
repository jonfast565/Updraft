// +--------------------------------------------------------------------------------------------------+
// | File:        BootHelperAgent.h                                                                   |
// | Description: An agent's boot server that works through root's boot helper on a given socket.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/TempDir.h"
#include "support/Wait.h"
#include "updraft/agent_work/BootServer.h"
#include "updraft/base/Time.h"

#include <optional>
#include <unistd.h>

using namespace updraft;
using namespace updraft::agent;

struct BootHelperAgent
{
    test::TempDir downloads;
    std::vector<std::string> log;
    std::vector<std::string> lines;
    std::string code = "none";
    std::optional<boot_net::BootNetwork> named;
    std::unique_ptr<BootServer> server;

    explicit BootHelperAgent(const std::string& socket, bool withReactor = true);

    static fleet::Netboot plan(const std::string& host);

    void send(const std::string& host)
    {
        server->setPlan("cmd-" + host, base::Time::now() + std::chrono::hours(1), plan(host));
    }

    bool becomes(const std::string& problem)
    {
        const auto done = [&]
        {
            return server->problem() == problem;
        };

        return test::Wait::waitFor(done, 10000);
    }

    bool answers() const;
};
