// +--------------------------------------------------------------------------------------------------+
// | File:        WakeAgent.h                                                                         |
// | Description: An agent's wake line over scripted HTTP, counting what it asks and how often it is  |
// |              woken.                                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ScriptedHttp.h"
#include "updraft/agent_config/WakeLine.h"
#include "updraft/io/EventLoop.h"

using namespace updraft;
using namespace updraft::agent;

struct WakeAgent
{
    io::EventLoop loop;
    ScriptedHttp* http = new ScriptedHttp;
    int serial = 0;
    int wakes = 0;
    int checks = 0;
    int version = 0;
    std::unique_ptr<WakeLine> line;

    WakeAgent();

    void run(int ms);

    void tell(const std::string& topic = "commands")
    {
        http->answer(200, "{\"topics\":{\"" + topic + "\":\"" + std::to_string(++version) + "\"}}");
    }

    std::size_t asked() const { return http->asked.size(); }
};
