// +--------------------------------------------------------------------------------------------------+
// | File:        SetupRun.h                                                                          |
// | Description: Installs, removes, changes or repairs on a thread of its own, once.                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/setup/SetupSession.h"
#include "updraft/setup_ui/ActivityLog.h"
#include "updraft/setup_ui/Export.h"
#include "updraft/setup_ui/Mode.h"
#include "updraft/setup_ui/SetupQuestion.h"

#include <QObject>
#include <QString>

#include <atomic>
#include <memory>

class QThread;

namespace updraft::setup_ui
{

// Installs, removes, changes or repairs on a thread of its own, once.
class UPDRAFT_SETUP_UI_EXPORT SetupRun : public QObject
{
    Q_OBJECT
public:
    SetupRun(setup::SetupSession& session, Mode mode, ActivityLog* log, QObject* parent = nullptr);
    ~SetupRun() override; // stops it and waits

    void start();
    void stop(); // it ends by itself, with what it did undone

    bool running() const { return m_thread && !m_finished; }

    bool stopping() const { return running() && m_stop; }

    bool finished() const { return m_finished; }

    const uds::RunResult& result() const { return m_result; }

    SetupQuestion* question() { return &m_question; }

signals:                      // the first four come from the run's thread
    void packages(int count); // the bundled installers it needs, and the product itself
    void prerequisite(const QString& what);
    void step(int index, int count, const QString& what);
    void stepProgress(qint64 done, qint64 total, const QString& item);
    void line(const QString& line); // too
    void changed();
    void ended(bool ok);

private:
    class RunHost;
    void work();
    setup::SetupSession& m_session;
    Mode m_mode;
    SetupQuestion m_question;
    uds::RunResult m_result;
    std::atomic<bool> m_stop{ false };
    bool m_finished = false;
    std::unique_ptr<QThread> m_thread;
};

} // namespace updraft::setup_ui
