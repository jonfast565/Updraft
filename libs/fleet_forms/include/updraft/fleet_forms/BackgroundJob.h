// +--------------------------------------------------------------------------------------------------+
// | File:        BackgroundJob.h                                                                     |
// | Description: One piece of work at a time away from the GUI thread.                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/Export.h"
#include "updraft/ui_style/Working.h"

#include <QObject>

#include <atomic>
#include <functional>
#include <thread>

namespace updraft::fleet_ui
{

// One piece of work at a time away from the GUI thread. The job returns what to do with its answer, which runs on the
// GUI thread; starting another, or the end of the owner, cancels it.
class UPDRAFT_FLEET_FORMS_EXPORT BackgroundJob : public QObject
{
    Q_OBJECT
public:
    using Finish = std::function<void()>;
    using Job = std::function<Finish(const std::atomic<bool>& cancelled)>;

    explicit BackgroundJob(QObject* parent = nullptr)
        : QObject(parent)
    {}

    ~BackgroundJob() override { cancel(); }

    void start(Job job);
    void cancel();

private:
    std::thread m_thread;
    std::atomic<bool> m_cancelled{ false };
    int m_generation = 0;
    ui_style::Working::Mark m_mark;
};

} // namespace updraft::fleet_ui
