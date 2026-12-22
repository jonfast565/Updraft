#pragma once
#include "CommandQueue.h"
#include "updraft/httpserver/HttpServer.h"

#include <chrono>
#include <cstddef>
#include <map>
#include <string>
#include <vector>

// The agents that keep a request open (POST /v1/wait, agent config report.live) to hear at once that a command waits for
// them. The answer, {"wake":true}, carries nothing else: the agent then reports, and gets its commands as ever. Used under
// the server's lock.
class WaitingAgents {
public:
    struct Agent {
        std::string machine;
        std::vector<std::string> groups;
        CommandQueue::Seen seen;
        static Agent of(const updraft::base::Json &body);   // the fields a report has too; machine is "" when it is not valid
    };
    explicit WaitingAgents(const CommandQueue &queue, std::size_t most = room()) : m_queue(queue), m_most(most) {}

    void add(Agent agent, const updraft::http::ResponderPtr &s, updraft::base::TimePoint now);
    // A command was queued: whoever it is for hears of it.
    void wake(const updraft::fleet::Command &c, updraft::base::TimePoint now);
    std::size_t count() const { return m_waiting.size(); }

private:
    using Clock = std::chrono::steady_clock;
    struct Waiter { Agent agent; updraft::http::ResponderPtr answer; Clock::time_point since; };
    static std::size_t room();   // half the connections this process may have, so that reports and people still get in
    static void tell(const updraft::http::ResponderPtr &s, bool wake, int afterMs = 0);
    void dropGone();

    const CommandQueue &m_queue;
    std::size_t m_most;
    std::map<std::string, Waiter> m_waiting;   // by machine
};
