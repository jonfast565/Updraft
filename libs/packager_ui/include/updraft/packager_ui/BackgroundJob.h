#pragma once
#include "updraft/packager_ui/Export.h"

#include <QObject>
#include <QString>

#include <atomic>
#include <functional>
#include <thread>

namespace updraft::packager_ui {

// One piece of slow work at a time, off the window's thread. Going away stops it and waits for that.
class UPDRAFT_PACKAGER_UI_EXPORT BackgroundJob : public QObject {
    Q_OBJECT
public:
    explicit BackgroundJob(QObject *parent = nullptr) : QObject(parent) {}
    ~BackgroundJob() override;

    // Runs `work` on another thread, then what it returned here, unless it was cancelled meanwhile. False while one is running.
    bool start(std::function<std::function<void()>()> work);
    void cancel() { m_cancelled = true; }
    bool running() const { return m_running; }
    // For `work` to use, from its thread.
    bool cancelled() const { return m_cancelled; }
    void say(const QString &step);

signals:
    void step(const QString &what);
    void finished();

private:
    void done(const std::function<void()> &then);

    std::thread m_thread;
    std::atomic<bool> m_cancelled{false};
    bool m_running = false;
};

} // namespace updraft::packager_ui
