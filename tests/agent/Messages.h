// +--------------------------------------------------------------------------------------------------+
// | File:        Messages.h                                                                          |
// | Description: A message keeper with what it saved and reported, which can be started again as     |
// |              after a restart.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/MessageKeeper.h"

#include <cstring>
#include <map>
#include <memory>

using namespace updraft;
using namespace updraft::agent;

struct Messages
{
    base::TimePoint now = base::Time::now();
    std::string saved;
    int changes = 0;
    std::map<std::string, std::string> results;
    std::unique_ptr<MessageKeeper> keeper;

    Messages() { again(); }

    void again();

    std::string add(const std::string& id, std::chrono::hours lasts = std::chrono::hours(1))
    {
        return keeper->add(id, "Alex", { "Hello", "The printer moved", true }, now + lasts);
    }
};
