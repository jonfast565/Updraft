// +--------------------------------------------------------------------------------------------------+
// | File:        RemovalWay.h                                                                        |
// | Description: Takes a product off again, as it was written down when it was installed (Removal).  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "InstallWay.h"

#include <string>

namespace updraft::agent
{

// Takes a product off again, as it was written down when it was installed (Removal).
class RemovalWay : public InstallWay
{
public:
    using InstallWay::InstallWay;

    void start(InstallJob& job) override;

    bool needsRelease() const override { return false; }

    // A vendor's uninstaller can't be stopped either.
    std::string stopRefusal(const InstallJob& j) const override;
};

} // namespace updraft::agent
