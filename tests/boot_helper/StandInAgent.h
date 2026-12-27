// +--------------------------------------------------------------------------------------------------+
// | File:        StandInAgent.h                                                                      |
// | Description: An agent, as far as the helper can see.                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Rig.h"
#include "support/TestLoop.h"
#include "updraft/ipc/AsyncClient.h"

#include <algorithm>
#include <string>
#include <vector>

using namespace updraft;

// An agent, as far as the helper can see.
struct StandInAgent
{
    ipc::AsyncClient client{ test::TestLoop::loop() };
    std::vector<std::pair<std::string, base::Json>> events;
    bool closed = false;

    explicit StandInAgent(const test::Rig& r);

    ipc::Reply call(const std::string& method, const base::Json& params = base::Json::Object());

    bool saw(const std::string& event) const
    {
        const auto matches = [&](const auto& e)
        {
            return e.first == event;
        };

        return std::ranges::any_of(events, matches);
    }
};
