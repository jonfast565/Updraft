// +--------------------------------------------------------------------------------------------------+
// | File:        InstallJobWork.h                                                                    |
// | Description: The install job that is running.                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Work.h"

#include <memory>
#include <string>

namespace updraft::agent
{

class InstallDesk;

// The install job that is running. It stops only where it can roll back.
class InstallJobWork : public Work
{
public:
    explicit InstallJobWork(const std::unique_ptr<InstallDesk>& installs)
        : m_installs(installs)
    {}

    const char* name() const override { return "install"; }

    bool holds(const WorkRef& work) const override;
    WorkAnswer stop(const WorkRef& work) override;
    WorkAnswer pause(const WorkRef& work) override;
    WorkAnswer resume(const WorkRef& work) override;
    void list(base::Json* all) const override;
    std::string inTheWay() const override;

private:
    const std::unique_ptr<InstallDesk>& m_installs;
};

} // namespace updraft::agent
