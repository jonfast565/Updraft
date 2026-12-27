#include "updraft/ui_style/BackgroundJob.h"

#include <QMetaObject>

namespace updraft::ui_style
{

BackgroundJob::~BackgroundJob()
{
    cancel();

    if (m_thread.joinable())
    {
        m_thread.join();
    }
}

bool BackgroundJob::start(std::function<std::function<void()>()> work)
{
    if (m_running)
    {
        return false;
    }

    if (m_thread.joinable())
    {
        m_thread.join();
    }

    m_running = true;
    m_state = State::Free;
    m_thread = std::thread(
        [this, work = std::move(work)]
        {
            std::function<void()> then = work();
            QMetaObject::invokeMethod(
                this,
                [this, then = std::move(then)]
                {
                    done(then);
                },
                Qt::QueuedConnection);
        });
    return true;
}

void BackgroundJob::done(const std::function<void()>& then)
{
    m_running = false;

    if (!cancelled() && then)
    {
        then();
    }

    emit finished();
}

bool BackgroundJob::commit()
{
    State was = State::Free;
    if (!m_state.compare_exchange_strong(was, State::Committed))
    {
        return was == State::Committed;
    }

    QMetaObject::invokeMethod(
        this,
        [this]
        {
            if (m_running)
            {
                emit committed();
            }
        },
        Qt::QueuedConnection);
    return true;
}

void BackgroundJob::say(const QString& what)
{
    QMetaObject::invokeMethod(
        this,
        [this, what]
        {
            if (m_running)
            {
                emit step(what);
            }
        },
        Qt::QueuedConnection);
}

} // namespace updraft::ui_style
