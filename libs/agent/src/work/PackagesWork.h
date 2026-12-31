// +--------------------------------------------------------------------------------------------------+
// | File:        PackagesWork.h                                                                      |
// | Description: The package manager of the operating system at work: never cut off part-way.        |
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

// The package manager of the operating system at work: never cut off part-way.
class PackagesWork : public Work
{
public:
    explicit PackagesWork(const std::unique_ptr<PackageDesk>& packages)
        : m_packages(packages)
    {}

    const char* name() const override { return "packages"; }

    bool holds(const WorkRef& work) const override;
    std::string inTheWay() const override;

private:
    const std::unique_ptr<PackageDesk>& m_packages;
};

} // namespace updraft::agent
