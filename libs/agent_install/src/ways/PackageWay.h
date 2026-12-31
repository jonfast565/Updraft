// +--------------------------------------------------------------------------------------------------+
// | File:        PackageWay.h                                                                        |
// | Description: An Updraft package, unpacked and run by the setup engine on a thread of its own,    |
// |              which can undo it.                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "InstallWay.h"

#include <string>

namespace updraft::agent
{

// An Updraft package, unpacked and run by the setup engine on a thread of its own, which can undo it.
class PackageWay : public InstallWay
{
public:
    using InstallWay::InstallWay;

    void start(InstallJob& job) override;
};

} // namespace updraft::agent
