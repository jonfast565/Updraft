// +--------------------------------------------------------------------------------------------------+
// | File:        QueuedInstallWork.h                                                                 |
// | Description: An install that waits for its turn.                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Work.h"

#include <functional>
#include <memory>
#include <string>
#include <utility>

namespace updraft::agent
{

class InstallDesk;
class WorkControl;

// An install that waits for its turn.
class QueuedInstallWork : public Work
{
public:
    QueuedInstallWork(WorkControl& control, const std::unique_ptr<InstallDesk>& installs,
                      std::function<void(const std::string& command)> cancelled)
        : m_control(control),
          m_installs(installs),
          m_cancelled(std::move(cancelled))
    {}

    const char* name() const override { return "install"; }

    bool holds(const WorkRef& work) const override;
    WorkAnswer stop(const WorkRef& work) override;
    WorkAnswer pause(const WorkRef& work) override;
    WorkAnswer resume(const WorkRef& work) override;
    void list(base::Json* all) const override;

private:
    WorkControl& m_control;
    const std::unique_ptr<InstallDesk>& m_installs;
    std::function<void(const std::string& command)> m_cancelled; // it is gone from the queue
};

} // namespace updraft::agent
