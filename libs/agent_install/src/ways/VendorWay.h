// +--------------------------------------------------------------------------------------------------+
// | File:        VendorWay.h                                                                         |
// | Description: A vendor's own installer.                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "InstallWay.h"

#include <string>

namespace updraft::agent
{

// A vendor's own installer. What it does can't be stopped, and only it knows how to undo it.
class VendorWay : public InstallWay
{
public:
    using InstallWay::InstallWay;

    void start(InstallJob& job) override;

    std::string stopRefusal(const InstallJob& j) const override { return changesSomething(j) ? "not-stoppable" : ""; }

private:
    void onDone(InstallJob& job, const ExternalResult& external);
};

} // namespace updraft::agent
