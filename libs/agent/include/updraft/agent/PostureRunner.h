// +--------------------------------------------------------------------------------------------------+
// | File:        PostureRunner.h                                                                     |
// | Description: Collects the machine's protection settings every few hours in the background.       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// Collects the security posture rarely: it is slow and changes little.

#include "updraft/agent/BackgroundFact.h"
#include "updraft/agent/Export.h"
#include "updraft/agent/Posture.h"
#include "updraft/agent/PostureCollector.h"

namespace updraft::agent
{

class UPDRAFT_AGENT_EXPORT PostureRunner
{
public:
    using Collect = BackgroundFact<Posture>::Collect;
    static constexpr std::chrono::hours kEvery{ 6 };

    PostureRunner(io::Scheduler& scheduler, std::function<void()> ready, Collect collect)
        : m_fact(scheduler, kEvery, std::move(ready),
                 collect ? std::move(collect) : Collect(&PostureCollector::collect))
    {}

    bool refresh(base::TimePoint now) { return m_fact.refresh(now); }

    base::Json facts(base::TimePoint now) const
    {
        return m_fact.last() ? m_fact.last()->toJson(now) : base::Json(base::Json::Object{});
    }

private:
    BackgroundFact<Posture> m_fact;
};

} // namespace updraft::agent
