// +--------------------------------------------------------------------------------------------------+
// | File:        EventSpy.h                                                                          |
// | Description: Collects the events an agent engine reports, for as long as it lives.               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "EngineEvent.h"
#include "support/JsonOps.h"
#include "updraft/agent/AgentEngine.h"

#include <algorithm>
#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::agent;

namespace agenttest
{

class EventSpy : public std::vector<EngineEvent>
{
public:
    explicit EventSpy(AgentEngine& e)
        : m_e(e)
    {
        const auto keepEvent = [this](const std::string& name, const updraft::base::Json& p)
        {
            push_back({ name, p });
        };

        m_id = e.addEventListener(keepEvent);
    }

    ~EventSpy() { m_e.removeListener(m_id); }

    EventSpy(const EventSpy&) = delete;
    EventSpy& operator=(const EventSpy&) = delete;

    bool contains(const std::string& name) const
    {
        const auto hasName = [&](const EngineEvent& a)
        {
            return a.name == name;
        };

        return std::any_of(begin(), end(), hasName);
    }

private:
    AgentEngine& m_e;
    int m_id = 0;
};

} // namespace agenttest

using namespace agenttest;
