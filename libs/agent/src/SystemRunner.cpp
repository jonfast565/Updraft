#include "updraft/agent/SystemRunner.h"

#include <utility>

namespace updraft::agent
{

SystemRunner::SystemRunner(io::Scheduler& scheduler, SystemKeeper::Wish wish, Make make, std::function<void()> done)
    : m_wish(std::move(wish)),
      m_done(std::move(done)),
      m_onTrial(m_wish.onTrial),
      m_timer(scheduler),
      m_fact(
          scheduler, kEvery,
          [this]
          {
              ended();
          },
          [this, make = std::move(make)](const auto& cancelled)
          {
              SystemKeeper::Wish now = m_wish;
              now.onTrial = m_onTrial;

              return make(cancelled).pass(
                  now, std::chrono::duration_cast<std::chrono::seconds>(base::Time::now().time_since_epoch()).count());
          })
{
    const auto callback = [this]
    {
        look();
    };

    m_timer.setCallback(callback);
}

void SystemRunner::look()
{
    m_again = m_fact.running();

    if (m_again)
    {
        return;
    }

    m_fact.forget();
    m_fact.refresh(base::Time::now());
}

void SystemRunner::ended()
{
    m_timer.start(kEvery);

    if (std::exchange(m_again, false))
    {
        return look();
    }

    m_done();
}

} // namespace updraft::agent
