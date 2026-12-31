// +--------------------------------------------------------------------------------------------------+
// | File:        FeatureWay.h                                                                        |
// | Description: A part of the agent's own Windows package that is not installed yet: Windows        |
// |              Installer adds it.                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "InstallWay.h"

#include <string>

namespace updraft::agent
{

// A part of the agent's own Windows package that is not installed yet: Windows Installer adds it.
class FeatureWay : public InstallWay
{
public:
    using InstallWay::InstallWay;

    void start(InstallJob& job) override;

    bool needsRelease() const override { return false; }
};

} // namespace updraft::agent
