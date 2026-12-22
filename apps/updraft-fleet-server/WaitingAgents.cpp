#include "WaitingAgents.h"
#include "FleetFields.h"

#include <algorithm>
#include <utility>

#ifndef _WIN32
#include <sys/resource.h>
#endif

using updraft::base::Json;
using updraft::http::ResponderPtr;

WaitingAgents::Agent WaitingAgents::Agent::of(const Json &body)
{
    Agent a;
    if (const std::string &m = body["machine"].asString(); FleetFields::machineId(m)) a.machine = m;
    for (const Json &g : body["host_groups"].array()) a.groups.push_back(g.asString());
    a.seen = CommandQueue::Seen::of(body);
    return a;
}

std::size_t WaitingAgents::room()
{
    constexpr std::size_t kMost = 5000;
#ifndef _WIN32
    rlimit files{};
    if (getrlimit(RLIMIT_NOFILE, &files) == 0 && files.rlim_cur != RLIM_INFINITY) return std::min<std::size_t>(kMost, std::size_t(files.rlim_cur) / 2);
#endif
    return kMost;
}

void WaitingAgents::tell(const ResponderPtr &s, bool wake, int afterMs)
{
    Json o;
    o.set("ok", true).set("wake", wake);
    if (afterMs > 0) o.set("after_ms", afterMs);
    s->sendJson(200, o);
}

void WaitingAgents::add(Agent agent, const ResponderPtr &s, updraft::base::TimePoint now)
{
    if (m_queue.deliverable(agent.machine, agent.groups, agent.seen, now).size() > 0) return tell(s, true);
    dropGone();
    // the newest counts; two machines with one id (a copied disk) would otherwise replace each other without end
    if (const auto old = m_waiting.find(agent.machine); old != m_waiting.end()) {
        tell(old->second.answer, false);
        m_waiting.erase(old);
    }
    if (m_waiting.size() >= m_most) return s->sendJson(503, Json().set("ok", false).set("message", "too many agents are waiting"));
    const std::string machine = agent.machine;
    m_waiting.emplace(machine, Waiter{std::move(agent), s, Clock::now()});
}

void WaitingAgents::wake(const updraft::fleet::Command &c, updraft::base::TimePoint now)
{
    int woken = 0;
    for (auto it = m_waiting.begin(); it != m_waiting.end();) {
        const Agent &a = it->second.agent;
        const bool its = c.targets(a.machine, a.groups) && m_queue.deliverable(a.machine, a.groups, a.seen, now).size() > 0;
        if (!its) { ++it; continue; }
        tell(it->second.answer, true, std::min(30000, 20 * woken++));
        it = m_waiting.erase(it);
    }
}

// Agents ask anew every few minutes, so one that is older has gone without a word.
void WaitingAgents::dropGone()
{
    const auto old = Clock::now() - std::chrono::minutes(15);
    std::erase_if(m_waiting, [old](const auto &w) {
        if (w.second.answer->connected() && w.second.since > old) return false;
        w.second.answer->abort();
        return true;
    });
}
