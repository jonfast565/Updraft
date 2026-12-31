// +--------------------------------------------------------------------------------------------------+
// | File:        RestartWork.h                                                                       |
// | Description: A restart that is planned.                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Work.h"

#include <memory>
#include <string>

namespace updraft::agent
{

class RestartKeeper;

// A restart that is planned.
class RestartWork : public Work
{
public:
    explicit RestartWork(const std::unique_ptr<RestartKeeper>& restarts)
        : m_restarts(restarts)
    {}

    const char* name() const override { return "restart"; }

    bool holds(const WorkRef& work) const override;
    WorkAnswer stop(const WorkRef& work) override;

private:
    const std::unique_ptr<RestartKeeper>& m_restarts;
};

} // namespace updraft::agent
