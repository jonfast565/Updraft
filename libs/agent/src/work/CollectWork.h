// +--------------------------------------------------------------------------------------------------+
// | File:        CollectWork.h                                                                       |
// | Description: Files being collected for the fleet.                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Work.h"

#include <memory>
#include <string>

namespace updraft::agent
{

class BundleRunner;

// Files being collected for the fleet.
class CollectWork : public Work
{
public:
    explicit CollectWork(const std::unique_ptr<BundleRunner>& bundles)
        : m_bundles(bundles)
    {}

    const char* name() const override { return "collect"; }

    bool holds(const WorkRef& work) const override;
    WorkAnswer stop(const WorkRef& work) override;
    std::string inTheWay() const override;

private:
    const std::unique_ptr<BundleRunner>& m_bundles;
};

} // namespace updraft::agent
