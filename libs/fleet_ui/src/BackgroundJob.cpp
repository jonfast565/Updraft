#include "updraft/fleet_ui/BackgroundJob.h"

namespace updraft::fleet_ui
{

void BackgroundJob::cancel()
{
    ++m_generation;
    m_cancelled = true;

    if (m_thread.joinable())
    {
        m_thread.join();
    }

    m_cancelled = false;
}

void BackgroundJob::start(Job job)
{
    cancel();

    auto work = [this, job = std::move(job), generation = m_generation]
    {
        Finish finish = job(m_cancelled);

        // cancel() joins this thread, so the object outlives this call; a cancelled answer is dropped by its generation
        auto finishIfCurrent = [this, generation, finish = std::move(finish)]
        {
            if (generation == m_generation && finish)
            {
                finish();
            }
        };

        QMetaObject::invokeMethod(this, std::move(finishIfCurrent), Qt::QueuedConnection);
    };

    m_thread = std::thread(std::move(work));
}

} // namespace updraft::fleet_ui
