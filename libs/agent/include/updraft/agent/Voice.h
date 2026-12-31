// +--------------------------------------------------------------------------------------------------+
// | File:        Voice.h                                                                             |
// | Description: What the agent says, and by which clock: its history, its log, and the events that  |
// |              windows and tests listen to.                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"

#include <functional>
#include <map>
#include <string>

namespace updraft
{

class StateDb;

}

namespace updraft::agent
{

struct AgentConfig;

// What the agent says, and by which clock: its history, its log, and the events that windows and tests listen to. Each
// part of the agent has it, so that none needs the engine for that. For the scheduler's thread only.
class UPDRAFT_AGENT_EXPORT Voice
{
public:
    using Listener = std::function<void(const std::string& name, const base::Json& params)>;
    using Line = std::function<void(const std::string& level, const std::string& product, const std::string& message)>;

    Voice(const AgentConfig& config, StateDb& db);

    // record: what was done to this machine, by whom, and what came of it; always kept. log: the rest, from the owner's
    // log.level up.
    void record(const std::string& level, const std::string& product, const std::string& message);
    void log(const std::string& level, const std::string& product, const std::string& message);

    // Not about one product.
    void record(const std::string& level, const std::string& message) { record(level, {}, message); }

    void log(const std::string& level, const std::string& message) { log(level, {}, message); }

    void event(const std::string& name, const base::Json& params = base::Json::Object{});
    void changed(); // the event with the whole state
    void idle();    // nothing is left to do

    // Called in the order they were added. An id removes one again.
    int listen(Listener listener);
    int listenIdle(std::function<void()> listener);
    void removeListener(int id);

    void setState(std::function<base::Json()> state) { m_state = std::move(state); } // what changed() tells

    void setAlso(Line also) { m_also = std::move(also); } // each line of history and log goes there, too

    base::TimePoint now() const { return m_now(); }

    void setClock(std::function<base::TimePoint()> now) { m_now = std::move(now); }

private:
    void said(const std::string& level, const std::string& product, const std::string& message);

    const AgentConfig& m_config;
    StateDb& m_db;
    std::function<base::Json()> m_state;
    Line m_also;
    std::map<int, Listener> m_listeners;
    std::map<int, std::function<void()>> m_idleListeners;
    int m_next = 1;
    std::function<base::TimePoint()> m_now = []
    {
        return base::Time::now();
    };
};

} // namespace updraft::agent
