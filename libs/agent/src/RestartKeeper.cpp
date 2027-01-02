#include "updraft/agent/RestartKeeper.h"

#include <chrono>
#include <utility>

namespace updraft::agent
{

RestartKeeper::RestartKeeper(io::Scheduler& scheduler, const RestartConfig& config, bool root, Host host)
    : RestartPlan(config, root, std::move(host)),
      m_timer(scheduler)
{
    m_timer.setRepeating(true);

    const auto callback = [this]
    {
        tick();
        watch();
    };

    m_timer.setCallback(callback);
}

bool RestartKeeper::start(const std::string& id, const std::string& by)
{
    const bool started = RestartPlan::start(id, by);

    watch();
    return started;
}

void RestartKeeper::resume(const std::string& stateJson)
{
    RestartPlan::resume(stateJson);
    watch();
}

void RestartKeeper::watch()
{
    if (!planned())
    {
        return m_timer.stop();
    }

    if (!m_timer.isActive())
    {
        m_timer.start(std::chrono::seconds(5));
    }
}

} // namespace updraft::agent
