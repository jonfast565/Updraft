#include "updraft/packager_ui/BackgroundJob.h"

#include <QMetaObject>

namespace updraft::packager_ui {

BackgroundJob::~BackgroundJob()
{
    cancel();
    if (m_thread.joinable()) m_thread.join();
}

bool BackgroundJob::start(std::function<std::function<void()>()> work)
{
    if (m_running) return false;
    if (m_thread.joinable()) m_thread.join();
    m_running = true;
    m_cancelled = false;
    m_thread = std::thread([this, work = std::move(work)] {
        std::function<void()> then = work();
        QMetaObject::invokeMethod(this, [this, then = std::move(then)] { done(then); }, Qt::QueuedConnection);
    });
    return true;
}

void BackgroundJob::done(const std::function<void()> &then)
{
    m_running = false;
    if (!m_cancelled && then) then();
    emit finished();
}

void BackgroundJob::say(const QString &what)
{
    QMetaObject::invokeMethod(this, [this, what] { if (m_running) emit step(what); }, Qt::QueuedConnection);
}

} // namespace updraft::packager_ui
