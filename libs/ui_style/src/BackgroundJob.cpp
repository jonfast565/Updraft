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
    m_mark = Working::instance()->begin();
    m_state = State::Free;

    auto listener = [this, work = std::move(work)]
    {
        std::function<void()> then = work();

        auto runThen = [this, then = std::move(then)]
        {
            done(then);
        };

        QMetaObject::invokeMethod(this, std::move(runThen), Qt::QueuedConnection);
    };

    m_thread = std::thread(std::move(listener));
    return true;
}

void BackgroundJob::done(const std::function<void()>& then)
{
    m_running = false;
    m_mark.reset();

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

    const auto tellCommitted = [this]
    {
        if (m_running)
        {
            emit committed();
        }
    };

    QMetaObject::invokeMethod(this, tellCommitted, Qt::QueuedConnection);
    return true;
}

void BackgroundJob::say(const QString& what)
{
    auto tellStep = [this, what]
    {
        if (m_running)
        {
            emit step(what);
        }
    };

    QMetaObject::invokeMethod(this, std::move(tellStep), Qt::QueuedConnection);
}

} // namespace updraft::ui_style
