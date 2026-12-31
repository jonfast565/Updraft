#include "updraft/fleet_forms/BackgroundJob.h"

namespace updraft::fleet_ui
{

void BackgroundJob::cancel()
{
    ++m_generation;
    m_thread.stop();
    m_mark.reset();
}

void BackgroundJob::start(Job job)
{
    cancel();
    m_mark = ui_style::Working::instance()->begin();

    auto work = [this, job = std::move(job), generation = m_generation]
    {
        Finish finish = job(m_thread.stopping());

        // cancel() joins this thread, so the object outlives this call; a cancelled answer is dropped by its generation
        auto finishIfCurrent = [this, generation, finish = std::move(finish)]
        {
            if (generation != m_generation)
            {
                return;
            }

            m_mark.reset();

            if (finish)
            {
                finish();
            }
        };

        QMetaObject::invokeMethod(this, std::move(finishIfCurrent), Qt::QueuedConnection);
    };

    m_thread.start(std::move(work));
}

} // namespace updraft::fleet_ui
