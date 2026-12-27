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
    m_thread = std::thread(
        [this, job = std::move(job), generation = m_generation]
        {
            Finish finish = job(m_cancelled);
            // cancel() joins this thread, so the object outlives this call; a cancelled answer is dropped by its generation
            QMetaObject::invokeMethod(
                this,
                [this, generation, finish = std::move(finish)]
                {
                    if (generation == m_generation && finish)
                    {
                        finish();
                    }
                },
                Qt::QueuedConnection);
        });
}

} // namespace updraft::fleet_ui
