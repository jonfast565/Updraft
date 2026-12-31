// +--------------------------------------------------------------------------------------------------+
// | File:        QueuedPackagesWork.h                                                                |
// | Description: System packages that wait for the package manager.                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Work.h"

#include <memory>
#include <string>

namespace updraft::agent
{

class PackageDesk;
class WorkControl;

// System packages that wait for the package manager.
class QueuedPackagesWork : public Work
{
public:
    QueuedPackagesWork(WorkControl& control, const std::unique_ptr<PackageDesk>& packages)
        : m_control(control),
          m_packages(packages)
    {}

    const char* name() const override { return "packages"; }

    bool holds(const WorkRef& work) const override;
    WorkAnswer stop(const WorkRef& work) override;
    WorkAnswer pause(const WorkRef& work) override;
    WorkAnswer resume(const WorkRef& work) override;

private:
    WorkControl& m_control;
    const std::unique_ptr<PackageDesk>& m_packages;
};

} // namespace updraft::agent
