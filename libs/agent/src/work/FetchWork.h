// +--------------------------------------------------------------------------------------------------+
// | File:        FetchWork.h                                                                         |
// | Description: The file that is being fetched.                                                     |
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

// The file that is being fetched. A restart does no harm to it: it goes on by itself afterwards.
class FetchWork : public Work
{
public:
    FetchWork(WorkControl& control, const std::unique_ptr<FetchDesk>& fetches)
        : m_control(control),
          m_fetches(fetches)
    {}

    const char* name() const override { return "fetch"; }

    bool holds(const WorkRef& work) const override;
    WorkAnswer stop(const WorkRef& work) override;
    WorkAnswer pause(const WorkRef& work) override;
    WorkAnswer resume(const WorkRef& work) override;
    void list(base::Json* all) const override;

private:
    WorkControl& m_control;
    const std::unique_ptr<FetchDesk>& m_fetches;
};

} // namespace updraft::agent
