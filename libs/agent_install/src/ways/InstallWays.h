// +--------------------------------------------------------------------------------------------------+
// | File:        InstallWays.h                                                                       |
// | Description: All ways there are, and which of them a job takes.                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "FeatureWay.h"
#include "InstallWay.h"
#include "OwnUpdateWay.h"
#include "PackageWay.h"
#include "RemovalWay.h"
#include "VendorWay.h"

namespace updraft::agent
{

// All ways there are, and which of them a job takes. A new one gets a class and a line in here.
class InstallWays
{
public:
    explicit InstallWays(const InstallWay::Tools& tools);
    InstallWays(const InstallWays&) = delete;
    InstallWays& operator=(const InstallWays&) = delete;

    // What the manifest says of the job counts only once it is looked up; until then the answer may still change from
    // a package to a vendor's installer.
    InstallWay& of(const InstallJob& job);

private:
    InstallWay::Tools m_tools;
    PackageWay m_package;
    VendorWay m_vendor;
    FeatureWay m_feature;
    RemovalWay m_removal;
    OwnUpdateWay m_ownUpdate;
};

} // namespace updraft::agent
