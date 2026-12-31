// +--------------------------------------------------------------------------------------------------+
// | File:        BackgroundJob.h                                                                     |
// | Description: One piece of slow work at a time, off the window's thread.                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/ThreadHandle.h"
#include "updraft/ui_style/Export.h"
#include "updraft/ui_style/Working.h"

#include <QObject>
#include <QString>

#include <atomic>
#include <functional>

namespace updraft::ui_style
{

// One piece of slow work at a time, off the window's thread. Going away stops it and waits for that.
class UPDRAFT_UI_STYLE_EXPORT BackgroundJob : public QObject
{
    Q_OBJECT
public:
    explicit BackgroundJob(QObject* parent = nullptr)
        : QObject(parent)
    {}

    ~BackgroundJob() override;

    // Runs `work` on another thread, then what it returned here, unless it was cancelled meanwhile. False while one is
    // running.
    bool start(std::function<std::function<void()>()> work);

    void cancel()
    {
        State was = State::Free;

        m_state.compare_exchange_strong(was, State::Cancelled);
    }

    bool running() const { return m_running; }

    // For `work` to use, from its thread.
    bool cancelled() const { return m_state == State::Cancelled; }

    // From here on it can't be taken back, so cancel() does nothing. False when it was cancelled before.
    bool commit();

    // What `work` was to make is there, also when it was cancelled just before: what it returns runs all the same.
    void keep() { m_state = State::Committed; }

    void say(const QString& step);

signals:
    void step(const QString& what);
    void committed();
    void finished();

private:
    void done(const std::function<void()>& then);

    base::ThreadHandle m_thread;
    enum class State
    {
        Free,
        Cancelled,
        Committed
    };
    std::atomic<State> m_state{ State::Free };
    bool m_running = false;
    Working::Mark m_mark;
};

} // namespace updraft::ui_style
