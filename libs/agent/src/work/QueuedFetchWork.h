// +--------------------------------------------------------------------------------------------------+
// | File:        QueuedFetchWork.h                                                                   |
// | Description: A file that waits to be fetched.                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Work.h"

#include <memory>
#include <string>

namespace updraft::agent
{

class FetchDesk;
class WorkControl;

// A file that waits to be fetched.
class QueuedFetchWork : public Work
{
public:
    QueuedFetchWork(WorkControl& control, const std::unique_ptr<FetchDesk>& fetches)
        : m_control(control),
          m_fetches(fetches)
    {}

    const char* name() const override { return "fetch"; }

    bool holds(const WorkRef& work) const override;
    WorkAnswer stop(const WorkRef& work) override;
    WorkAnswer pause(const WorkRef& work) override;
    WorkAnswer resume(const WorkRef& work) override;

private:
    WorkControl& m_control;
    const std::unique_ptr<FetchDesk>& m_fetches;
};

} // namespace updraft::agent
